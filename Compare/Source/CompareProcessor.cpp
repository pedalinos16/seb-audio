#include "CompareProcessor.h"
#include "CompareEditor.h"

using namespace compare;
namespace cpp = compare::params;

class AnalysisThread : public juce::Thread {
public:
    explicit AnalysisThread(CompareProcessor& p) : juce::Thread("Compare analysis"), proc(p) {}
    void run() override { while (!threadShouldExit()) { proc.analysisStep(); wait(50); } }
private:
    CompareProcessor& proc;
};

static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<AudioParameterBool>(ParameterID { cpp::kListen, 1 }, "Reference", false));
    l.add(std::make_unique<AudioParameterInt>(ParameterID { cpp::kSelected, 1 }, "Selected Track", 0, kSlots - 1, 0));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { cpp::kMirror, 1 }, "Mirror", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { cpp::kMix, 1 }, "Mix Original + Reference", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { cpp::kMatchOn, 1 }, "Level Match", true));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { cpp::kMatchMode, 1 }, "Level Match Mode", StringArray { "Match to Original", "Match to Quietest", "All to -14 LUFS" }, 0));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { cpp::kMatchAll, 1 }, "Level Match All Tracks", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { cpp::kSoloOn, 1 }, "Frequency Solo", false));
    auto logR = [](float a, float b) { return NormalisableRange<float>(a, b, [](float s, float e, float v) { return s * std::pow(e / s, v); }, [](float s, float e, float v) { return std::log(v / s) / std::log(e / s); }); };
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { cpp::kSoloLo, 1 }, "Solo Low", logR(20.0f, 20000.0f), 200.0f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { cpp::kSoloHi, 1 }, "Solo High", logR(20.0f, 20000.0f), 2000.0f));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { cpp::kOrigGain, 1 }, "Original Gain", NormalisableRange<float>(-48.0f, 24.0f, 0.01f), 0.0f));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { cpp::kBypass, 1 }, "Bypass", false));
    return l;
}

CompareProcessor::CompareProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Send", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undo, "PARAMS", layout()) {
    formats.registerBasicFormats();
    for (auto id : { cpp::kListen, cpp::kSelected, cpp::kMirror, cpp::kMix, cpp::kSoloOn, cpp::kSoloLo, cpp::kSoloHi, cpp::kOrigGain })
        { apvts.addParameterListener(id, this); parameterChanged(id, apvts.getRawParameterValue(id)->load()); }
    uiState.setProperty("width", 900, nullptr); uiState.setProperty("height", 640, nullptr);
    sendRing.open();
    analysisThread = std::make_unique<AnalysisThread>(*this);
    startTimerHz(10);
}
CompareProcessor::~CompareProcessor() { if (analysisThread) analysisThread->stopThread(2000); pool.removeAllJobs(true, 10000); }

void CompareProcessor::analysisStep() {
    std::vector<float> L, R; std::vector<compare::AnalysisFrame> out;
    for (auto [la, feed] : { std::pair { &liveOrig, &engine.origFeed }, std::pair { &liveRef, &engine.refFeed } }) {
        const int64_t w = feed->write.load(std::memory_order_acquire);
        if (feed->buf.empty()) continue;
        if (w - la->read > feed->size) la->read = w - feed->size;   // fell behind: skip
        const int64_t n = w - la->read; if (n <= 0) continue;
        L.resize(size_t(n)); R.resize(size_t(n));
        for (int64_t i = 0; i < n; ++i) { const size_t k = size_t((la->read + i) % feed->size); L[size_t(i)] = feed->buf[2 * k]; R[size_t(i)] = feed->buf[2 * k + 1]; }
        la->read = w;
        out.clear(); la->an.push(L.data(), R.data(), int(n), out);
        std::lock_guard<std::mutex> lk(analysisMutex);
        for (const auto& f : out) { la->recent.push_back(f); la->all.add(f); if (la->recent.size() > 100) la->recent.pop_front(); }
    }
}

void CompareProcessor::resetAnalysis() {
    std::lock_guard<std::mutex> lk(analysisMutex);
    for (auto* la : { &liveOrig, &liveRef }) { la->recent.clear(); la->all = {}; }
}

