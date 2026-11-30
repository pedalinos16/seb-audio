#include "BreathProcessor.h"
#include "BreathEditor.h"

BreathProcessor::BreathProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undo, "PARAMS", fixbreath::params::createLayout()) {
    refs.bind(apvts);
    uiState.setProperty("width", 940, nullptr);
    uiState.setProperty("height", 560, nullptr);
}

bool BreathProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void BreathProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentRate = sampleRate;
    engine.setParams(refs.read());
    engine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    setLatencySamples(engine.latencySamples());   // fixed lookahead (200 ms): constant latency
}

template <typename T>
void BreathProcessor::processT(juce::AudioBuffer<T>& buffer) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), nch = juce::jmin(2, getTotalNumOutputChannels(), buffer.getNumChannels());
    for (int c = nch; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
    if (nch == 0 || n == 0) return;
    engine.setParams(refs.read());
    engine.process(buffer.getArrayOfWritePointers(), nch, n);
}

void BreathProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT(b); }
void BreathProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT(b); }

void BreathProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("FixBreathState");
    root.setProperty("version", 1, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr);
    root.addChild(uiState.createCopy(), -1, nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}

void BreathProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size);
    if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml);
    if (!root.hasType("FixBreathState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
}

juce::AudioProcessorEditor* BreathProcessor::createEditor() { return new BreathEditor(*this); }

#ifndef FIXBREATH_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BreathProcessor(); }
#endif
