#include "RevealProcessor.h"
#include "RevealEditor.h"
#include "maskcore/RevealFormat.h"

RevealProcessor::RevealProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undo, "PARAMS", reveal::params::createLayout()) {
    refs.bind(apvts);
    uiState.setProperty("width", 1040, nullptr); uiState.setProperty("height", 660, nullptr);
    uiState.setProperty("axis", 0, nullptr);
    uiState.setProperty("role", 1, nullptr); uiState.setProperty("group", "Default", nullptr); uiState.setProperty("offsetMs", 0.0, nullptr);
    analysis.setBus(&bus);
    openBus();
    uiState.addListener(this);
    startTimerHz(10);
}

RevealProcessor::~RevealProcessor() { stopTimer(); uiState.removeListener(this); analysis.stop(); bus.close(); }

void RevealProcessor::openBus() {
    // message thread; the worker thread must not publish meanwhile
    const bool wasRunning = analysis.sampleRate() > 0 && getSampleRate() > 0;
    analysis.stop();
    bus.open(groupName().toStdString());
    lastName = displayName(); lastRole = int(role());
    lastColour = uint32_t(int(uiState.getProperty("hostTrackColour", 0))); lastPriority = int(priority());
    bus.claim(lastName.toStdString(), role(), lastColour, getSampleRate() > 0 ? getSampleRate() : 48000.0, 2.5, lastPriority);
    cmdSeq = 0xffffffffu; setSeq = 0; haveLocal = false;
    if (wasRunning) analysis.startThread();
}

void RevealProcessor::valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier& id) {
    if (id == juce::Identifier("group")) openBus();
}

int RevealProcessor::otherInstances() const {
    maskcore::bus::InstanceInfo inf[maskcore::bus::kSlots];
    const int n = bus.list(inf, maskcore::bus::kSlots);
    int live = 0; for (int i = 0; i < n; ++i) live += inf[i].alive ? 1 : 0;
    return live;
}

juce::String RevealProcessor::busStatus() const {
    switch (bus.backend()) {
        case maskcore::bus::SharedBus::Backend::Shm: return "shared memory";
        case maskcore::bus::SharedBus::Backend::File: return "shared file";
        case maskcore::bus::SharedBus::Backend::None: break;
    }
    return "unavailable";
}

bool RevealProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (!(in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()))) return false;
    if (l.inputBuses.size() > 1) {
        const auto sc = l.getChannelSet(true, 1);
        if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

float RevealProcessor::nextNoise() noexcept {
    rng = rng * 1664525u + 1013904223u;
    const double w = (double(rng >> 8) / 8388608.0 - 1.0);   // uniform -1..1
    pk[0] = 0.99886 * pk[0] + w * 0.0555179; pk[1] = 0.99332 * pk[1] + w * 0.0750759; pk[2] = 0.96900 * pk[2] + w * 0.1538520;
    pk[3] = 0.86650 * pk[3] + w * 0.3104856; pk[4] = 0.55000 * pk[4] + w * 0.5329522; pk[5] = -0.7616 * pk[5] - w * 0.0168980;
    const double y = pk[0] + pk[1] + pk[2] + pk[3] + pk[4] + pk[5] + pk[6] + w * 0.5362;
    pk[6] = w * 0.115926;
    return float(y);
}

void RevealProcessor::applyMeasuredSpl(float splOfNoise) {
    namespace rp = reveal::params;
    const float cal = juce::jlimit(70.0f, 110.0f, splOfNoise - kNoiseDbfs);   // full-scale sine = noise + 20 dB
    undo.beginNewTransaction("Reveal calibration");
    auto set = [this](const juce::String& id, float v) {
        if (auto* p = apvts.getParameter(id)) { p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(v)); p->endChangeGesture(); }
    };
    set(headphones() ? rp::kCalSplHp : rp::kCalSpl, cal);
    set(rp::kLevelMode, 3.0f);
}

void RevealProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentRate = sampleRate;
    {   // noise gain: measure the generator's RMS once (no allocation), target -20 dBFS RMS re a full-scale sine
        rng = 22222; std::fill(std::begin(pk), std::end(pk), 0.0);
        double ms = 0; const int n = int(sampleRate * 10);
        for (int i = 0; i < n; ++i) { const double v = nextNoise(); ms += v * v; }
        noiseGain = std::pow(10.0, kNoiseDbfs / 20.0) * std::sqrt(0.5) / std::sqrt(ms / n);
        noiseFade = 0;
    }
    analysis.prepare(sampleRate, samplesPerBlock);
    unmask.setParams(refs.read());
    unmask.prepare(sampleRate, samplesPerBlock);
    // the timer work touches the value trees and parameters: only on the message thread (hosts may prepare elsewhere)
    if (juce::MessageManager::existsAndIsCurrentThread()) timerCallback();
    wantedLatency = unmask.latencySamples();
    setLatencySamples(wantedLatency);
}

namespace {
const juce::String& suggestionParam(int i) {
    static const juce::String ids[6] = { reveal::params::kMode, reveal::params::kFreqLo, reveal::params::kFreqHi,
                                         reveal::params::kMaxCut, reveal::params::kAmount, reveal::params::kSensitivity };
    return ids[i];
}
}

void RevealProcessor::applyCommand(const maskcore::bus::SharedBus::Command& c) {
    if (c.kind == 1) { undoSuggestion(); return; }
    auto raw = [this](int i) { return apvts.getRawParameterValue(suggestionParam(i))->load(); };
    if (!suggestion.active) for (int i = 0; i < 6; ++i) suggestion.before[size_t(i)] = raw(i);   // keep the state before the first one
    undo.beginNewTransaction("Reveal suggestion");
    const float v[6] = { c.mode, c.freqLo, c.freqHi, c.maxCut, c.amount, c.sensitivity };
    for (int i = 0; i < 6; ++i)
        if (auto* p = apvts.getParameter(suggestionParam(i))) { p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(v[i])); p->endChangeGesture(); }
    for (int i = 0; i < 6; ++i) suggestion.applied[size_t(i)] = raw(i);
    suggestion.active = true; suggestion.fromSlot = c.from;
    suggestion.from = c.from == bus.slotIndex() ? juce::String("this window") : juce::String();
    if (suggestion.from.isEmpty()) {
        maskcore::bus::InstanceInfo inf[maskcore::bus::kSlots];
        const int n = bus.list(inf, maskcore::bus::kSlots, true);
        for (int k = 0; k < n; ++k) if (inf[k].slot == c.from) suggestion.from = juce::String(inf[k].name);
        if (suggestion.from.isEmpty()) suggestion.from = "an Analyzer";
    }
    lastReceived = suggestionText();
}

int RevealProcessor::suggestionState() const {
    if (!suggestion.active) return 0;
    for (int i = 0; i < 6; ++i) {
        const float now = apvts.getRawParameterValue(suggestionParam(i))->load(), set = suggestion.applied[size_t(i)];
        if (std::abs(now - set) > 0.001f * std::max(1.0f, std::abs(set))) return 2;
    }
    return 1;
}

void RevealProcessor::undoSuggestion() {
    if (!suggestion.active) return;
    undo.beginNewTransaction("Undo Reveal suggestion");
    for (int i = 0; i < 6; ++i)
        if (auto* p = apvts.getParameter(suggestionParam(i))) {
            p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(suggestion.before[size_t(i)])); p->endChangeGesture();
        }
    suggestion.active = false;
    lastReceived = "LOWER undone: Reveal is back to the settings it had before.";
}

juce::String RevealProcessor::suggestionText() const {
    if (!suggestion.active) return {};
    const auto& a = suggestion.applied;
    return "Set by LOWER (conflict list of " + suggestion.from + "): " + juce::String(int(a[0]) == 1 ? "Lift Target " : "Cut Masker ")
         + juce::String(reveal::fmt::hz(a[1])) + " - " + juce::String(reveal::fmt::hz(a[2])) + ", Max Cut " + juce::String(reveal::fmt::db(a[3], 0))
         + ", Amount " + juce::String(reveal::fmt::percent(a[4])) + ", Sensitivity " + juce::String(reveal::fmt::percent(a[5]))
         + (suggestionState() == 2 ? ". Changed by hand since." : ".");
}

maskcore::bus::Priority RevealProcessor::priority() const {
    switch (int(uiState.getProperty("priority", 0))) {
        case 1: return maskcore::bus::Priority::Lead;
        case 2: return maskcore::bus::Priority::Normal;
        case 3: return maskcore::bus::Priority::Background;
        default: break;
    }
    return maskcore::bus::autoPriority(displayName().toStdString());
}