CompareProcessor::Analysis CompareProcessor::analysis(int refresh) {
    Analysis t;
    compare::Summary so, sr; bool haveR = false;
    {
        std::lock_guard<std::mutex> lk(analysisMutex);
        auto window = [&](LiveAnalysis& la) {
            if (refresh >= 2) return la.all.get();
            const int want = refresh == 0 ? 30 : 100, n = std::min(want, int(la.recent.size()));
            std::vector<compare::AnalysisFrame> v(la.recent.end() - n, la.recent.end());
            return compare::summarize(v.data(), n);
        };
        so = window(liveOrig);
        const int sel = int(apvts.getRawParameterValue(cpp::kSelected)->load());
        if (sel == kSendSlot) { sr = window(liveRef); haveR = sr.frames > 0; }
        else if (const auto* tr = owned[size_t(sel)].get()) {
            const auto& si = slotInfo[size_t(sel)];
            sr = (si.activeLoop >= 0 && si.activeLoop < int(si.loops.size())) ? tr->summary(si.loops[size_t(si.activeLoop)].start, si.loops[size_t(si.activeLoop)].end) : tr->summary();
            haveR = sr.frames > 0;
        }
    }
    t.origFrames = so.frames; t.haveRef = haveR && so.frames > 0;
    t.widthOrig = so.width; t.widthRef = sr.width;
    if (t.haveRef) {
        t.line = compare::levelLine(so, sr); t.punch = compare::punchDiff(so, sr);
        for (int b = 0; b < compare::kPunchBands; ++b) t.punchValid[size_t(b)] = so.crestValid[size_t(b)] && sr.crestValid[size_t(b)];
    }
    return t;
}

void CompareProcessor::parameterChanged(const juce::String& id, float v) {
    if (id == cpp::kListen) engine.listenRef = v > 0.5f;
    else if (id == cpp::kSelected) engine.selected = int(v);
    else if (id == cpp::kMirror) engine.mirror = v > 0.5f;
    else if (id == cpp::kMix) engine.mixBoth = v > 0.5f;
    else if (id == cpp::kSoloOn) engine.soloOn = v > 0.5f;
    else if (id == cpp::kSoloLo) engine.soloLo = v;
    else if (id == cpp::kSoloHi) engine.soloHi = v;
    else if (id == cpp::kOrigGain) engine.origGainDb = v;
}

bool CompareProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (!(in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()))) return false;
    if (l.inputBuses.size() > 1) { const auto sc = l.getChannelSet(true, 1); if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false; }
    return true;
}

void CompareProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    const bool rateChanged = std::abs(sampleRate - currentRate.load()) > 1e-6;
    currentRate = sampleRate;
    if (analysisThread) analysisThread->stopThread(2000);
    engine.prepare(sampleRate, std::max(samplesPerBlock, 64), getTotalNumOutputChannels());
    for (auto* la : { &liveOrig, &liveRef }) { la->an.prepare(sampleRate); la->recent.clear(); la->all = {}; la->read = 0; }
    sendBuf.setSize(2, std::max(samplesPerBlock, 64) * 2); sendBufD.setSize(2, std::max(samplesPerBlock, 64) * 2);
    prepared = true;
    if (analysisThread) analysisThread->startThread();
    if (rateChanged) {   // references must be at the session rate: reload them
        juce::StringArray paths;
        for (int s = 0; s < kMaxTracks; ++s) if (slotInfo[size_t(s)].path.isNotEmpty()) paths.add(slotInfo[size_t(s)].path);
        if (!paths.isEmpty()) { for (int s = 0; s < kMaxTracks; ++s) if (owned[size_t(s)]) { auto n = slotInfo[size_t(s)]; removeSlot(s); slotInfo[size_t(s)] = n; slotInfo[size_t(s)].loading = true; }
            juce::MessageManager::callAsync([this, paths] { addFiles(paths); }); }
    }
}

