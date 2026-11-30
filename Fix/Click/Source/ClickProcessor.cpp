#include "ClickProcessor.h"
#include "ClickEditor.h"

ClickProcessor::ClickProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undo, "PARAMS", fixclick::params::createLayout()) {
    refs.bind(apvts);
    uiState.setProperty("width", 940, nullptr);
    uiState.setProperty("height", 560, nullptr);
}

bool ClickProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void ClickProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentRate = sampleRate;
    engine.setParams(refs.read());
    engine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    setLatencySamples(engine.latencySamples());   // fixed lookahead (right context for the interpolation): constant latency
}

template <typename T>
void ClickProcessor::processT(juce::AudioBuffer<T>& buffer) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), nch = juce::jmin(2, getTotalNumOutputChannels(), buffer.getNumChannels());
    for (int c = nch; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
    if (nch == 0 || n == 0) return;
    engine.setParams(refs.read());
    engine.process(buffer.getArrayOfWritePointers(), nch, n);
}

void ClickProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT(b); }
void ClickProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT(b); }

void ClickProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("FixClickState");
    root.setProperty("version", 1, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr);
    root.addChild(uiState.createCopy(), -1, nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}

void ClickProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size);
    if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml);
    if (!root.hasType("FixClickState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
}

juce::AudioProcessorEditor* ClickProcessor::createEditor() { return new ClickEditor(*this); }

#ifndef FIXCLICK_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ClickProcessor(); }
#endif
