#include "PluginProcessor.h"
#include "PluginEditor.h"

PeqProcessor::PeqProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undo, "PARAMS", peq::params::createLayout()) {
    for (int b = 0; b < peq::params::kNumBands; ++b) refs[size_t(b)].bind(apvts, b);
    outGain = apvts.getRawParameterValue(peq::params::kOutGain);
    bypass = apvts.getRawParameterValue(peq::params::kBypass);
    bypassParam = apvts.getParameter(peq::params::kBypass);
    phaseMode = apvts.getRawParameterValue(peq::params::kPhaseMode);
    lpRes = apvts.getRawParameterValue(peq::params::kLpRes);
    startTimerHz(10);
    presetBank.onApplied = [this] { for (int b = 0; b < peq::params::kNumBands; ++b) uiState.removeProperty("used" + juce::String(b), nullptr); };
    uiState.setProperty("width", 900, nullptr);
    uiState.setProperty("height", 500, nullptr);
    uiState.setProperty("dbRange", 12, nullptr);
    uiState.setProperty("analyzer", true, nullptr);
    uiState.setProperty("analyzerPost", true, nullptr);
    uiState.setProperty("analyzerSc", false, nullptr);
}

bool PeqProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (!(in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()))) return false;
    if (l.inputBuses.size() > 1) {
        const auto sc = l.getChannelSet(true, 1);
        if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

void PeqProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentRate = sampleRate;
    engine.setPhaseMode(peq::PhaseMode(juce::jlimit(0, 2, int(phaseMode->load()))), int(lpRes->load()));
    engine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    monoScratch.setSize(1, juce::jmax(1, samplesPerBlock));
    solo.prepare(sampleRate);
    wantedLatency = engine.latencySamples();
    setLatencySamples(wantedLatency);
}

void PeqProcessor::pushAnalyzer(peq::AnalyzerFifo& f, const float* const* ch, int nch, int n) noexcept {
    if (!analyzerActive.load(std::memory_order_relaxed)) return;
    if (n > monoScratch.getNumSamples()) n = monoScratch.getNumSamples();
    auto* m = monoScratch.getWritePointer(0);
    for (int i = 0; i < n; ++i) { float s = 0; for (int c = 0; c < nch; ++c) s += ch[c][i]; m[i] = s / float(nch); }
    f.push(m, n);
}

template <typename T>
void PeqProcessor::accumulatePeak(std::atomic<float>& dst, const T* const* ch, int nch, int n) noexcept {
    T m = 0;
    for (int c = 0; c < nch; ++c) for (int i = 0; i < n; ++i) m = std::max(m, std::abs(ch[c][i]));
    if (float(m) > dst.load(std::memory_order_relaxed)) dst.store(float(m), std::memory_order_relaxed);
}

template <typename T>
void PeqProcessor::processT(juce::AudioBuffer<T>& buffer) {
    juce::ScopedNoDenormals noDenormals;
    auto main = getBusBuffer(buffer, true, 0);
    const int n = main.getNumSamples(), nch = juce::jmin(2, main.getNumChannels());
    for (int b = 0; b < peq::params::kNumBands; ++b) engine.setBand(b, refs[size_t(b)].read());
    engine.setOutputGainDb(outGain->load());
    engine.setBypass(bypass->load() > 0.5f);
    engine.setPhaseMode(peq::PhaseMode(juce::jlimit(0, 2, int(phaseMode->load()))), int(lpRes->load()));
    wantedLatency.store(engine.latencySamples(), std::memory_order_relaxed);

    const T* const* sc = nullptr; int scCh = 0;
    juce::AudioBuffer<T> scBuf; // non-owning view (no allocation)
    if (getBusCount(true) > 1 && getBus(true, 1)->isEnabled()) {
        scBuf = getBusBuffer(buffer, true, 1);
        scCh = juce::jmin(2, scBuf.getNumChannels());
        if (scCh > 0) sc = scBuf.getArrayOfReadPointers();
        if constexpr (std::is_same_v<T, float>) if (scCh > 0) pushAnalyzer(scFifo, sc, scCh, n);
    }
    if constexpr (std::is_same_v<T, float>) {
        pushAnalyzer(preFifo, main.getArrayOfReadPointers(), nch, n);
        if (assistActive.load(std::memory_order_relaxed) && nch > 0) {   // Mixing Assist learn pass (mono, pre EQ)
            const int m = juce::jmin(n, monoScratch.getNumSamples());
            auto* d = monoScratch.getWritePointer(0); auto* const* ch = main.getArrayOfReadPointers();
            for (int i = 0; i < m; ++i) { float v = 0; for (int c = 0; c < nch; ++c) v += ch[c][i]; d[i] = v / float(nch); }
            assistFifo.push(d, m);
        }
    }
    accumulatePeak(inPeak, main.getArrayOfReadPointers(), nch, n);
    engine.setOffline(isNonRealtime());
    engine.process(main.getArrayOfWritePointers(), nch, n, sc, scCh);
    {   // band solo: hear only the region the soloed band acts on
        const int sb = soloBand.load(std::memory_order_relaxed);
        const bool valid = sb >= 0 && sb < peq::params::kNumBands;
        if (valid || solo.isActive()) {
            const auto bp = valid ? refs[size_t(sb)].read() : peq::BandParams::off();
            auto* const* ch = main.getArrayOfWritePointers();
            solo.process(ch[0], nch > 1 ? ch[1] : nullptr, n, valid ? sb : -1, bp);
        }
    }
    if constexpr (std::is_same_v<T, float>) pushAnalyzer(postFifo, main.getArrayOfReadPointers(), nch, n);
    accumulatePeak(outPeak, main.getArrayOfReadPointers(), nch, n);
}

void PeqProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT(b); }
void PeqProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT(b); }

void PeqProcessor::getStateInformation(juce::MemoryBlock& dest) {
    auto state = apvts.copyState();
    juce::ValueTree root("PEQState");
    root.setProperty("version", 1, nullptr);
    root.addChild(state, -1, nullptr);
    root.addChild(uiState.createCopy(), -1, nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}

void PeqProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size);
    if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml);
    if (!root.hasType("PEQState")) return;
    auto params = root.getChildWithName(apvts.state.getType());
    if (params.isValid()) apvts.replaceState(params);
    auto ui = root.getChildWithName("UI");
    if (ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
}

void PeqProcessor::timerCallback() {
    // latency changes (phase mode / resolution) are reported from the message thread
    const int l = wantedLatency.load();
    if (l != getLatencySamples()) setLatencySamples(l);
}

juce::AudioProcessorEditor* PeqProcessor::createEditor() { return new PeqEditor(*this); }

#ifndef PEQ_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PeqProcessor(); }
#endif
