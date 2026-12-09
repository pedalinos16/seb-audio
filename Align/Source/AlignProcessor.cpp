#include "AlignProcessor.h"
#include "AlignEditor.h"
#include "ara/AlignARA.h"
#include <cmath>
#include <mutex>
#include <algorithm>

namespace ap = align::params;

namespace {
juce::String anchorsToString(const std::vector<align::Anchor>& a) {
    juce::StringArray parts;
    for (const auto& x : a) parts.add(juce::String(x.guideSec, 4) + ":" + juce::String(x.offsetMs, 2));
    return parts.joinIntoString(",");
}
std::vector<align::Anchor> anchorsFromString(const juce::String& s) {
    std::vector<align::Anchor> out;
    for (const auto& p : juce::StringArray::fromTokens(s, ",", "")) {
        const auto t = juce::StringArray::fromTokens(p, ":", "");
        if (t.size() == 2) out.push_back({ t[0].getDoubleValue(), t[1].getDoubleValue() });
    }
    return out;
}
}
juce::File AlignProcessor::transferDirOverride;
namespace {
juce::File transferCacheDir() {
    if (AlignProcessor::transferDirOverride != juce::File()) return AlignProcessor::transferDirOverride;
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("SebAudio").getChildFile("Align").getChildFile("transfer");
}
std::mutex hubMutex;
// Transfer: the host position last seen by any instance (stopped, the host may only process the selected track)
std::atomic<double> sharedHostPos { 0.0 };
std::vector<AlignProcessor*>& hub() { static std::vector<AlignProcessor*> h; return h; }
}

// the plug-in (ARA effect) needs an input bus; the standalone app has none (no microphone request)
juce::AudioProcessor::BusesProperties AlignProcessor::busesFor() {
    auto b = BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true);
    if (juce::PluginHostType::jucePlugInClientCurrentWrapperType != wrapperType_Standalone)
        b = b.withInput("Input", juce::AudioChannelSet::stereo(), true);
    return b;
}

AlignProcessor::AlignProcessor()
    : juce::AudioProcessor(busesFor()),
      apvts(*this, &undo, "PARAMS", ap::createLayout()) {
    monitor = apvts.getRawParameterValue(ap::kMonitor);
    bypass = apvts.getRawParameterValue(ap::kBypass);
    volume = apvts.getRawParameterValue(ap::kVolume);
    session.onChange = [this] { refreshPlaySet(); if (onSessionChange) onSessionChange(); };
    { std::lock_guard<std::mutex> l(hubMutex); static int nextInstance = 0; instanceId = ++nextInstance; hub().push_back(this); }
    startTimerHz(10);
}

AlignProcessor::~AlignProcessor() {
    alive->store(false);
    xferPool.removeAllJobs(true, -1);   // background copies / writes finish first (they never touch this instance)
    { std::lock_guard<std::mutex> l(hubMutex); auto& h = hub(); h.erase(std::remove(h.begin(), h.end(), this), h.end()); }
    capPtr.store(nullptr);
    while (capBusy.load()) juce::Thread::sleep(1);
    stopTimer();
    session.onChange = nullptr;
    current.store(nullptr);
    while (inUse.load() != nullptr) juce::Thread::sleep(1);
}

bool AlignProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto out = l.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void AlignProcessor::prepareToPlay(double sampleRate, int block) {
    deviceRate = sampleRate;
    if (transferMode() && juce::MessageManager::existsAndIsCurrentThread()) ensureCapture();
    prepareToPlayForARA(sampleRate, block, getMainBusNumOutputChannels(), getProcessingPrecision());
    if (isBoundToARA())
        align::ara::araLog("instance prepared: " + juce::String(sampleRate, 0) + " Hz, roles: " + (isPlaybackRenderer() ? "playback " : "")
                           + (isEditorRenderer() ? "editor-renderer " : "") + (isEditorView() ? "editor-view" : "")
                           + ", regions on this instance " + juce::String(int(araRegions().size())));
}
void AlignProcessor::releaseResources() { releaseResourcesForARA(); }

