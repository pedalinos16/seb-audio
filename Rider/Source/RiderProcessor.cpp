#include "RiderProcessor.h"
#include "RiderEditor.h"

namespace rp = rider::params;

RiderProcessor::RiderProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Music", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, &undo, "PARAMS", rp::createLayout()) {
    presetBank.keep.addArray({ rider::params::kFader, rider::params::kMode });
    refs.bind(apvts);
    uiState.setProperty("width", 860, nullptr); uiState.setProperty("height", 540, nullptr);
    startTimerHz(30);
}

bool RiderProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (!(in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()))) return false;
    if (l.inputBuses.size() > 1) { const auto sc = l.getChannelSet(true, 1); if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false; }
    return true;
}

void RiderProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentRate = sampleRate;
    engine.setParams(refs.read()); engine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    wantedLatency = engine.latencySamples(); setLatencySamples(wantedLatency);
}

template <typename T>
void RiderProcessor::processT(juce::AudioBuffer<T>& buffer) {
    juce::ScopedNoDenormals noDenormals;
    auto main = getBusBuffer(buffer, true, 0);
    const int n = main.getNumSamples(), nch = juce::jmin(2, main.getNumChannels());
    auto p = refs.read(); p.touch = touching.load();
    engine.setParams(p);
    wantedLatency.store(engine.latencySamples(), std::memory_order_relaxed);
    const T* const* sc = nullptr; int scCh = 0; juce::AudioBuffer<T> scBuf;
    if (getBusCount(true) > 1 && getBus(true, 1)->isEnabled()) { scBuf = getBusBuffer(buffer, true, 1); scCh = juce::jmin(2, scBuf.getNumChannels()); if (scCh > 0) sc = scBuf.getArrayOfReadPointers(); }
    engine.process(main.getArrayOfWritePointers(), nch, n, sc, scCh);
}
void RiderProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT(b); }
void RiderProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT(b); }

void RiderProcessor::timerCallback() {
    if (const int l = wantedLatency.load(); l != getLatencySamples()) setLatencySamples(l);
    // Write mode: send the ride to the host as rider-fader automation (one open gesture while writing). In Off mode the
    // fader parameter follows the ride too (display / handover to Read) but without a gesture, so nothing is recorded.
    auto* fader = apvts.getParameter(rp::kFader);
    const int mode = int(apvts.getRawParameterValue(rp::kMode)->load());
    const bool wantWrite = mode == int(rider::AutoMode::Write) && !touching.load();
    if (wantWrite && !writing) { fader->beginChangeGesture(); writing = true; }
    if (!wantWrite && writing) { fader->endChangeGesture(); writing = false; }
    if (mode != int(rider::AutoMode::Read) && !touching.load()) {
        const float v = fader->convertTo0to1(engine.rideDb.load());
        if (std::abs(v - fader->getValue()) > 1e-5f) { if (writing) fader->setValueNotifyingHost(v); else fader->setValue(v); }
    }
}

void RiderProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("RiderState"); root.setProperty("version", 1, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr); root.addChild(uiState.createCopy(), -1, nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}
void RiderProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size); if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml); if (!root.hasType("RiderState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
}
juce::AudioProcessorEditor* RiderProcessor::createEditor() { return new RiderEditor(*this); }
#ifndef RIDER_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RiderProcessor(); }
#endif
