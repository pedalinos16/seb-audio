#include "NoiseProcessor.h"
#include "NoiseEditor.h"

NoiseProcessor::NoiseProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undo, "PARAMS", fixnoise::params::createLayout()) {
    refs.bind(apvts);
    uiState.setProperty("width", 980, nullptr);
    uiState.setProperty("height", 600, nullptr);
}

bool NoiseProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

std::vector<float> NoiseProcessor::currentProfile() const {
    auto p = engine.learnedProfile();
    return p.empty() ? storedProfile : p;
}

void NoiseProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    if (prepared) if (auto p = engine.learnedProfile(); !p.empty()) storedProfile = std::move(p);   // keep it over the re-prepare
    currentRate = sampleRate;
    auto prm = refs.read(); prm.learn = learning.load();
    engine.setParams(prm);
    engine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    if (!storedProfile.empty()) engine.setLearnedProfile(storedProfile);   // ignored at another FFT size (sample rate): learn again
    prepared = true;
    setLatencySamples(engine.latencySamples());   // one FFT frame, independent of the settings
}

void NoiseProcessor::setLearning(bool on) {
    learning.store(on);
    if (!on) {   // the next frame commits the profile; use it
        auto* m = apvts.getParameter(fixnoise::params::kMode);
        undo.beginNewTransaction(); m->beginChangeGesture(); m->setValueNotifyingHost(m->convertTo0to1(1.0f)); m->endChangeGesture();
    }
}

template <typename T>
void NoiseProcessor::processT(juce::AudioBuffer<T>& buffer) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), nch = juce::jmin(2, getTotalNumOutputChannels(), buffer.getNumChannels());
    for (int c = nch; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
    if (nch == 0 || n == 0) return;
    auto p = refs.read(); p.learn = learning.load();
    engine.setParams(p);
    engine.process(buffer.getArrayOfWritePointers(), nch, n);
}

void NoiseProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT(b); }
void NoiseProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT(b); }

void NoiseProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("FixNoiseState");
    root.setProperty("version", 1, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr);
    root.addChild(uiState.createCopy(), -1, nullptr);
    if (const auto prof = currentProfile(); !prof.empty()) {
        juce::ValueTree pt("Profile");
        pt.setProperty("bins", int(prof.size()), nullptr);
        pt.setProperty("data", juce::MemoryBlock(prof.data(), prof.size() * sizeof(float)).toBase64Encoding(), nullptr);
        root.addChild(pt, -1, nullptr);
    }
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}

void NoiseProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size);
    if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml);
    if (!root.hasType("FixNoiseState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
    if (auto pt = root.getChildWithName("Profile"); pt.isValid()) {
        juce::MemoryBlock mb; const int bins = pt.getProperty("bins", 0);
        if (bins > 0 && mb.fromBase64Encoding(pt.getProperty("data").toString()) && mb.getSize() == size_t(bins) * sizeof(float)) {
            storedProfile.assign(static_cast<const float*>(mb.getData()), static_cast<const float*>(mb.getData()) + bins);
            if (prepared) engine.setLearnedProfile(storedProfile);
        }
    }
}

juce::AudioProcessorEditor* NoiseProcessor::createEditor() { return new NoiseEditor(*this); }

#ifndef FIXNOISE_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new NoiseProcessor(); }
#endif