// ---- ARA helpers (message thread) ----
std::vector<align::ara::Region*> AlignProcessor::araRegions() const {
    std::vector<align::ara::Region*> out;
    if (auto* pr = getPlaybackRenderer<align::ara::PlaybackRenderer>())
        for (auto* r : pr->getPlaybackRegions()) out.push_back(static_cast<align::ara::Region*>(r));
    if (!out.empty()) return out;
    // (the editor renderer's regions are NOT used to find this track: Logic adds regions of other tracks there)
    // Logic: the visible instance only has the editor roles, playback runs in a second instance of the same track.
    // "This track" is then taken from the host's view selection (the track / regions selected for this editor);
    // with a single track in the ARA document that track is used.
    auto* dc = araController();
    auto* doc = dc ? dc->getDocument() : nullptr;
    if (!doc) return out;
    const auto& seqs = doc->getRegionSequences<juce::ARARegionSequence>();
    auto collect = [&](const std::vector<const void*>& v) {
        for (auto* q : seqs)
            if (std::find(v.begin(), v.end(), q) != v.end())
                for (auto* r : q->getPlaybackRegions<align::ara::Region>()) out.push_back(r);
        return out;
    };
    std::vector<const void*> valid;
    // 1. the host tells every plug-in the name of its track (Logic: AU context name) -> region sequence with that name
    const auto name = hostTrackName();
    if (name.isNotEmpty()) {
        for (auto* q : seqs) {
            const char* n = q->getName();
            if (n && juce::String(juce::CharPointer_UTF8(n)).trim() == name) valid.push_back(q);
        }
        return collect(valid);   // name known: never guess from the selection (it is shared by all windows)
    }
    // 2. no name from the host: the view selection when the window was first used (then kept)
    if (valid.empty()) {
        if (thisTrack.empty())
            if (auto* ev = getEditorView()) {
                const auto& sel = ev->getViewSelection();
                std::vector<const void*> found;
                for (auto* q : sel.getRegionSequences()) found.push_back(q);
                for (auto* r : sel.getPlaybackRegions()) found.push_back(r->getRegionSequence());
                if (found.size() == 1 || (found.size() > 1 && std::all_of(found.begin(), found.end(), [&](auto* x) { return x == found.front(); }))) {
                    thisTrack = { found.front() };
                    align::ara::araLog("this window's track taken from the selection");
                }
            }
        for (auto* q : seqs) if (std::find(thisTrack.begin(), thisTrack.end(), q) != thisTrack.end()) valid.push_back(q);
    }
    if (valid.empty() && seqs.size() == 1) valid.push_back(seqs.front());
    return collect(valid);
}
align::ara::DocumentController* AlignProcessor::araController() const {
    if (auto* pr = getPlaybackRenderer()) return juce::ARADocumentControllerSpecialisation::getSpecialisedDocumentController<align::ara::DocumentController>(pr->getDocumentController());
    if (auto* er = getEditorRenderer()) return juce::ARADocumentControllerSpecialisation::getSpecialisedDocumentController<align::ara::DocumentController>(er->getDocumentController());
    if (auto* ev = getEditorView()) return juce::ARADocumentControllerSpecialisation::getSpecialisedDocumentController<align::ara::DocumentController>(ev->getDocumentController());
    return nullptr;
}
void AlignProcessor::setAraRole(int role) {
    for (auto* r : araRegions()) { r->mod()->role = role == 1 ? align::ara::Role::Guide : align::ara::Role::Dub; r->mod()->roleExplicit = true; }
    uiState.setProperty("araRole", role, nullptr);
    if (auto* dc = araController()) { dc->updateNow(); ++dc->changeCount; }
}
int AlignProcessor::araRole() const {
    int role = -1;
    for (auto* r : araRegions()) { const int x = int(r->mod()->role); if (role == -1) role = x; else if (role != x) return -1; }
    return role;
}
void AlignProcessor::setAraGuideTrack(const juce::String& name) {
    for (auto* r : araRegions()) r->mod()->guideTrack = name;
    uiState.setProperty("araGuide", name, nullptr);
    if (auto* dc = araController()) dc->updateNow();
}
juce::String AlignProcessor::araGuideTrack() const {
    const auto rs = araRegions();
    return rs.empty() ? uiState.getProperty("araGuide").toString() : rs.front()->mod()->guideTrack;
}
void AlignProcessor::pushParamsToARA() {
    // Only the instance the user edits (editor view) writes, and only what changed: new settings go to this track's
    // regions; the role / guide track chosen in this window go to regions that appear later. Never re-applied
    // continuously, so two windows can never fight over the same regions.
    if (!araMode() || !isEditorView()) return;
    const auto p = currentParams();
    const bool paramsChanged = !pushedOnce || !lastPushed.sameResult(p);
    bool changed = false;
    for (auto* r : araRegions()) {
        auto* m = r->mod();
        const bool fresh = pushedRegions.insert(r).second;
        if ((paramsChanged || fresh) && !m->params.sameSettings(p)) {
            const auto keep = m->params.anchors;   // sync points belong to the region, not to the window's settings
            m->params = p; m->params.anchors = keep; changed = true;
        }
        if (fresh && uiState.hasProperty("araRole")) {
            const auto role = int(uiState.getProperty("araRole")) == 1 ? align::ara::Role::Guide : align::ara::Role::Dub;
            if (m->role != role || !m->roleExplicit) { m->role = role; m->roleExplicit = true; changed = true; }
        }
        if (fresh && uiState.hasProperty("araGuide") && m->guideTrack != uiState.getProperty("araGuide").toString()) {
            m->guideTrack = uiState.getProperty("araGuide").toString(); changed = true;
        }
    }
    lastPushed = p; pushedOnce = true;
    if (changed) if (auto* dc = araController()) dc->requestUpdate();
}

void AlignProcessor::updateTrackProperties(const TrackProperties& props) {
    // Logic sends "<12>Track name [UUID]": strip the track number and the id
    auto n = props.name.value_or(juce::String()).trim();
    if (n.startsWithChar('<') && n.indexOfChar('>') > 0) n = n.fromFirstOccurrenceOf(">", false, false);
    if (n.endsWithChar(']') && n.lastIndexOf(" [") > 0) n = n.upToLastOccurrenceOf(" [", false, false);
    { const juce::SpinLock::ScopedLockType l(trackLock); trackName = n.trim(); }
    align::ara::araLog("host track name: " + hostTrackName());
}

align::AlignParams AlignProcessor::currentParams() const {
    align::AlignParams p;
    p.flexibility = apvts.getRawParameterValue(ap::kFlex)->load();
    p.maxShiftMs = apvts.getRawParameterValue(ap::kMaxShift)->load();
    p.transientProtect = apvts.getRawParameterValue(ap::kTransient)->load();
    p.pitch = align::AlignParams::Pitch(int(apvts.getRawParameterValue(ap::kPitchMode)->load()));
    p.pitchAmount = apvts.getRawParameterValue(ap::kPitchAmount)->load();
    p.levelMatch = apvts.getRawParameterValue(ap::kLevel)->load();
    return p;
}

void AlignProcessor::processAll() { session.process(currentParams()); }

void AlignProcessor::selectDub(int id) { selected = id; uiState.setProperty("selected", id, nullptr); refreshPlaySet(); }

void AlignProcessor::play() {
    if (position() >= length() - 0.001) seek(0);
    playing = true;
}
void AlignProcessor::stop() { playing = false; }
void AlignProcessor::seek(double s) {
    const auto* ps = current.load();
    pos = std::max(0.0, s) * (ps ? ps->rate : 48000.0);
}
double AlignProcessor::position() const {
    if (transferMode()) return sharedHostPos.load();   // Transfer: the host owns the transport (any instance's latest)
    const auto* ps = current.load(); return pos.load() / (ps ? ps->rate : 48000.0);
}
double AlignProcessor::length() const { const auto* ps = current.load(); return ps ? double(ps->length) / ps->rate : 0.0; }

