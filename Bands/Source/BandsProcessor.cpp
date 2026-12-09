#include "BandsProcessor.h"
#include "BandsEditor.h"

BandsProcessor::BandsProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undo, "PARAMS", bands::params::createLayout()) {
    refs.bind(apvts);
    uiState.setProperty("width", 1040, nullptr); uiState.setProperty("height", 640, nullptr);
    startTimerHz(10);
}

bool BandsProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (!(in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()))) return false;
    if (l.inputBuses.size() > 1) {
        const auto sc = l.getChannelSet(true, 1);
        if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

void BandsProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentRate = sampleRate;
    engine.setParams(refs.read());
    engine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    wantedLatency = engine.latencySamples();
    setLatencySamples(wantedLatency);
}

template <typename T>
void BandsProcessor::processT(juce::AudioBuffer<T>& buffer) {
    juce::ScopedNoDenormals noDenormals;
    auto main = getBusBuffer(buffer, true, 0);
    const int n = main.getNumSamples(), nch = juce::jmin(2, main.getNumChannels());
    engine.setParams(refs.read());
    wantedLatency.store(engine.latencySamples(), std::memory_order_relaxed);
    const T* const* sc = nullptr; int scCh = 0;
    juce::AudioBuffer<T> scBuf;
    if (getBusCount(true) > 1 && getBus(true, 1)->isEnabled()) {
        scBuf = getBusBuffer(buffer, true, 1);
        scCh = juce::jmin(2, scBuf.getNumChannels());
        if (scCh > 0) sc = scBuf.getArrayOfReadPointers();
    }
    if constexpr (std::is_same_v<T, float>) {
        pushAnalyzer(preFifo, main.getArrayOfReadPointers(), nch, n);
        if (assistActive.load(std::memory_order_relaxed))
            peq::assist::pushInterleaved(assistFifo, main.getArrayOfReadPointers(), nch, n, assistScratch.getWritePointer(0), assistScratch.getNumSamples());
    }
    engine.process(main.getArrayOfWritePointers(), nch, n, sc, scCh);
    if constexpr (std::is_same_v<T, float>) pushAnalyzer(postFifo, main.getArrayOfReadPointers(), nch, n);
}

void BandsProcessor::pushAnalyzer(peq::AnalyzerFifo& f, const float* const* ch, int nch, int n) noexcept {
    if (!analyzerActive.load(std::memory_order_relaxed) || nch <= 0) return;
    for (int o = 0; o < n; o += monoScratch.getNumSamples()) {
        const int m = juce::jmin(monoScratch.getNumSamples(), n - o);
        auto* d = monoScratch.getWritePointer(0);
        for (int i = 0; i < m; ++i) { float s = 0; for (int c = 0; c < nch; ++c) s += ch[c][o + i]; d[i] = s / float(nch); }
        f.push(d, m);
    }
}

void BandsProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT(b); }
void BandsProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT(b); }

void BandsProcessor::timerCallback() {
    const int l = wantedLatency.load();
    if (l != getLatencySamples()) setLatencySamples(l);
}

void BandsProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("BandsState"); root.setProperty("version", 1, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr); root.addChild(uiState.createCopy(), -1, nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}
void BandsProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size); if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml); if (!root.hasType("BandsState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
}

juce::AudioProcessorEditor* BandsProcessor::createEditor() { return new BandsEditor(*this); }

#ifndef BANDS_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BandsProcessor(); }
#endif
