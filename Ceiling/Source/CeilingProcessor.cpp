#include "CeilingProcessor.h"
#include "CeilingEditor.h"

CeilingProcessor::CeilingProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undo, "PARAMS", ceiling::params::createLayout()) {
    refs.bind(apvts);
    uiState.setProperty("width", 980, nullptr); uiState.setProperty("height", 600, nullptr);
    startTimerHz(10);
}

bool CeilingProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void CeilingProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentRate = sampleRate;
    engine.setParams(refs.read());
    engine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    wantedLatency = engine.latencySamples();
    setLatencySamples(wantedLatency);
}

template <typename T>
void CeilingProcessor::processT(juce::AudioBuffer<T>& buffer) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), nch = juce::jmin(2, buffer.getNumChannels());
    engine.setParams(refs.read());
    wantedLatency.store(engine.latencySamples(), std::memory_order_relaxed);
    if constexpr (std::is_same_v<T, float>)
        if (assistActive.load(std::memory_order_relaxed))
            peq::assist::pushInterleaved(assistFifo, buffer.getArrayOfReadPointers(), nch, n, assistScratch.getWritePointer(0), assistScratch.getNumSamples());
    engine.process(buffer.getArrayOfWritePointers(), nch, n);
}
void CeilingProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT(b); }
void CeilingProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT(b); }

void CeilingProcessor::timerCallback() { const int l = wantedLatency.load(); if (l != getLatencySamples()) setLatencySamples(l); }

void CeilingProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("CeilingState"); root.setProperty("version", 1, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr); root.addChild(uiState.createCopy(), -1, nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}
void CeilingProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size); if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml); if (!root.hasType("CeilingState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
}

juce::AudioProcessorEditor* CeilingProcessor::createEditor() { return new CeilingEditor(*this); }

#ifndef CEILING_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CeilingProcessor(); }
#endif