void AlignProcessor::refreshPlaySet() {
    auto ps = std::make_shared<PlaySet>();
    const auto g = session.guide();
    ps->guide = g.audio;
    if (g.audio) { ps->rate = g.audio->rate; ps->length = g.audio->frames(); }
    const auto list = session.dubs();
    const align::DubItem* d = nullptr;
    for (const auto& x : list) if (x.id == selected) d = &x;
    if (!d && !list.empty()) { d = &list.front(); selected = d->id; }
    if (d) {
        ps->dub = d->atGuideRate;
        if (d->result && (d->state == align::DubItem::State::Done || d->state == align::DubItem::State::Stale)) {
            auto a = std::shared_ptr<const align::Audio>(d->result, &d->result->aligned);
            ps->aligned = a;
        }
        if (!g.audio && d->atGuideRate) { ps->rate = d->atGuideRate->rate; ps->length = d->atGuideRate->frames(); }
    }
    if (transferMode()) {   // Transfer: while the dub re-aligns, the previous alignment keeps playing
        const bool working = d ? (d->state == align::DubItem::State::Waiting || d->state == align::DubItem::State::Running) : session.isBusy();
        if (ps->aligned || (d && !working)) heldAligned.reset();
        else if (heldAligned && (working || !d)) { ps->aligned = heldAligned; if (!g.audio) ps->rate = heldAligned->rate; }
    }
    publish(ps);
}

void AlignProcessor::publish(std::shared_ptr<PlaySet> ps) {
    const double oldRate = current.load() ? current.load()->rate : ps->rate;
    if (std::fabs(oldRate - ps->rate) > 1e-6) pos = pos.load() * ps->rate / oldRate;
    if (owned) retired.push_back(owned);
    owned = std::move(ps);
    current.store(owned.get());
}

void AlignProcessor::timerCallback() {
    // free retired PlaySets the audio thread cannot reach any more
    const PlaySet* busy = inUse.load();
    retired.erase(std::remove_if(retired.begin(), retired.end(), [busy](auto& r) { return r.get() != busy; }), retired.end());
    session.markStale(currentParams());
    pushParamsToARA();
    if (!pendingRestoreGuide.isEmpty() || !pendingRestoreDubs.isEmpty()) {
        const auto gpath = pendingRestoreGuide; const auto dpaths = pendingRestoreDubs;
        pendingRestoreGuide.clear(); pendingRestoreDubs.clear();
        session.clear();
        // Transfer guide track: the recording is only shown (the dub instances analyse it), no analysis here
        if (juce::File(gpath).existsAsFile()) session.setGuide(juce::File(gpath), !(transferMode() && xferRole.load() == 1), pendingRestoreGuideName);
        const auto apaths = pendingRestoreAnchors; pendingRestoreAnchors.clear();
        const auto names = pendingRestoreDubNames; pendingRestoreDubNames.clear();
        for (int i = 0; i < dpaths.size(); ++i)
            if (juce::File(dpaths[i]).existsAsFile() && session.addDub(juce::File(dpaths[i]), names[i]).isEmpty() && i < apaths.size())
                session.setAnchorsNoProcess(session.dubs().back().id, anchorsFromString(apaths[i]));
        if (bool(uiState.getProperty("autoProcess", true))) processAll();
        if (transferMode()) {   // Transfer: the restored recording is this track's recording again
            if (xferRole.load() == 1) { if (auto ga = session.guide().audio) { seedCapture(*ga); shownVer = capOwned ? capOwned->version.load() : 0; } }
            else { const auto ds = session.dubs(); if (!ds.empty() && ds.front().audio) { seedCapture(*ds.front().audio); adoptOnRestore = true; } }
        }
    }
    autoTransfer();
}

void AlignProcessor::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals nd;
    if (isBoundToARA()) {
        if (auto* ph = getPlayHead()) if (auto pi = ph->getPosition()) hostPos = pi->getTimeInSeconds().orFallback(0.0);
        if (!processBlockForARA(buf, isRealtime(), getPlayHead())) processBlockBypassed(buf, midi);
        return;
    }
    // inserted as a normal effect (no ARA) in a host: Transfer (record / aligned playback) or pass through
    if (transferMode()) { processTransfer(buf); return; }
    if (wrapperType != wrapperType_Standalone && wrapperType != wrapperType_Undefined) return;
    PlaySet* s = nullptr;
    for (;;) { s = current.load(); inUse.store(s); if (current.load() == s) break; }
    buf.clear();
    const int n = buf.getNumSamples(), nch = buf.getNumChannels();
    if (s && playing.load() && s->length > 0) {
        const double step = s->rate / deviceRate.load();
        const int mode = int(monitor->load());
        const bool byp = bypass->load() > 0.5f;
        const float target = std::pow(10.0f, volume->load() / 20.0f);
        const align::Audio* G = s->guide.get();
        const align::Audio* D = s->dub.get();
        const align::Audio* A = (byp || !s->aligned) ? D : s->aligned.get();
        double p = pos.load();
        auto sample = [](const align::Audio* a, int c, double x) -> float {
            if (!a || a->ch.empty()) return 0.0f;
            const auto& v = a->ch[size_t(std::min(c, a->channels() - 1))];
            const size_t i = size_t(x);
            if (i + 1 >= v.size()) return 0.0f;
            const float f = float(x - double(i));
            return v[i] + f * (v[i + 1] - v[i]);
        };
        for (int i = 0; i < n; ++i) {
            if (p >= double(s->length)) { playing = false; break; }
            gainSmoothed += 0.002f * (target - gainSmoothed);
            for (int c = 0; c < nch; ++c) {
                float y = 0;
                switch (mode) {
                    case ap::Guide: y = sample(G, c, p); break;
                    case ap::Dub: y = sample(D, c, p); break;
                    case ap::Aligned: y = sample(A, c, p); break;
                    default: y = 0.7f * (sample(G, c, p) + sample(A, c, p)); break;
                }
                buf.setSample(c, i, gainSmoothed * y);
            }
            p += step;
        }
        pos = p;
    }
    inUse.store(nullptr);
}

// ---------------------------------------------------------------------------------------------- Transfer
// Without ARA every Align instance records what the host plays through it, at the host's timeline position (from the project
// start, max. 10 minutes; memory only where played). Nothing to arm: every pass fills in what was played; a passage that sounds different from its
// recording (region edited, moved, re-recorded) is overwritten. When the transport stops, the guide track shows its
// recording and every dub track aligns itself to the guide's recording if either changed. Instances find each other in
// the process (hub).
bool AlignProcessor::transferMode() const {
    if (forceTransferForTests) return !isBoundToARA();
    return !isBoundToARA() && wrapperType != wrapperType_Standalone && wrapperType != wrapperType_Undefined;
}