template <typename T>
void CompareProcessor::processT(juce::AudioBuffer<T>& buffer) {
    juce::ScopedNoDenormals noDenormals;
    auto main = getBusBuffer(buffer, true, 0);
    const int n = main.getNumSamples(), nch = juce::jmin(2, main.getNumChannels());
    bool playing = true; int64_t pos = 0;
    if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) {
        playing = p->getIsPlaying(); pos = p->getTimeInSamples().orFallback(0);
        if (auto b = p->getBpm()) hostBpm = *b;
    }
    const T* const* sc = nullptr; int scCh = 0; juce::AudioBuffer<T> scBuf;
    if (getBusCount(true) > 1 && getBus(true, 1)->isEnabled()) { scBuf = getBusBuffer(buffer, true, 1); scCh = juce::jmin(2, scBuf.getNumChannels()); if (scCh > 0) sc = scBuf.getArrayOfReadPointers(); }
    if (scCh == 0 && playing && sendRing.isOpen() && n <= sendBuf.getNumSamples()) {   // send companion plugin
        float* L = sendBuf.getWritePointer(0); float* R = sendBuf.getWritePointer(1);
        if (sendRing.read(L, R, n, pos)) {
            if constexpr (std::is_same_v<T, float>) { sc = sendBuf.getArrayOfReadPointers(); }
            else { for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) sendBufD.setSample(c, i, double(sendBuf.getSample(c, i))); sc = sendBufD.getArrayOfReadPointers(); }
            scCh = 2;
        }
    }
    sendConnected = scCh > 0 || sendRing.connected();
    if (apvts.getRawParameterValue(cpp::kBypass)->load() > 0.5f) return;   // bypass: the original passes untouched
    engine.process(main.getArrayOfWritePointers(), nch, n, playing, pos, sc, scCh);
}
void CompareProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT(b); }
void CompareProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT(b); }

// ---------------------------------------------------------------- tracks
void CompareProcessor::addFiles(const juce::StringArray& paths) {
    for (const auto& path : paths) {
        int slot = -1;
        for (int s = 0; s < kMaxTracks; ++s) if (slotInfo[size_t(s)].path == path && slotInfo[size_t(s)].loading) { slot = s; break; }
        if (slot < 0) for (int s = 0; s < kMaxTracks; ++s) if (!owned[size_t(s)] && !slotInfo[size_t(s)].loading) { slot = s; break; }
        if (slot < 0) break;
        auto& si = slotInfo[size_t(slot)];
        if (si.path != path) { si = SlotInfo{}; si.name = juce::File(path).getFileNameWithoutExtension(); si.path = path; }
        si.loading = true; ++pendingLoads;
        const double rate = currentRate.load();
        pool.addJob([this, slot, path, rate] {
            std::unique_ptr<compare::Track> t;
            if (auto reader = std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(juce::File(path)))) {
                const auto n = int(std::min<juce::int64>(reader->lengthInSamples, juce::int64(rate * 60 * 20)));   // max 20 minutes
                juce::AudioBuffer<float> b(int(std::max(1u, std::min(2u, reader->numChannels))), n);
                reader->read(&b, 0, n, 0, true, true);
                t = compare::makeTrack(juce::File(path).getFileNameWithoutExtension().toStdString(), path.toStdString(), b.getReadPointer(0),
                                       b.getNumChannels() > 1 ? b.getReadPointer(1) : nullptr, n, reader->sampleRate, rate);
            }
            juce::MessageManager::callAsync([this, slot, tp = t.release()] { install(slot, std::unique_ptr<compare::Track>(tp)); --pendingLoads; });
        });
    }
    sendChangeMessage();
}

void CompareProcessor::install(int s, std::unique_ptr<compare::Track> t) {
    auto& si = slotInfo[size_t(s)]; si.loading = false;
    if (!t) { si = SlotInfo{}; sendChangeMessage(); return; }
    si.lufsWhole = t->loudness();
    if (owned[size_t(s)]) { retired.push_back({ std::move(owned[size_t(s)]), engine.epoch.load() }); }
    owned[size_t(s)] = std::move(t);
    engine.slots[size_t(s)].track.store(owned[size_t(s)].get(), std::memory_order_release);
    syncSlotToEngine(s);
    sendChangeMessage();
}

void CompareProcessor::removeSlot(int s) {
    engine.slots[size_t(s)].track.store(nullptr, std::memory_order_release);
    if (owned[size_t(s)]) retired.push_back({ std::move(owned[size_t(s)]), engine.epoch.load() });
    slotInfo[size_t(s)] = SlotInfo{};
    syncSlotToEngine(s); sendChangeMessage();
}

void CompareProcessor::syncSlotToEngine(int s) {
    const auto& si = slotInfo[size_t(s)]; auto& sl = engine.slots[size_t(s)];
    sl.gainDb = si.gainDb; sl.align = si.align;
    if (si.activeLoop >= 0 && si.activeLoop < int(si.loops.size())) { sl.loopStart = si.loops[size_t(si.activeLoop)].start; sl.loopEnd = si.loops[size_t(si.activeLoop)].end; }
    else { sl.loopStart = -1; sl.loopEnd = -1; }
}