juce::String RevealProcessor::whatHappens(const juce::String& scName, int& state) const {
    namespace rp = reveal::params;
    auto raw = [this](const juce::String& id) { return apvts.getRawParameterValue(id)->load(); };
    const bool lift = int(raw(rp::kMode)) == 1;
    const auto me = displayName();
    const juce::String other = scName.isNotEmpty() ? scName : juce::String(lift ? "the masking track" : "the track you want to hear (e.g. the vocal)");
    if (raw(rp::kBypass) > 0.5f) { state = 2; return "Bypassed: " + me + " passes unchanged."; }
    if (calNoise.load()) { state = 1; return "Calibration noise is playing instead of " + me + "."; }
    if (!analysis.sidechainConnected.load()) {
        state = 1;
        return "No side chain: nothing is changed. Route " + other + " into this Reveal's side-chain input.";
    }
    if (scLevelDbfs.load() < -70.0f) {
        state = 1;
        return "Side chain is silent: nothing is changed until " + (scName.isNotEmpty() ? scName : juce::String("the side-chain track")) + " plays.";
    }
    if (raw(rp::kAmount) < 0.5f) { state = 2; return "Amount 0 %: analysis only, " + me + " is not changed."; }
    state = 0;
    const auto range = juce::String(reveal::fmt::hz(raw(rp::kFreqLo))) + " - " + juce::String(reveal::fmt::hz(raw(rp::kFreqHi)));
    const auto who = scName.isNotEmpty() ? scName : juce::String("the side-chain track");
    if (lift) return "Lifts " + me + " where " + who + " masks it (" + range + ", at most +" + juce::String(reveal::fmt::db(raw(rp::kMaxLift), 0)) + ").";
    return "Lowers " + me + " only where and while it masks " + who + " (" + range + ", at most -" + juce::String(reveal::fmt::db(raw(rp::kMaxCut), 0)) + ").";
}

bool RevealProcessor::sendSuggestion(int slot, uint64_t owner, const maskcore::bus::SharedBus::Command& c) {
    if (slot == bus.slotIndex()) { applyCommand(c); return true; }
    return bus.sendCommand(slot, owner, c);
}

void RevealProcessor::syncGroupSettings() {
    namespace rp = reveal::params;
    maskcore::bus::SharedBus::Settings local;
    local.model = refs.model->load(); local.levelMode = refs.levelMode->load(); local.listening = refs.listening->load();
    local.calMonitors = refs.calSpl->load(); local.calHeadphones = refs.calSplHp->load();
    auto same = [](const maskcore::bus::SharedBus::Settings& a, const maskcore::bus::SharedBus::Settings& b) {
        return std::abs(a.model - b.model) < 0.01f && std::abs(a.levelMode - b.levelMode) < 0.01f && std::abs(a.listening - b.listening) < 0.01f
            && std::abs(a.calMonitors - b.calMonitors) < 0.01f && std::abs(a.calHeadphones - b.calHeadphones) < 0.01f;
    };
    maskcore::bus::SharedBus::Settings grp; uint32_t seq = 0;
    // the region outlives the instances: when no other instance of the group is alive, its settings are stale and
    // this instance's own (e.g. just loaded with the project) settings win
    const bool have = bus.settings(grp, seq) && otherInstances() > 0;
    bool published = false;
    if (publishLocalSettings || (haveLocal && !same(local, lastLocal))) {      // changed or loaded here: tell the group
        bus.setSettings(local); publishLocalSettings = false; published = true;
        maskcore::bus::SharedBus::Settings tmp; uint32_t s2 = 0; if (bus.settings(tmp, s2)) setSeq = s2;
    }
    else if (have && seq != setSeq && !same(grp, local)) {                     // changed elsewhere: follow
        auto set = [this](const juce::String& id, float v) { if (auto* p = apvts.getParameter(id)) p->setValueNotifyingHost(p->convertTo0to1(v)); };
        set(rp::kModel, grp.model); set(rp::kLevelMode, grp.levelMode); set(rp::kListening, grp.listening);
        set(rp::kCalSpl, grp.calMonitors); set(rp::kCalSplHp, grp.calHeadphones);
    } else if (!have) bus.setSettings(local);
    if (have && !published) setSeq = seq;
    lastLocal.model = refs.model->load(); lastLocal.levelMode = refs.levelMode->load(); lastLocal.listening = refs.listening->load();
    lastLocal.calMonitors = refs.calSpl->load(); lastLocal.calHeadphones = refs.calSplHp->load(); haveLocal = true;

    // effective calibration
    const int lm = juce::jlimit(0, 3, int(refs.levelMode->load()));
    const bool hp = headphones();
    const juce::Identifier autoKey(hp ? "autoCalHp" : "autoCalMon");
    if (int(hp) != lastListening) {   // each profile remembers its own automatic level
        analysis.autoCal = float(double(uiState.getProperty(autoKey, 90.0)));
        lastListening = int(hp);
    }
    float eff;
    if (lm == 3) { analysis.autoTargetPhon = 0.0f; eff = hp ? refs.calSplHp->load() : refs.calSpl->load(); }
    else {
        analysis.autoTargetPhon = rp::kAutoPhon[lm];
        float grpEff = 0;
        if (role() == maskcore::bus::Role::Analyzer || !bus.effectiveCalibration(grpEff)) {
            eff = analysis.autoCal.load();
            if (role() == maskcore::bus::Role::Analyzer) bus.setEffectiveCalibration(eff);
        } else eff = grpEff;   // Track role: the Analyzer of the group decides
        uiState.setProperty(autoKey, double(eff), nullptr);
    }
    effectiveCal = eff;
}