void AlignProcessor::setTransferRole(int role) {
    const int r = role == 1 ? 1 : 0;
    const bool changed = r != xferRole.load();
    xferRole = r; roleDecided = true;
    uiState.setProperty("xferRole", r, nullptr);
    if (changed && juce::MessageManager::existsAndIsCurrentThread()) ensureCapture();   // guide: mono, dub: as the track
}

void AlignProcessor::decideTransferRole() {
    // a new instance becomes the GUIDE if no other Align is one yet, otherwise a DUB (restored instances keep theirs)
    if (roleDecided) return;
    roleDecided = true;
    if (restored || uiState.hasProperty("xferRole")) return;
    bool guideExists = false;
    {
        std::lock_guard<std::mutex> l(hubMutex);
        for (auto* p : hub()) guideExists |= p != this && p->transferMode() && p->xferRole.load() == 1;
    }
    setTransferRole(guideExists ? 0 : 1);
}

// ---- the recording (chunked memory) ----
AlignProcessor::Capture::Capture(double r, int nch) : rate(r), channels(nch) {
    length = int64_t(rate * kSeconds);
    chunkLen = int64_t(rate * kChunkSec);
    chunks = size_t((length + chunkLen - 1) / chunkLen);
    mem.resize(size_t(channels) * chunks);
    chunk = std::make_unique<std::atomic<float*>[]>(mem.size());
    for (size_t i = 0; i < mem.size(); ++i) chunk[i] = nullptr;
    blocks = size_t((length + kBlock - 1) / kBlock);
    covered = std::make_unique<std::atomic<uint8_t>[]>(blocks);
    stamp = std::make_unique<std::atomic<uint32_t>[]>(blocks);
    for (size_t b = 0; b < blocks; ++b) { covered[b] = 0; stamp[b] = 0; }
}

void AlignProcessor::Capture::allocate(int64_t from, int64_t to) {
    from = std::max<int64_t>(0, from); to = std::min(to, length);
    if (to <= from) return;
    for (size_t k = size_t(from / chunkLen); k <= size_t((to - 1) / chunkLen); ++k)
        for (int ch = 0; ch < channels; ++ch) {
            const size_t i = size_t(ch) * chunks + k;
            if (mem[i]) continue;
            mem[i] = std::make_unique<float[]>(size_t(chunkLen));   // zeroed
            chunk[i].store(mem[i].get(), std::memory_order_release);
        }
}

bool AlignProcessor::Capture::allocated(int64_t from, int64_t to) const {
    if (from < 0 || to > length || to <= from) return false;
    for (size_t k = size_t(from / chunkLen); k <= size_t((to - 1) / chunkLen); ++k)
        for (int ch = 0; ch < channels; ++ch)
            if (chunk[size_t(ch) * chunks + k].load(std::memory_order_acquire) == nullptr) return false;
    return true;
}

std::shared_ptr<align::Audio> AlignProcessor::Capture::copy() const {
    const int64_t n = std::min(end.load(), length);
    if (n <= 0) return {};
    auto a = std::make_shared<align::Audio>();
    a->rate = rate;
    for (int ch = 0; ch < channels; ++ch) {
        std::vector<float> v(size_t(n), 0.0f);
        for (int64_t p = 0; p < n; p += chunkLen) {
            const int64_t m = std::min(chunkLen, n - p);
            if (const float* src = chunk[size_t(ch) * chunks + size_t(p / chunkLen)].load(std::memory_order_acquire))
                std::copy(src, src + m, v.begin() + long(p));
        }
        a->ch.push_back(std::move(v));
    }
    return a;
}

size_t AlignProcessor::Capture::bytes() const {
    size_t n = 0;
    for (size_t i = 0; i < mem.size(); ++i) if (chunk[i].load()) n += size_t(chunkLen) * sizeof(float);
    return n;
}

void AlignProcessor::ensureCapture() {
    if (!transferMode()) return;
    const double rate = deviceRate.load();
    const int ins = getTotalNumInputChannels();
    // the guide is only analysed and shown: mono; a dub plays back as recorded (mono track: mono)
    const int nch = xferRole.load() == 1 ? 1 : juce::jlimit(1, 2, ins > 0 ? ins : getTotalNumOutputChannels());
    if (capOwned && std::fabs(capOwned->rate - rate) < 1e-6 && capOwned->channels == nch) return;
    capPtr.store(nullptr);
    while (capBusy.load()) juce::Thread::sleep(1);
    auto c = std::make_shared<Capture>(rate, nch);
    c->version = capOwned ? capOwned->version.load() + 1 : 0;   // a new recording is a change
    capOwned = std::move(c);   // a background job still reading the old one keeps it alive
    prepareCaptureMemory();
    capPtr.store(capOwned.get());
}

void AlignProcessor::prepareCaptureMemory() {
    // memory where the song is about to be played: around the position, ahead of it, and where a block found none
    if (!capOwned) return;
    auto& c = *capOwned;
    const int64_t p = int64_t(sharedHostPos.load() * c.rate);
    c.allocate(p - c.chunkLen, p + 4 * c.chunkLen);
    c.allocate(0, c.chunkLen);
    if (const int64_t m = c.missedAt.exchange(-1); m >= 0) c.allocate(m, m + 4 * c.chunkLen);
}

void AlignProcessor::clearRecording() {
    if (!capOwned) return;
    capPtr.store(nullptr);
    while (capBusy.load()) juce::Thread::sleep(1);
    const uint32_t v = capOwned->version.load() + 1;
    capOwned = std::make_shared<Capture>(capOwned->rate, capOwned->channels);   // memory of the old one is freed
    capOwned->version = v;
    prepareCaptureMemory();
    capPtr.store(capOwned.get());
    heldAligned.reset();
    session.clear();
    if (xferRole.load() == 0) usedSelfVer = v; else shownVer = v;
    const juce::SpinLock::ScopedLockType l(trackLock); xferStatus.clear();
}