void CompareProcessor::setSlotGain(int s, float db, bool disengage) {
    slotInfo[size_t(s)].gainDb = juce::jlimit(-48.0f, 24.0f, db); syncSlotToEngine(s);
    if (disengage) if (auto* p = apvts.getParameter(cpp::kMatchOn)) p->setValueNotifyingHost(0.0f);
    sendChangeMessage();
}
void CompareProcessor::setOrigGain(float db, bool disengage) {
    if (auto* p = apvts.getParameter(cpp::kOrigGain)) p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(-48.0f, 24.0f, db)));
    if (disengage) if (auto* p = apvts.getParameter(cpp::kMatchOn)) p->setValueNotifyingHost(0.0f);
}

int64_t CompareProcessor::snapToBeat(int64_t pos) const {
    const double beat = 60.0 / std::max(20.0, hostBpm.load()) * currentRate.load();
    return int64_t(std::llround(double(pos) / beat) * beat);
}
void CompareProcessor::addLoop(int s, int64_t a, int64_t b) {
    if (b < a) std::swap(a, b);
    a = snapToBeat(a); b = snapToBeat(b);
    if (b <= a) b = a + int64_t(60.0 / std::max(20.0, hostBpm.load()) * currentRate.load());
    auto& si = slotInfo[size_t(s)]; si.loops.push_back({ a, b }); syncSlotToEngine(s); sendChangeMessage();
}
void CompareProcessor::activateLoop(int s, int idx) {
    auto& si = slotInfo[size_t(s)]; si.activeLoop = idx; syncSlotToEngine(s);
    if (idx >= 0 && idx < int(si.loops.size())) engine.seekTo = si.loops[size_t(idx)].start;
    sendChangeMessage();
}
void CompareProcessor::removeLoop(int s, int idx) {
    auto& si = slotInfo[size_t(s)]; if (idx < 0 || idx >= int(si.loops.size())) return;
    si.loops.erase(si.loops.begin() + idx);
    if (si.activeLoop == idx) si.activeLoop = -1; else if (si.activeLoop > idx) --si.activeLoop;
    syncSlotToEngine(s); sendChangeMessage();
}
void CompareProcessor::moveLoop(int s, int idx, int64_t a, int64_t b) {
    auto& si = slotInfo[size_t(s)]; if (idx < 0 || idx >= int(si.loops.size())) return;
    if (b < a) std::swap(a, b);
    si.loops[size_t(idx)] = { snapToBeat(a), std::max(snapToBeat(b), snapToBeat(a) + 1) }; syncSlotToEngine(s); sendChangeMessage();
}

double CompareProcessor::refLoudness(int s) const {
    const auto* t = owned[size_t(s)].get(); if (!t) return -200;
    const auto& si = slotInfo[size_t(s)];
    if (si.activeLoop >= 0 && si.activeLoop < int(si.loops.size())) return t->loudness(si.loops[size_t(si.activeLoop)].start, si.loops[size_t(si.activeLoop)].end);
    return si.lufsWhole;
}

void CompareProcessor::requestAlign(bool all) {
    std::vector<float> cap; int64_t hp = 0; engine.captureSnapshot(cap, hp);
    const int sel = int(apvts.getRawParameterValue(cpp::kSelected)->load());
    std::vector<std::pair<int, const compare::Track*>> todo;
    for (int s = 0; s < kMaxTracks; ++s) if (owned[size_t(s)] && (all || s == sel)) todo.push_back({ s, owned[size_t(s)].get() });
    if (todo.empty() || cap.size() < 48000) return;
    pool.addJob([this, cap = std::move(cap), hp, todo] {
        for (auto [s, t] : todo) {
            const auto r = compare::findAlignment(cap.data(), int(cap.size()), hp, *t);
            juce::MessageManager::callAsync([this, s = s, r] { lastAlignScore = r.score; if (r.score >= kAlignMinScore) { setManualAlign(s, r.offset); sendChangeMessage(); } });
        }
    });
}

bool CompareProcessor::waitForLoads(int timeoutMs) {
    const auto t0 = juce::Time::getMillisecondCounter();
#if JUCE_MODAL_LOOPS_PERMITTED
    while (pendingLoads.load() > 0 && juce::Time::getMillisecondCounter() - t0 < juce::uint32(timeoutMs)) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
#else
    juce::ignoreUnused(t0, timeoutMs);
#endif
    return pendingLoads.load() == 0;
}