void RevealProcessor::timerCallback() {
    // ---- multi-instance bus: heartbeat, name / role / colour, group-wide calibration, suggestions ----
    bus.heartbeat();
    {
        maskcore::bus::SharedBus::Command c;
        if (bus.pollCommand(c, cmdSeq)) applyCommand(c);
    }
    {   // publish what the Unmask processor does, for the Analyzers' conflict lists
        namespace rp = reveal::params;
        auto raw = [this](const juce::String& id) { return apvts.getRawParameterValue(id)->load(); };
        maskcore::bus::UnmaskState u;
        u.mode = raw(rp::kMode); u.freqLo = raw(rp::kFreqLo); u.freqHi = raw(rp::kFreqHi); u.maxCut = raw(rp::kMaxCut); u.amount = raw(rp::kAmount);
        float lo = 0, hi = 0;
        for (auto& g : unmask.gainDb) { const float v = g.load(std::memory_order_relaxed); lo = std::min(lo, v); hi = std::max(hi, v); }
        u.nowDb = -lo >= hi ? lo : hi;
        int st = 0; whatHappens({}, st);
        using F = maskcore::bus::UnmaskState;
        if (st == 0) u.flags |= F::kActive;
        if (raw(rp::kBypass) > 0.5f) u.flags |= F::kBypassed;
        if (!analysis.sidechainConnected.load()) u.flags |= F::kNoSideChain;
        const int ss = suggestionState();
        if (ss >= 1) { u.flags |= F::kBySuggestion; u.from = suggestion.fromSlot; }
        if (ss == 2) u.flags |= F::kChangedByHand;
        bus.publishUnmask(u);
    }
    const auto nm = displayName(); const int rl = int(role()); const auto col = uint32_t(int(uiState.getProperty("hostTrackColour", 0)));
    const int pr = int(priority());
    if (nm != lastName || rl != lastRole || col != lastColour || pr != lastPriority) {
        bus.setInfo(nm.toStdString(), role(), col, pr); lastName = nm; lastRole = rl; lastColour = col; lastPriority = pr;
    }
    analysis.role = rl;
    analysis.hostOffset = int64_t(std::llround(double(uiState.getProperty("offsetMs", 0.0)) * 0.001 * (getSampleRate() > 0 ? getSampleRate() : 48000.0)));
    syncGroupSettings();
    // settings reach the analysis thread through atomics
    analysis.fullScaleDbSpl = effectiveCal.load();
    analysis.headphones = headphones(); analysis.levelModel = levelModel();
    {   // stereo analysis: Auto = Mono on monitors (both ears hear both speakers), Left / Right on headphones
        const int a = juce::jlimit(0, 3, int(refs.analysis->load()));
        analysis.stereo = a == 0 ? (headphones() ? int(maskcore::StereoAnalysis::LeftRight) : int(maskcore::StereoAnalysis::Mono)) : a - 1;
    }
    analysis.targetIsMain = int(refs.mode->load()) == 1;
    const int l = wantedLatency.load();
    if (l != getLatencySamples()) setLatencySamples(l);
}

void RevealProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    juce::ScopedNoDenormals noDenormals;
    auto main = getBusBuffer(buffer, true, 0);
    const int n = main.getNumSamples();
    const float* const* sc = nullptr; int scCh = 0;
    // side-chain channel pointers straight from the host buffer (alive for the whole block). Not via a getBusBuffer()
    // view in an inner scope: such a view keeps its pointer array inside itself and left `sc` dangling (auval crash).
    if (getBusCount(true) > 1 && getBus(true, 1)->isEnabled()) {
        const int first = getChannelIndexInProcessBlockBuffer(true, 1, 0);
        const int chans = getBus(true, 1)->getNumberOfChannels();
        scCh = juce::jlimit(0, 2, juce::jmin(chans, buffer.getNumChannels() - first));
        if (scCh > 0) sc = buffer.getArrayOfReadPointers() + first;
    }
    analysis.sidechainConnected.store(scCh > 0, std::memory_order_relaxed);
    {   // side-chain level: shows whether something plays into the side chain (status line)
        double ms = 0;
        for (int c = 0; c < scCh; ++c) for (int i = 0; i < n; ++i) ms += double(sc[c][i]) * sc[c][i];
        const double db = scCh > 0 && n > 0 ? 10.0 * std::log10(ms / (scCh * n) / 0.5 + 1e-12) : -100.0;
        const double cur = scLevelDbfs.load(std::memory_order_relaxed);
        const double fall = 1.0 - std::exp(-double(n) / (3.0 * currentRate.load()));
        scLevelDbfs.store(float(std::max(-100.0, db > cur ? db : cur + fall * (db - cur))), std::memory_order_relaxed);
    }
    int64_t pos = fallbackPos; bool playing = false;
    if (auto* ph = getPlayHead())
        if (auto p = ph->getPosition()) {
            if (auto t = p->getTimeInSamples()) pos = *t;
            playing = p->getIsPlaying();
        }
    fallbackPos = pos + n;
    analysis.pushAudio(main.getArrayOfReadPointers(), juce::jmin(2, main.getNumChannels()), sc, scCh, n, pos, playing);
    {
        auto up = refs.read(); up.fullScaleDbSpl = effectiveCal.load(std::memory_order_relaxed);
        unmask.setParams(up);
    }
    wantedLatency.store(unmask.latencySamples(), std::memory_order_relaxed);
    unmask.process(main.getArrayOfWritePointers(), juce::jmin(2, main.getNumChannels()), n, sc, scCh);
    if (calNoise.load(std::memory_order_relaxed)) {   // reference noise replaces the output (no input: no feedback)
        const double fa = 1.0 - std::exp(-1.0 / (0.3 * currentRate.load()));
        for (int i = 0; i < n; ++i) {
            noiseFade += fa * (1.0 - noiseFade);
            const float v = float(noiseGain * noiseFade * nextNoise());
            for (int c = 0; c < main.getNumChannels(); ++c) main.setSample(c, i, v);
        }
    } else noiseFade = 0;
}

void RevealProcessor::updateTrackProperties(const TrackProperties& p) {
    const auto name = p.name.value_or(juce::String());
    const auto col = p.colour ? int(p.colour->getARGB()) : 0;
    juce::MessageManager::callAsync([safe = juce::WeakReference<RevealProcessor>(this), name, col] {
        if (auto* s = safe.get()) { s->uiState.setProperty("hostTrackName", name, nullptr); s->uiState.setProperty("hostTrackColour", col, nullptr); }
    });
}

juce::String RevealProcessor::displayName() const {
    const auto user = uiState.getProperty("trackName").toString();
    if (user.isNotEmpty()) return user;
    const auto host = uiState.getProperty("hostTrackName").toString();
    return host.isNotEmpty() ? host : juce::String("Track");
}

void RevealProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("RevealState"); root.setProperty("version", 1, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr); root.addChild(uiState.createCopy(), -1, nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}
void RevealProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size); if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml); if (!root.hasType("RevealState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
    publishLocalSettings = true;   // a loaded state is authoritative: it is sent to the group, not overwritten by it
    timerCallback();
}

juce::AudioProcessorEditor* RevealProcessor::createEditor() { return new RevealEditor(*this); }

#ifndef REVEAL_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RevealProcessor(); }
#endif