void AlignProcessor::seedCapture(const align::Audio& a) {
    // project reopened: the restored recording becomes this instance's recording again (later passes compare against it)
    ensureCapture();
    if (!capOwned || std::fabs(a.rate - capOwned->rate) > 1e-6 || a.ch.empty()) return;
    capPtr.store(nullptr);
    while (capBusy.load()) juce::Thread::sleep(1);
    auto& c = *capOwned;
    const int64_t n = std::min<int64_t>(int64_t(a.frames()), c.length);
    c.allocate(0, n);
    for (int ch = 0; ch < c.channels; ++ch)
        for (int64_t p = 0; p < n; p += c.chunkLen) {
            const int64_t m = std::min(c.chunkLen, n - p);
            float* dst = c.at(ch, p);
            if (a.ch.size() > 1 && c.channels == 1)
                for (int64_t i = 0; i < m; ++i) dst[i] = 0.5f * (a.ch[0][size_t(p + i)] + a.ch[1][size_t(p + i)]);
            else { const auto& src = a.ch[std::min(size_t(ch), a.ch.size() - 1)]; std::copy(src.begin() + long(p), src.begin() + long(p + m), dst); }
        }
    int64_t cov = 0;
    for (size_t b = 0; b < c.blocks; ++b) { const bool on = int64_t(b) * Capture::kBlock < n; c.covered[b] = on ? 1 : 0; c.stamp[b] = 0; cov += on; }
    c.coveredBlocks = cov; c.end = n; ++c.version;
    capPtr.store(capOwned.get());
}

double AlignProcessor::captureSeconds() const {
    return capOwned ? double(std::min<int64_t>(capOwned->coveredBlocks.load() * Capture::kBlock, capOwned->end.load())) / capOwned->rate : 0.0;
}

void AlignProcessor::record(Capture& c, const juce::AudioBuffer<float>& buf, std::int64_t t) {
    if (t >= c.length) return;
    const int m = int(std::min<std::int64_t>(buf.getNumSamples(), c.length - t));
    const int nch = buf.getNumChannels(), cch = c.channels;
    if (m <= 0 || nch == 0) return;
    if (!c.allocated(t, t + m)) { c.missedAt = t; return; }   // no memory here yet: the message thread adds it, next pass records
    // the value to keep for channel ch (a mono recording of a stereo track keeps the mix)
    auto in = [&](int ch, int i) { return cch == 1 && nch > 1 ? 0.5f * (buf.getSample(0, i) + buf.getSample(1, i)) : buf.getSample(std::min(ch, nch - 1), i); };
    const size_t b0 = size_t(t / Capture::kBlock), b1 = size_t((t + m - 1) / Capture::kBlock);
    bool anyNew = false, anyOld = false;
    for (size_t b = b0; b <= b1; ++b) (c.covered[b].load() ? anyOld : anyNew) = true;
    bool changed = false;
    if (anyOld) {
        // differs audibly from the recording? (relative -40 dB, absolute -80 dBFS: ignores tiny noise of plug-ins before Align)
        double diff = 0, sig = 0;
        for (int ch = 0; ch < cch; ++ch)
            for (int i = 0; i < m; ++i) { const double x = in(ch, i), d = x - *c.at(ch, t + i); diff += d * d; sig += x * x; }
        const double k = 1.0 / double(m * cch);
        changed = diff * k > std::max(1e-8, 1e-4 * sig * k);
    }
    for (int ch = 0; ch < cch; ++ch)
        for (int i = 0; i < m; ++i) *c.at(ch, t + i) = in(ch, i);
    for (size_t b = b0; b <= b1; ++b) if (!c.covered[b].exchange(1)) ++c.coveredBlocks;
    if (t + m > c.end.load()) c.end = t + m;
    if (anyNew || changed) {
        const uint32_t v = ++c.version;
        for (size_t b = b0; b <= b1; ++b) c.stamp[b] = v;
    }
}

bool AlignProcessor::Capture::changedSince(uint32_t ver, int64_t& from, int64_t& to) const {
    from = INT64_MAX; to = -1;
    for (size_t b = 0; b < blocks; ++b)
        if (stamp[b].load() > ver) { from = std::min(from, int64_t(b) * kBlock); to = std::max(to, int64_t(b + 1) * kBlock); }
    to = std::min(to, end.load());
    return to > from;
}

void AlignProcessor::processTransfer(juce::AudioBuffer<float>& buf) {
    if (getTotalNumInputChannels() == 1 && buf.getNumChannels() > 1)   // mono in, stereo out: both sides carry the input
        for (int ch = 1; ch < buf.getNumChannels(); ++ch) buf.copyFrom(ch, 0, buf, 0, 0, buf.getNumSamples());
    std::int64_t t = -1; bool hostPlaying = false;
    if (auto* ph = getPlayHead())
        if (auto pi = ph->getPosition()) {
            hostPlaying = pi->getIsPlaying();
            if (auto ts = pi->getTimeInSamples()) t = *ts;
        }
    if (t >= 0) { hostSamples = t; hostPos = double(t) / deviceRate.load(); sharedHostPos = hostPos.load(); }
    hostPlayingFlag = hostPlaying;
    if (hostPlaying) lastPlayMs = juce::Time::getMillisecondCounter();
    const int n = buf.getNumSamples(), nch = buf.getNumChannels();
    if (!hostPlaying || t < 0) { lastT = -1; return; }       // not playing: pass through
    // varispeed: the position moves faster / slower than the audio that arrives -> do not record (a single jump = locate / cycle)
    if (lastT >= 0 && lastN > 0 && t != lastT + lastN) {
        const double r = double(t - lastT) / double(lastN);
        if (r > 0.2 && r < 5.0) ++oddSteps; else oddSteps = 0;
        evenSteps = 0;
    } else if (lastT >= 0) { oddSteps = 0; if (++evenSteps > 50) varispeedFlag = false; }
    lastT = t; lastN = n;
    if (oddSteps >= 2) varispeedFlag = true;
    capBusy = true;
    if (oddSteps < 2) if (auto* c = capPtr.load()) record(*c, buf, t);
    capBusy = false;
    if (xferRole.load() != 0) return;                         // the guide track plays unchanged
    PlaySet* s = nullptr;
    for (;;) { s = current.load(); inUse.store(s); if (current.load() == s) break; }
    if (s && s->aligned && std::fabs(s->rate - deviceRate.load()) < 1e-6) {
        const auto& A = *s->aligned;
        const std::int64_t len = std::int64_t(A.frames());
        for (int i = 0; i < n; ++i) {
            const std::int64_t idx = t + i;
            if (idx >= len) break;
            for (int ch = 0; ch < nch; ++ch) buf.setSample(ch, i, A.ch[size_t(std::min(ch, A.channels() - 1))][size_t(idx)]);
        }
    }
    inUse.store(nullptr);
}