// ---------------------------------------------------------------- timer: level match, retire
void CompareProcessor::timerCallback() {
    // level match (message thread)
    if (apvts.getRawParameterValue(cpp::kMatchOn)->load() > 0.5f) {
        double orig = engine.origMeter.integrated.load();
        if (orig <= -150) orig = engine.origMeter.shortTerm.load();
        std::array<double, kSlots> ref; ref.fill(-200);
        for (int s = 0; s < kMaxTracks; ++s) ref[size_t(s)] = refLoudness(s);
        if (sendConnected.load()) ref[size_t(kSendSlot)] = engine.refMeter.integrated.load() - slotInfo[size_t(kSendSlot)].gainDb;   // send: measured live
        compare::Gains cur; cur.orig = apvts.getRawParameterValue(cpp::kOrigGain)->load();
        for (int s = 0; s < kSlots; ++s) cur.ref[size_t(s)] = slotInfo[size_t(s)].gainDb;
        const auto g = compare::levelMatch(compare::Match(1 + int(apvts.getRawParameterValue(cpp::kMatchMode)->load())), apvts.getRawParameterValue(cpp::kMatchAll)->load() > 0.5f,
                                           int(apvts.getRawParameterValue(cpp::kSelected)->load()), orig, ref, cur);
        bool changed = false;
        for (int s = 0; s < kSlots; ++s) if (std::abs(g.ref[size_t(s)] - cur.ref[size_t(s)]) > 0.01) { slotInfo[size_t(s)].gainDb = float(g.ref[size_t(s)]); syncSlotToEngine(s); changed = true; }
        if (std::abs(g.orig - cur.orig) > 0.01) setOrigGain(float(g.orig), false);
        if (changed) sendChangeMessage();
    }
    // delete retired tracks once the audio thread has moved on (or is not running)
    const uint64_t ep = engine.epoch.load();
    retired.erase(std::remove_if(retired.begin(), retired.end(), [&](const Retired& r) { return ep >= r.epoch + 2 || !prepared.load(); }), retired.end());
}

// ---------------------------------------------------------------- state
void CompareProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("CompareState"); root.setProperty("version", 1, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr); root.addChild(uiState.createCopy(), -1, nullptr);
    juce::ValueTree tracks("Tracks");
    for (int s = 0; s < kMaxTracks; ++s) {
        const auto& si = slotInfo[size_t(s)]; if (si.path.isEmpty()) continue;
        juce::ValueTree t("Track"); t.setProperty("slot", s, nullptr); t.setProperty("path", si.path, nullptr); t.setProperty("name", si.name, nullptr);
        t.setProperty("gain", si.gainDb, nullptr); t.setProperty("align", juce::int64(si.align), nullptr); t.setProperty("activeLoop", si.activeLoop, nullptr);
        for (const auto& l : si.loops) { juce::ValueTree lt("Loop"); lt.setProperty("start", juce::int64(l.start), nullptr); lt.setProperty("end", juce::int64(l.end), nullptr); t.addChild(lt, -1, nullptr); }
        tracks.addChild(t, -1, nullptr);
    }
    root.addChild(tracks, -1, nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}
void CompareProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size); if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml); if (!root.hasType("CompareState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
    for (int s = 0; s < kMaxTracks; ++s) if (owned[size_t(s)] || slotInfo[size_t(s)].path.isNotEmpty()) removeSlot(s);
    juce::StringArray paths;
    for (const auto& t : root.getChildWithName("Tracks")) {
        const int s = juce::jlimit(0, kMaxTracks - 1, int(t.getProperty("slot")));
        auto& si = slotInfo[size_t(s)];
        si.path = t.getProperty("path").toString(); si.name = t.getProperty("name").toString(); si.gainDb = float(t.getProperty("gain"));
        si.align = juce::int64(t.getProperty("align")); si.activeLoop = int(t.getProperty("activeLoop", -1)); si.loading = true;
        for (const auto& l : t) si.loops.push_back({ juce::int64(l.getProperty("start")), juce::int64(l.getProperty("end")) });
        paths.add(si.path);
    }
    if (!paths.isEmpty()) addFiles(paths);
    for (int s = 0; s < kSlots; ++s) syncSlotToEngine(s);
}

juce::AudioProcessorEditor* CompareProcessor::createEditor() { return new CompareEditor(*this); }
#ifndef COMPARE_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CompareProcessor(); }
#endif
