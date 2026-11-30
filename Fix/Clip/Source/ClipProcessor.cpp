#include "ClipProcessor.h"
#include "ClipEditor.h"

ClipProcessor::ClipProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undo, "PARAMS", fixclip::params::createLayout()) {
    refs.bind(apvts);
    uiState.setProperty("width", 940, nullptr);
    uiState.setProperty("height", 560, nullptr);
}

bool ClipProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void ClipProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentRate = sampleRate;
    engine.setParams(refs.read());
    engine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    setLatencySamples(engine.latencySamples());   // fixed lookahead (one frame of context + one frame for the output gain): constant latency
}

template <typename T>
void ClipProcessor::processT(juce::AudioBuffer<T>& buffer) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), nch = juce::jmin(2, getTotalNumOutputChannels(), buffer.getNumChannels());
    for (int c = nch; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
    if (nch == 0 || n == 0) return;
    engine.setParams(refs.read());
    engine.process(buffer.getArrayOfWritePointers(), nch, n);
}

void ClipProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT(b); }
void ClipProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT(b); }

void ClipProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("FixClipState");
    root.setProperty("version", 1, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr);
    root.addChild(uiState.createCopy(), -1, nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}

void ClipProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size);
    if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml);
    if (!root.hasType("FixClipState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
}

juce::AudioProcessorEditor* ClipProcessor::createEditor() { return new ClipEditor(*this); }

#ifndef FIXCLIP_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ClipProcessor(); }
#endif