bool AlignProcessor::hostStopped() const {
    return !hostPlayingFlag.load() || juce::Time::getMillisecondCounter() - lastPlayMs.load() > 400;
}

AlignProcessor* AlignProcessor::findGuideLocked(double rate) const {
    const auto want = uiState.getProperty("araGuide").toString();
    AlignProcessor* best = nullptr;
    for (auto* p : hub())
        if (p != this && p->transferMode() && p->xferRole.load() == 1 && p->capOwned && p->capOwned->coveredBlocks.load() > 0
            && std::fabs(p->capOwned->rate - rate) < 1e-6)
            if (!best || (want.isNotEmpty() && p->hostTrackName() == want)) best = p;
    return best;
}

void AlignProcessor::runOffThread(std::function<std::function<void()>()> work) {
    ++xferJobs;
    auto a = alive;
    xferPool.addJob([this, a, work = std::move(work)] {
        auto apply = work();   // runs on the pool thread: uses only what the job captured, never `this`
        juce::MessageManager::callAsync([this, a, apply = std::move(apply)] {
            if (!a->load()) return;
            if (apply) apply();
            --xferJobs;
        });
    });
}

void AlignProcessor::autoTransfer() {
    if (!transferMode()) return;
    decideTransferRole();
    ensureCapture();
    prepareCaptureMemory();
    if (!capOwned || !hostStopped() || xferJobs.load() > 0) return;
    auto setStatus = [this](const juce::String& m) { const juce::SpinLock::ScopedLockType l(trackLock); xferStatus = m; };
    const uint32_t selfVer = capOwned->version.load();
    if (xferRole.load() == 1) {                               // guide: show the new recording
        if (selfVer != shownVer) { shownVer = selfVer; if (capOwned->coveredBlocks.load() > 0) showGuideRecording(); }
        return;
    }
    if (session.isBusy()) return;                             // still aligning: check again afterwards
    int gid = 0; uint32_t gver = 0;
    {
        std::lock_guard<std::mutex> l(hubMutex);
        if (auto* g = findGuideLocked(capOwned->rate)) { gid = g->instanceId; gver = g->capOwned->version.load(); }
    }
    if (capOwned->coveredBlocks.load() == 0) { if (session.numDubs() == 0) setStatus("play the song - Align records this track automatically"); return; }
    if (gid == 0) { if (session.numDubs() == 0) setStatus("waiting for a guide: set one Align instance to GUIDE and play the song"); return; }
    if (adoptOnRestore) { adoptOnRestore = false; usedGuideId = gid; usedGuideVer = gver; usedSelfVer = selfVer; return; }
    if (gid == usedGuideId && gver == usedGuideVer && selfVer == usedSelfVer) return;
    if (gid == usedGuideId && session.numDubs() == 1 && session.dubs().front().result) {
        // same guide track, passages changed on this track and / or the guide: re-align only there, the rest keeps playing
        int64_t from = INT64_MAX, to = -1, f = 0, t = 0;
        std::shared_ptr<Capture> guideCap; juce::String gname;
        if (selfVer != usedSelfVer && capOwned->changedSince(usedSelfVer, f, t)) { from = std::min(from, f); to = std::max(to, t); }
        bool guideOk = true;
        if (gver != usedGuideVer) {
            std::lock_guard<std::mutex> l(hubMutex);
            auto* g = findGuideLocked(capOwned->rate);
            if (g && g->instanceId == gid) {
                if (g->capOwned->changedSince(usedGuideVer, f, t)) { from = std::min(from, f); to = std::max(to, t); }
                guideCap = g->capOwned;
                gname = g->hostTrackName().isNotEmpty() ? g->hostTrackName() : juce::String("guide");
                gver = g->capOwned->version.load();
            } else guideOk = false;
        }
        const auto oldGuide = session.guide().audio;
        if (guideOk && to > from && oldGuide && (!guideCap || guideCap->end.load() == int64_t(oldGuide->frames()))) {
            const auto dname = hostTrackName().isNotEmpty() ? hostTrackName() : juce::String("dub");
            const int dubId = session.dubs().front().id;
            usedSelfVer = selfVer; usedGuideVer = gver;
            setStatus("re-aligning the changed passage ...");
            runOffThread([this, mineCap = capOwned, guideCap, dname, gname, from, to, dubId]() -> std::function<void()> {
                const auto id = juce::Uuid().toDashedString().substring(0, 8);
                auto mine = mineCap->copy();
                auto newGuide = guideCap ? guideCap->copy() : nullptr;
                juce::File dfile, gfile;
                juce::String e = mine ? writeTransferWav(dname, "dub", id, *mine, dfile) : juce::String("nothing recorded");
                if (e.isEmpty() && newGuide) e = writeTransferWav(gname, "guide", id, *newGuide, gfile);
                return [this, e, mine, newGuide, dfile, gfile, from, to, dubId] {
                    auto st = [this](const juce::String& m) { const juce::SpinLock::ScopedLockType l(trackLock); xferStatus = m; };
                    if (e.isNotEmpty()) { st(e); return; }
                    replaceUnsavedFiles(newGuide ? juce::StringArray { dfile.getFullPathName(), gfile.getFullPathName() } : juce::StringArray { dfile.getFullPathName() });
                    heldAligned = owned ? owned->aligned : nullptr;
                    session.realignRange(dubId, dfile.getFullPathName(), mine, double(from) / mine->rate, double(to) / mine->rate,
                                         currentParams(), gfile.getFullPathName(), newGuide);
                };
            });
            return;
        }
    }
    if (transfer().isNotEmpty()) { usedGuideId = gid; usedGuideVer = gver; usedSelfVer = selfVer; }   // failed: not again until something changes
}

