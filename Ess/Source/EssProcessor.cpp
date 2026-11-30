#include "EssProcessor.h"
#include "EssEditor.h"

EssProcessor::EssProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undo, "PARAMS", ess::params::createLayout()) {
    refs.bind(apvts);
    uiState.setProperty("width", 960, nullptr);
    uiState.setProperty("height", 520, nullptr);
    startTimerHz(10);
}

bool EssProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (!(in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()))) return false;
    if (l.inputBuses.size() > 1) {
        const auto sc = l.getChannelSet(true, 1);
        if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

void EssProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentRate = sampleRate;
    engine.setParams(refs.read());
    engine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    monoScratch.setSize(1, juce::jmax(1, samplesPerBlock));
    wantedLatency = engine.latencySamples();
    setLatencySamples(wantedLatency);
}

template <typename T>
void EssProcessor::processT(juce::AudioBuffer<T>& buffer) {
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
        const int m = juce::jmin(n, monoScratch.getNumSamples());
        auto* d = monoScratch.getWritePointer(0);
        for (int i = 0; i < m; ++i) { float s = 0; for (int c = 0; c < nch; ++c) s += main.getReadPointer(c)[i]; d[i] = s / float(juce::jmax(1, nch)); }
        inputFifo.push(d, m);
    }
    engine.process(main.getArrayOfWritePointers(), nch, n, sc, scCh);
}

void EssProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT(b); }
void EssProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT(b); }

void EssProcessor::timerCallback() {
    const int l = wantedLatency.load();
    if (l != getLatencySamples()) setLatencySamples(l);
}

void EssProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("EssState");
    root.setProperty("version", 1, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr);
    root.addChild(uiState.createCopy(), -1, nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}

void EssProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size);
    if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml);
    if (!root.hasType("EssState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
}

juce::AudioProcessorEditor* EssProcessor::createEditor() { return new EssEditor(*this); }

#ifndef ESS_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EssProcessor(); }
#endif
