#include "HumProcessor.h"
#include "HumEditor.h"

HumProcessor::HumProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undo, "PARAMS", fixhum::params::createLayout()) {
    refs.bind(apvts);
    uiState.setProperty("width", 980, nullptr);
    uiState.setProperty("height", 600, nullptr);
    startTimerHz(10);
}

bool HumProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void HumProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentRate = sampleRate;
    engine.setParams(refs.read());
    engine.setNonRealtime(isNonRealtime());
    engine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    monoScratch.setSize(2, juce::jmax(1, samplesPerBlock));
    wantedLatency = engine.latencySamples();
    setLatencySamples(wantedLatency);
}

template <typename T>
void HumProcessor::processT(juce::AudioBuffer<T>& buffer) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), nch = juce::jmin(2, getTotalNumOutputChannels(), buffer.getNumChannels());
    for (int c = nch; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
    if (nch == 0 || n == 0) return;
    engine.setParams(refs.read());
    wantedLatency.store(engine.latencySamples(), std::memory_order_relaxed);
    const int m = juce::jmin(n, monoScratch.getNumSamples());
    auto mono = [&](int slot) {
        auto* d = monoScratch.getWritePointer(slot);
        for (int i = 0; i < m; ++i) { double s = 0; for (int c = 0; c < nch; ++c) s += double(buffer.getReadPointer(c)[i]); d[i] = float(s / nch); }
        return d;
    };
    inputFifo.push(mono(0), m);
    engine.process(buffer.getArrayOfWritePointers(), nch, n);
    outputFifo.push(mono(1), m);
}

void HumProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT(b); }
void HumProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT(b); }

void HumProcessor::timerCallback() {
    const int l = wantedLatency.load();
    if (l != getLatencySamples()) setLatencySamples(l);
}

void HumProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("FixHumState");
    root.setProperty("version", 1, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr);
    root.addChild(uiState.createCopy(), -1, nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}

void HumProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size);
    if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml);
    if (!root.hasType("FixHumState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
}

juce::AudioProcessorEditor* HumProcessor::createEditor() { return new HumEditor(*this); }

#ifndef FIXHUM_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new HumProcessor(); }
#endif