juce::String AlignProcessor::transfer() {
    auto setStatus = [this](const juce::String& m) { const juce::SpinLock::ScopedLockType l(trackLock); xferStatus = m; };
    if (!transferMode()) return "Transfer is only available in the plug-in without ARA";
    if (xferRole.load() != 0) { setStatus("Set this track to DUB"); return xferStatus; }
    if (!capOwned || capOwned->coveredBlocks.load() == 0) { const juce::String e = "Nothing recorded on this track yet: play the song"; setStatus(e); return e; }
    const uint32_t selfVer = capOwned->version.load();
    std::shared_ptr<Capture> guideCap; juce::String gname; int gid = 0; uint32_t gver = 0;
    {
        std::lock_guard<std::mutex> l(hubMutex);
        if (auto* best = findGuideLocked(capOwned->rate)) {
            gid = best->instanceId; gver = best->capOwned->version.load(); guideCap = best->capOwned;
            gname = best->hostTrackName().isNotEmpty() ? best->hostTrackName() : juce::String("guide");
        }
    }
    if (!guideCap) { const juce::String e = "No recorded guide found: set another Align instance to GUIDE and play the song"; setStatus(e); return e; }
    usedGuideId = gid; usedGuideVer = gver; usedSelfVer = selfVer;   // what this alignment is based on
    const auto dname = hostTrackName().isNotEmpty() ? hostTrackName() : juce::String("dub");
    setStatus("aligning " + juce::String(captureSeconds(), 1) + " s ...");
    // the recordings go to files so the project can restore them (state keeps the paths, names and sync points)
    runOffThread([this, mineCap = capOwned, guideCap, dname, gname]() -> std::function<void()> {
        const auto id = juce::Uuid().toDashedString().substring(0, 8);
        auto mine = mineCap->copy(); auto gaudio = guideCap->copy();
        juce::File gfile, dfile;
        juce::String e = mine && gaudio ? writeTransferWav(gname, "guide", id, *gaudio, gfile) : juce::String("nothing recorded");
        if (e.isEmpty()) e = writeTransferWav(dname, "dub", id, *mine, dfile);
        return [this, e, mine, gaudio, gfile, dfile, dname, gname] {
            auto st = [this](const juce::String& m) { const juce::SpinLock::ScopedLockType l(trackLock); xferStatus = m; };
            if (e.isNotEmpty()) { st(e); return; }
            std::vector<align::Anchor> keepAnchors;
            { const auto old = session.dubs(); if (!old.empty()) keepAnchors = old.front().anchors; }
            replaceUnsavedFiles({ gfile.getFullPathName(), dfile.getFullPathName() });
            heldAligned = owned ? owned->aligned : nullptr;   // the previous alignment plays until the new one is ready
            session.clear();
            auto err = session.setGuideAudio(gfile.getFullPathName(), gname, gaudio);
            if (err.isEmpty()) err = session.addDubAudio(dfile.getFullPathName(), dname, mine);
            if (err.isNotEmpty()) { st(err); return; }
            if (!keepAnchors.empty()) session.setAnchorsNoProcess(session.dubs().back().id, keepAnchors);
            selected = 0;
            processAll();
        };
    });
    return {};
}

void AlignProcessor::replaceUnsavedFiles(const juce::StringArray& fresh) {
    // recordings that never went into a saved project state are replaced, not kept (no pile-up while working)
    juce::StringArray referenced;   // still used by the session (e.g. the guide copy while only the dub changed)
    { const auto g = session.guide(); referenced.add(g.path); for (const auto& d : session.dubs()) referenced.add(d.path); }
    std::lock_guard<std::mutex> l(filesMutex);
    juce::StringArray keep = fresh;
    for (const auto& f : unsavedFiles)
        if (fresh.contains(f)) continue;
        else if (referenced.contains(f)) keep.add(f);
        else juce::File(f).deleteFile();
    unsavedFiles = keep;
}

juce::String AlignProcessor::writeTransferWav(const juce::String& track, const juce::String& kind, const juce::String& id,
                                              const align::Audio& a, juce::File& out) {
    const auto dir = transferCacheDir();
    dir.createDirectory();
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.wav"))   // clean up old transfers
        if (f.getLastModificationTime() < juce::Time::getCurrentTime() - juce::RelativeTime::days(30)) f.deleteFile();
    const auto safe = track.retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-").substring(0, 24);
    out = dir.getChildFile(safe + "_" + kind + "_" + id + ".wav");
    try { align::writeWav(out.getFullPathName().toStdString(), a, 24); }
    catch (const std::exception& ex) { return juce::String("cannot write the recording: ") + ex.what(); }
    return {};
}

void AlignProcessor::showGuideRecording() {
    // guide track: show the recording in the window and keep it with the project (no analysis here)
    if (!capOwned || !transferMode()) return;
    const auto name = hostTrackName().isNotEmpty() ? hostTrackName() : juce::String("guide");
    runOffThread([this, cap = capOwned, name]() -> std::function<void()> {
        auto a = cap->copy();
        juce::File f;
        const juce::String e = a ? writeTransferWav(name, "guide", juce::Uuid().toDashedString().substring(0, 8), *a, f) : juce::String("nothing recorded");
        return [this, a, f, e, name] {
            juce::String err = e;
            if (err.isEmpty()) {
                replaceUnsavedFiles({ f.getFullPathName() });
                session.clear(); err = session.setGuideAudio(f.getFullPathName(), name, a, false);
            }
            const juce::SpinLock::ScopedLockType l(trackLock);
            xferStatus = err.isEmpty() ? juce::String("guide recorded - the dub tracks align to it when playback stops") : err;
        };
    });
}

