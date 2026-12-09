#include "AlignARA.h"
#include <cmath>

namespace align::ara {

// ------------------------------------------------------------------------------------------------ model objects
Modification::Modification(juce::ARAAudioSource* src, ARA::ARAAudioModificationHostRef ref, const juce::ARAAudioModification* clone)
    : juce::ARAAudioModification(src, ref, clone) {
    if (auto* c = dynamic_cast<const Modification*>(clone)) { role = c->role; roleExplicit = c->roleExplicit; guideTrack = c->guideTrack; params = c->params; }
}

Region::~Region() { std::lock_guard<std::mutex> l(ctl->m); ctl->alive = false; ctl->generation++; }

void Region::Ctl::publish(std::shared_ptr<const Rendered> r) {
    if (owned) retired.push_back(owned);
    owned = std::move(r);
    current.store(owned.get());
    collect();
}
void Region::Ctl::collect() {
    const Rendered* busy = inUse.load();
    retired.erase(std::remove_if(retired.begin(), retired.end(), [busy](auto& x) { return x.get() != busy; }), retired.end());
}

// ------------------------------------------------------------------------------------------------ document controller
DocumentController::DocumentController(const ARA::PlugIn::PlugInEntry* entry, const ARA::ARADocumentControllerHostInstance* instance)
    : juce::ARADocumentControllerSpecialisation(entry, instance), juce::Thread("Align ARA worker") {
    startThread(juce::Thread::Priority::low);
    startTimer(200);
    araLog("document controller created");
}

DocumentController::~DocumentController() {
    stopTimer();
    { std::lock_guard<std::mutex> l(jobsMutex); jobs.clear(); }
    signalThreadShouldExit(); wake.signal();
    stopThread(10000);
}

void DocumentController::willBeginEditing(juce::ARADocument*) { lock.enterWrite(); }
void DocumentController::didEndEditing(juce::ARADocument*) {
    lock.exitWrite();
    updateNow();
    araLog("host edit finished: " + describe());
}

juce::String DocumentController::describe() {
    juce::String d;
    auto* doc = getDocument();
    if (!doc) return "no document";
    for (auto* seq : doc->getRegionSequences<juce::ARARegionSequence>()) {
        const char* n = seq->getName();
        d << "[track '" << (n ? juce::String(juce::CharPointer_UTF8(n)) : juce::String("?")) << "':";
        for (auto* r : seq->getPlaybackRegions<Region>()) {
            auto* src = r->getAudioModification()->getAudioSource();
            d << " region " << juce::String(r->getStartInPlaybackTime(), 2) << "+" << juce::String(r->getDurationInPlaybackTime(), 2) << "s "
              << (r->mod()->role == Role::Guide ? "GUIDE" : "DUB") << " src " << juce::String(src->getSampleRate(), 0) << "Hz/"
              << juce::String(src->getChannelCount()) << "ch access " << (src->isSampleAccessEnabled() ? "on" : "off")
              << " state " << juce::String(int(r->ctl->state.load()));
        }
        d << "] ";
    }
    return d.isEmpty() ? "document empty" : d;
}

juce::ARAAudioModification* DocumentController::doCreateAudioModification(juce::ARAAudioSource* src, ARA::ARAAudioModificationHostRef ref,
                                                                           const juce::ARAAudioModification* clone) noexcept {
    return new Modification(src, ref, clone);
}
juce::ARAPlaybackRegion* DocumentController::doCreatePlaybackRegion(juce::ARAAudioModification* m, ARA::ARAPlaybackRegionHostRef ref) noexcept {
    requestUpdate();
    araLog("host created a playback region");
    return new Region(m, ref);
}
juce::ARAPlaybackRenderer* DocumentController::doCreatePlaybackRenderer() noexcept {
    return new PlaybackRenderer(getDocumentController(), *this);
}

void DocumentController::requestUpdate() { updatePending = true; }

void DocumentController::timerCallback() {
    for (auto* r : allRegions()) r->collectGarbage();
    if (updatePending) { updatePending = false; updateNow(); }
}

std::vector<Region*> DocumentController::allRegions() {
    std::vector<Region*> out;
    auto* doc = getDocument();
    if (!doc) return out;
    for (auto* seq : doc->getRegionSequences<juce::ARARegionSequence>())
        for (auto* r : seq->getPlaybackRegions<Region>()) out.push_back(r);
    return out;
}

juce::StringArray DocumentController::guideTrackNames() {
    juce::StringArray names;
    for (auto* r : allRegions())
        if (r->mod()->role == Role::Guide) {
            const char* n = r->getRegionSequence()->getName();
            names.addIfNotAlreadyThere(n ? juce::String(juce::CharPointer_UTF8(n)) : juce::String("(unnamed track)"));
        }
    return names;
}

namespace {
juce::String trackName(juce::ARAPlaybackRegion* r) {
    const char* n = r->getRegionSequence()->getName();
    return n ? juce::String(juce::CharPointer_UTF8(n)) : juce::String("(unnamed track)");
}
juce::String paramString(const AlignParams& p) {
    juce::String s = juce::String(p.flexibility) + "/" + juce::String(p.maxShiftMs) + "/" + juce::String(p.transientProtect) + "/"
         + juce::String(int(p.pitch)) + "/" + juce::String(p.pitchAmount) + "/" + juce::String(p.levelMatch);
    for (const auto& a : p.anchors) s << "/a" << juce::String(a.guideSec, 4) << ":" << juce::String(a.offsetMs, 2);
    return s;
}
}

// signature of everything an alignment depends on; empty = no guide overlaps (plays unchanged)
juce::String DocumentController::signatureFor(Region* r, std::vector<Region*>& guides) {
    guides.clear();
    const double s0 = r->getStartInPlaybackTime(), s1 = s0 + r->getDurationInPlaybackTime();
    for (auto* g : allRegions()) {
        if (g == r || g->mod()->role != Role::Guide || g->getRegionSequence() == r->getRegionSequence()) continue;
        if (r->mod()->guideTrack.isNotEmpty() && trackName(g) != r->mod()->guideTrack) continue;
        const double g0 = g->getStartInPlaybackTime(), g1 = g0 + g->getDurationInPlaybackTime();
        if (g1 <= s0 || g0 >= s1) continue;
        guides.push_back(g);
    }
    if (guides.empty()) return {};
    juce::String sig;
    auto add = [&](juce::ARAPlaybackRegion* x) {
        const auto* src = x->getAudioModification()->getAudioSource();
        sig << juce::String(juce::CharPointer_UTF8(src->getPersistentID().c_str())) << ":" << juce::String(x->getStartInPlaybackTime(), 6) << ":"
            << juce::String(x->getDurationInPlaybackTime(), 6) << ":" << juce::String(x->getStartInAudioModificationTime(), 6) << ":"
            << juce::String(x->getDurationInAudioModificationTime(), 6) << "|";
    };
    add(r);
    for (auto* g : guides) add(g);
    sig << paramString(r->mod()->params);
    return sig;
}

// A fresh reader per job, created here on the message thread and always destroyed there again: the reader registers
// itself as listener of the audio source, which must not race with the host editing the document.
std::shared_ptr<juce::AudioFormatReader> DocumentController::readerFor(juce::ARAAudioSource* src) {
    return std::shared_ptr<juce::AudioFormatReader>(new juce::ARAAudioSourceReader(src), [](juce::AudioFormatReader* r) {
        auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        if (mm == nullptr || mm->isThisTheMessageThread()) delete r;
        else juce::MessageManager::callAsync([r] { delete r; });
    });
}

// Every region gets its audio from a background job into memory (playback never reads from the host while rendering):
// dub regions with an overlapping guide are aligned, guide regions and dubs without guide are loaded unchanged.
void DocumentController::updateNow() {
    bool changed = false;
    std::vector<Region*> guides;
    const double outRate = hostRate.load();
    // roles not chosen in the plug-in follow the track name
    for (auto* r : allRegions())
        if (!r->mod()->roleExplicit) r->mod()->role = trackName(r).containsIgnoreCase("guide") ? Role::Guide : Role::Dub;
    for (auto* r : allRegions()) {
        juce::String sig = r->mod()->role == Role::Dub ? signatureFor(r, guides) : juce::String();
        const bool plain = sig.isEmpty();
        if (plain) {
            guides.clear();
            const auto* src = r->getAudioModification()->getAudioSource();
            sig << "plain|" << juce::String(juce::CharPointer_UTF8(src->getPersistentID().c_str())) << ":" << juce::String(r->getStartInPlaybackTime(), 6) << ":"
                << juce::String(r->getDurationInPlaybackTime(), 6) << ":" << juce::String(r->getStartInAudioModificationTime(), 6);
        }
        sig << "|" << juce::String(outRate, 0);
        if (sig == r->signature) continue;
        auto* src = r->getAudioModification()->getAudioSource();
        if (!src->isSampleAccessEnabled()) { requestUpdate(); continue; }   // try again later
        bool ok = true;
        for (auto* g : guides) ok &= g->getAudioModification()->getAudioSource()->isSampleAccessEnabled();
        if (!ok) { requestUpdate(); continue; }
        r->signature = sig;
        r->ctl->generation++;
        changed = true;
        araLog(juce::String(plain ? "queue load: " : "queue alignment: ") + sig.substring(0, 160));
        Job j;
        j.region = r; j.ctl = r->ctl; j.generation = r->ctl->generation.load(); j.signature = sig; j.params = r->mod()->params;
        j.plain = plain; j.outRate = outRate;
        j.rate = src->getSampleRate(); j.channels = int(src->getChannelCount());
        j.dubReader = readerFor(src);
        j.dubStart = juce::roundToInt(r->getStartInAudioModificationTime() * j.rate);
        j.length = juce::roundToInt(r->getDurationInPlaybackTime() * j.rate);
        j.songStartSample = juce::roundToInt(r->getStartInPlaybackTime() * j.rate);
        j.guideLength = j.length;
        const double s0 = r->getStartInPlaybackTime(), s1 = s0 + r->getDurationInPlaybackTime();
        for (auto* g : guides) {
            auto* gs = g->getAudioModification()->getAudioSource();
            const double g0 = g->getStartInPlaybackTime();
            const double a = std::max(s0, g0), b = std::min(s1, g0 + g->getDurationInPlaybackTime());
            GuideSlice sl; sl.reader = readerFor(gs); sl.srcRate = gs->getSampleRate();
            sl.srcStart = juce::roundToInt((g->getStartInAudioModificationTime() + (a - g0)) * sl.srcRate);
            sl.length = juce::roundToInt((b - a) * sl.srcRate);
            sl.destOffset = juce::roundToInt((a - s0) * j.rate);
            j.guide.push_back(sl);
        }
        r->ctl->state = Region::State::Queued; r->ctl->progress = 0;
        {
            std::lock_guard<std::mutex> l(jobsMutex);
            jobs.erase(std::remove_if(jobs.begin(), jobs.end(), [r](const Job& x) { return x.region == r; }), jobs.end());
            // loading unchanged audio first: playback starts quickly, alignments follow
            if (plain) jobs.push_front(std::move(j)); else jobs.push_back(std::move(j));
        }
        wake.signal();
    }
    if (changed) ++changeCount;
}

void DocumentController::run() {
    while (!threadShouldExit()) {
        wake.wait(200);
        Job j;
        {
            std::lock_guard<std::mutex> l(jobsMutex);
            if (jobs.empty()) continue;
            j = std::move(jobs.front()); jobs.pop_front();
        }
        auto ctl = j.ctl;
        if (ctl->generation != j.generation) continue;
        ctl->state = Region::State::Running;
        auto valid = [&] { return ctl->generation.load() == j.generation && !threadShouldExit(); };   // destructor bumps generation
        try {
            // dub audio (all channels) and guide audio (mono, on the dub's timeline and rate)
            Audio dub; dub.rate = j.rate;
            juce::AudioBuffer<float> buf(std::max(1, j.channels), int(j.length));
            buf.clear();
            if (!j.dubReader->read(&buf, 0, int(j.length), j.dubStart, true, true)) throw std::runtime_error("dub audio not readable");
            for (int c = 0; c < buf.getNumChannels(); ++c) dub.ch.emplace_back(buf.getReadPointer(c), buf.getReadPointer(c) + j.length);
            const double outRate = j.outRate > 0 ? j.outRate : j.rate;
            auto toOut = [&](const Audio& a) { return std::fabs(outRate - a.rate) > 1e-6 ? resample(a, outRate) : a; };
            if (j.plain) {
                auto out = std::make_shared<Rendered>();
                auto res = std::make_shared<AlignResult>();
                res->aligned = toOut(dub);
                out->rate = outRate; out->songStartSample = juce::roundToInt(double(j.songStartSample) / j.rate * outRate);
                out->dubPeaks = Peaks::make(dub); out->result = res; out->plain = true;
                std::lock_guard<std::mutex> l(ctl->m);
                if (ctl->alive && ctl->generation == j.generation) { ctl->publish(out); ctl->state = Region::State::NoGuide; ctl->progress = 1; ++changeCount; }
                continue;
            }
            Audio guide; guide.rate = j.rate; guide.ch.assign(1, std::vector<float>(size_t(j.guideLength), 0.0f));
            for (const auto& sl : j.guide) {
                juce::AudioBuffer<float> gb(int(sl.reader->numChannels), int(sl.length));
                gb.clear();
                if (!sl.reader->read(&gb, 0, int(sl.length), sl.srcStart, true, true)) throw std::runtime_error("guide audio not readable");
                Audio ga; ga.rate = sl.srcRate; ga.ch.assign(1, std::vector<float>(size_t(sl.length), 0.0f));
                for (int c = 0; c < gb.getNumChannels(); ++c)
                    for (int i = 0; i < gb.getNumSamples(); ++i) ga.ch[0][size_t(i)] += gb.getSample(c, i) / float(gb.getNumChannels());
                if (std::fabs(sl.srcRate - j.rate) > 1e-6) ga = resample(ga, j.rate);
                for (size_t i = 0; i < ga.ch[0].size(); ++i) {
                    const auto d = size_t(sl.destOffset) + i;
                    if (d < guide.ch[0].size()) guide.ch[0][d] += ga.ch[0][i];
                }
            }
            if (!valid()) continue;
            Aligner al;
            al.setGuide(guide, [&](double x) { ctl->progress = float(0.2 * x); return valid(); });
            auto res = std::make_shared<AlignResult>(al.align(dub, j.params, [&](double x) { ctl->progress = float(0.2 + 0.8 * x); return valid(); }));
            if (std::fabs(outRate - j.rate) > 1e-6) res->aligned = resample(res->aligned, outRate);
            auto out = std::make_shared<Rendered>();
            out->rate = outRate; out->songStartSample = juce::roundToInt(double(j.songStartSample) / j.rate * outRate);
            out->guidePeaks = Peaks::make(guide); out->dubPeaks = Peaks::make(dub); out->alignedPeaks = Peaks::make(res->aligned);
            out->guideFeatures = std::make_shared<Features>(al.guideFeatures());
            out->guidePitch = std::make_shared<PitchTrack>(al.guidePitch());
            out->result = res;
            bool published = false;
            {
                std::lock_guard<std::mutex> l(ctl->m);
                if (ctl->alive && ctl->generation == j.generation) { ctl->publish(out); ctl->state = Region::State::Done; ctl->progress = 1; published = true; }
            }
            if (published) {
                ++changeCount;
                Region* region = j.region; const int gen = j.generation;
                if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
                    juce::MessageManager::callAsync([ctl, gen, region] {
                        { std::lock_guard<std::mutex> l(ctl->m); if (!ctl->alive || ctl->generation != gen) return; }
                        region->getAudioModification()->notifyContentChanged(juce::ARAContentUpdateScopes::samplesAreAffected(), true);
                    });
            }
            araLog("alignment done");
        } catch (const Cancelled&) {
        } catch (const std::exception& e) {
            araLog(juce::String("alignment failed: ") + e.what());
            std::lock_guard<std::mutex> l(ctl->m);
            if (ctl->alive && ctl->generation == j.generation) { ctl->error = e.what(); ctl->state = Region::State::Failed; ++changeCount; }
        }
    }
}

// archive: per audio modification its role, guide track and settings
bool DocumentController::doStoreObjectsToStream(juce::ARAOutputStream& out, const juce::ARAStoreObjectsFilter* filter) noexcept {
    const auto& mods = filter->getAudioModificationsToStore<Modification>();
    if (!out.writeInt64(3) || !out.writeInt64(juce::int64(mods.size()))) return false;   // format version, count
    for (auto* m : mods) {
        const auto& p = m->params;
        if (!out.writeString(m->getPersistentID()) || !out.writeInt64(int(m->role) | (m->roleExplicit ? 2 : 0)) || !out.writeString(m->guideTrack.toRawUTF8())
            || !out.writeDouble(p.flexibility) || !out.writeDouble(p.maxShiftMs) || !out.writeDouble(p.transientProtect)
            || !out.writeInt64(int(p.pitch)) || !out.writeDouble(p.pitchAmount) || !out.writeDouble(p.levelMatch))
            return false;
        if (!out.writeInt64(juce::int64(p.anchors.size()))) return false;   // v3: sync points
        for (const auto& a : p.anchors) if (!out.writeDouble(a.guideSec) || !out.writeDouble(a.offsetMs)) return false;
    }
    return true;
}

bool DocumentController::doRestoreObjectsFromStream(juce::ARAInputStream& in, const juce::ARARestoreObjectsFilter* filter) noexcept {
    const auto version = in.readInt64();
    if (version < 1 || version > 3) return false;
    const auto n = in.readInt64();
    for (juce::int64 i = 0; i < n && !in.failed(); ++i) {
        const juce::String id = in.readString();
        const auto role = in.readInt64(); const juce::String guide = in.readString();
        AlignParams p;
        p.flexibility = in.readDouble(); p.maxShiftMs = in.readDouble(); p.transientProtect = in.readDouble();
        p.pitch = AlignParams::Pitch(int(in.readInt64())); p.pitchAmount = in.readDouble(); p.levelMatch = in.readDouble();
        if (version >= 3) {
            const auto na = in.readInt64();
            for (juce::int64 q = 0; q < na && q < 10000 && !in.failed(); ++q) { Anchor a; a.guideSec = in.readDouble(); a.offsetMs = in.readDouble(); p.anchors.push_back(a); }
        }
        if (auto* m = filter->getAudioModificationToRestoreStateWithID<Modification>(id.toRawUTF8())) {
            m->role = (role & 1) ? Role::Guide : Role::Dub; m->roleExplicit = version == 1 || (role & 2) != 0;
            m->guideTrack = guide; m->params = p;
        }
    }
    requestUpdate();
    return !in.failed();
}

// ------------------------------------------------------------------------------------------------ playback renderer
void PlaybackRenderer::prepareToPlay(double sampleRate, int maxBlockIn, int numChannels, juce::AudioProcessor::ProcessingPrecision,
                                     AlwaysNonRealtime alwaysNonRealtime) {
    rate = sampleRate; maxBlock = maxBlockIn; channels = numChannels;
    if (std::fabs(controller.hostRate.load() - sampleRate) > 1e-6) { controller.hostRate = sampleRate; controller.requestUpdate(); }
    araLog("renderer prepared: " + juce::String(sampleRate, 0) + " Hz, block " + juce::String(maxBlockIn) + ", " + juce::String(numChannels)
           + " ch, regions " + juce::String(int(getPlaybackRegions().size())));
    temp.setSize(channels, maxBlock);
    passthrough.clear();
    for (auto* r : getPlaybackRegions()) {
        auto* src = r->getAudioModification()->getAudioSource();
        if (passthrough.count(src)) continue;
        auto rd = std::make_unique<juce::ARAAudioSourceReader>(src);
        if (alwaysNonRealtime == AlwaysNonRealtime::yes) passthrough[src] = std::move(rd);
        else passthrough[src] = std::make_unique<juce::BufferingAudioReader>(rd.release(), *readAhead, std::max(4 * maxBlock, int(2 * rate)));
    }
}

void PlaybackRenderer::releaseResources() { passthrough.clear(); }
void PlaybackRenderer::didAddPlaybackRegion(ARA::PlugIn::PlaybackRegion*) noexcept { araLog("host added a region to the playback renderer"); controller.requestUpdate(); }
void PlaybackRenderer::willRemovePlaybackRegion(ARA::PlugIn::PlaybackRegion*) noexcept { araLog("host removed a region from the playback renderer"); }

bool PlaybackRenderer::processBlock(juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime realtime,
                                    const juce::AudioPlayHead::PositionInfo& pos) noexcept {
    const auto lk = controller.processingLock();
    buffer.clear();
    if (!lk.isLocked()) return true;
    if (!pos.getIsPlaying()) return true;
    const int n = buffer.getNumSamples();
    const auto block = juce::Range<juce::int64>::withStartAndLength(pos.getTimeInSamples().orFallback(0), n);
    bool ok = true;
    for (auto* pr : getPlaybackRegions()) {
        auto* r = static_cast<Region*>(pr);
        const auto songRange = r->getSampleRange(rate, juce::ARAPlaybackRegion::IncludeHeadAndTail::no);
        const auto range = block.getIntersectionWith(songRange);
        if (range.isEmpty()) continue;
        auto* src = r->getAudioModification()->getAudioSource();
        const int off = int(range.getStart() - block.getStart()), len = int(range.getLength());
        // audio prepared in memory by the background thread (aligned dub, or unchanged audio)
        const Rendered* res = r->acquire();
        if (res && res->result && std::fabs(res->rate - rate) < 1e-6) {
            const auto& a = res->result->aligned;
            for (int c = 0; c < buffer.getNumChannels(); ++c) {
                const auto& ch = a.ch[size_t(std::min(c, a.channels() - 1))];
                for (int i = 0; i < len; ++i) {
                    const auto k = range.getStart() + i - res->songStartSample;
                    if (k >= 0 && k < juce::int64(ch.size())) buffer.addSample(c, off + i, ch[size_t(k)]);
                }
            }
            r->release();
            continue;
        }
        r->release();
        if (std::fabs(src->getSampleRate() - rate) > 1e-6) { ok = false; lastProblem = 1; controller.lastProblem = 1; controller.lastProblemMs = juce::Time::getMillisecondCounter(); continue; }
        // unchanged audio (guide regions, dubs without result)
        auto it = passthrough.find(src);
        if (it == passthrough.end()) { ok = false; lastProblem = 2; controller.lastProblem = 2; controller.lastProblemMs = juce::Time::getMillisecondCounter(); continue; }
        if (auto* br = dynamic_cast<juce::BufferingAudioReader*>(it->second.get())) br->setReadTimeout(realtime == juce::AudioProcessor::Realtime::no ? 100 : 0);
        const auto srcStart = range.getStart() - songRange.getStart() + juce::roundToInt(r->getStartInAudioModificationTime() * rate);
        temp.clear(0, len);
        if (!it->second->read(&temp, 0, len, srcStart, true, true)) { ok = false; lastProblem = 3; controller.lastProblem = 3; controller.lastProblemMs = juce::Time::getMillisecondCounter(); continue; }
        for (int c = 0; c < buffer.getNumChannels(); ++c) buffer.addFrom(c, off, temp, std::min(c, temp.getNumChannels() - 1), 0, len);
    }
    return ok;
}
} // namespace align::ara

const ARA::ARAFactory* JUCE_CALLTYPE createARAFactory() {
    return juce::ARADocumentControllerSpecialisation::createARAFactory<align::ara::DocumentController>();
}