std::vector<std::pair<double, double>> AlignProcessor::unrecordedRanges(double upToSec) const {
    std::vector<std::pair<double, double>> out;
    if (!capOwned || !transferMode()) return out;
    const double bs = double(Capture::kBlock) / capOwned->rate;
    const size_t nb = std::min(capOwned->blocks, size_t(std::ceil(upToSec / bs)));
    for (size_t b = 0; b < nb;) {
        if (capOwned->covered[b].load()) { ++b; continue; }
        size_t e = b; while (e < nb && !capOwned->covered[e].load()) ++e;
        out.push_back({ double(b) * bs, std::min(upToSec, double(e) * bs) });
        b = e;
    }
    return out;
}

juce::StringArray AlignProcessor::transferOverview() const {
    juce::StringArray lines;
    std::lock_guard<std::mutex> l(hubMutex);
    for (auto* p : hub()) {
        if (p == this || !p->transferMode() || p->xferRole.load() != 0) continue;
        const auto name = p->hostTrackName().isNotEmpty() ? p->hostTrackName() : juce::String("dub track");
        juce::String st;
        const auto ds = p->session.dubs();
        if (!p->capOwned || p->capOwned->coveredBlocks.load() == 0) st = "nothing recorded yet";
        else if (ds.empty()) st = "waiting";
        else {
            const auto& d = ds.front();
            using S = align::DubItem::State;
            st = d.state == S::Done ? juce::String("aligned") : d.state == S::Failed ? "error: " + d.error
               : d.state == S::Running || d.state == S::Waiting ? "aligning " + juce::String(int(100 * d.progress)) + " %" : juce::String("not aligned");
            if (p->usedGuideId != 0 && p->usedGuideId != instanceId) st += " (to another guide)";
        }
        lines.add(name + " - " + st);
    }
    return lines;
}

juce::StringArray AlignProcessor::transferGuideNames() {
    juce::StringArray names;
    std::lock_guard<std::mutex> l(hubMutex);
    for (auto* p : hub())
        if (p->transferMode() && p->xferRole.load() == 1 && p->hostTrackName().isNotEmpty()) names.addIfNotAlreadyThere(p->hostTrackName());
    return names;
}

std::shared_ptr<const align::AlignResult> AlignProcessor::shownResult() const {
    for (const auto& d : session.dubs())
        if (d.result && (d.state == align::DubItem::State::Done || d.state == align::DubItem::State::Stale)) return d.result;
    return {};
}

juce::String AlignProcessor::exportName() const {
    return (hostTrackName().isNotEmpty() ? hostTrackName() : juce::String("dub")) + " aligned";
}

juce::String AlignProcessor::exportAligned(const juce::File& f) const {
    const auto r = shownResult();
    if (!r) return "nothing aligned yet";
    try { align::writeWav(f.getFullPathName().toStdString(), r->aligned, 24); }
    catch (const std::exception& e) { return juce::String("cannot write ") + f.getFullPathName() + ": " + e.what(); }
    return {};
}

juce::File AlignProcessor::exportForDrag() const {
    const auto dir = transferCacheDir().getChildFile("export");
    dir.createDirectory();
    const auto f = dir.getChildFile(exportName().retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_- ").trim() + ".wav");
    return exportAligned(f).isEmpty() ? f : juce::File();
}

bool AlignProcessor::constantOffset(double& medianMs) const {
    const auto r = shownResult();
    const auto f = session.guideFeatures();
    if (!r || !f || r->map.dubFrame.empty()) return false;
    std::vector<double> v;
    for (int i = 0; i < f->n; ++i) if (f->vadMask[size_t(i)]) v.push_back(r->map.offsetMsAt(i * f->hopSec()));
    if (double(v.size()) * f->hopSec() < 4.0) return false;   // too little voice to judge
    std::sort(v.begin(), v.end());
    auto q = [&](double x) { return v[size_t(x * double(v.size() - 1))]; };
    medianMs = q(0.5);
    return std::fabs(medianMs) >= 20.0 && q(0.75) - q(0.25) <= 10.0;
}

juce::AudioProcessorEditor* AlignProcessor::createEditor() { return new AlignEditor(*this); }

void AlignProcessor::getStateInformation(juce::MemoryBlock& mb) {
    auto st = apvts.copyState();
    st.removeChild(st.getChildWithName("UI"), nullptr);
    st.removeChild(st.getChildWithName("FILES"), nullptr);
    st.appendChild(uiState.createCopy(), nullptr);
    juce::ValueTree files("FILES");
    const auto g = session.guide();
    files.setProperty("guide", g.path, nullptr);
    files.setProperty("guideName", g.name, nullptr);
    for (const auto& d : session.dubs()) { juce::ValueTree t("DUB"); t.setProperty("path", d.path, nullptr); t.setProperty("name", d.name, nullptr); t.setProperty("anchors", anchorsToString(d.anchors), nullptr); files.appendChild(t, nullptr); }
    st.appendChild(files, nullptr);
    { std::lock_guard<std::mutex> l(filesMutex); unsavedFiles.clear(); }   // now referenced by a project state: kept
    if (auto xml = st.createXml()) copyXmlToBinary(*xml, mb);
}

void AlignProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size);
    if (!xml) return;
    auto st = juce::ValueTree::fromXml(*xml);
    if (!st.isValid()) return;
    const auto ui = st.getChildWithName("UI"), files = st.getChildWithName("FILES");
    if (ui.isValid()) uiState.copyPropertiesAndChildrenFrom(ui, nullptr);
    st.removeChild(ui, nullptr); st.removeChild(files, nullptr);
    apvts.replaceState(st);
    if (files.isValid()) {
        pendingRestoreGuide = files.getProperty("guide").toString();
        pendingRestoreGuideName = files.getProperty("guideName").toString();
        pendingRestoreDubs.clear(); pendingRestoreAnchors.clear(); pendingRestoreDubNames.clear();
        for (const auto& t : files) {
            pendingRestoreDubs.add(t.getProperty("path").toString()); pendingRestoreAnchors.add(t.getProperty("anchors").toString());
            pendingRestoreDubNames.add(t.getProperty("name").toString());
        }
    }
    selected = int(uiState.getProperty("selected", 0));
    xferRole = int(uiState.getProperty("xferRole", 0));
    restored = true;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AlignProcessor(); }
