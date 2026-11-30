#pragma once
#include "NoisePresets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "NoiseParameters.h"
#include "dsp/NoiseEngine.h"

class NoiseProcessor : public juce::AudioProcessor {
public:
    NoiseProcessor();
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }   // clears the history (host reset; Fix suite: station switched on)
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Fix Noise"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    SA_PRESET_PROGRAMS
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(fixnoise::params::kBypass); }

    // LEARN is not a host parameter (a recalled session must not start learning again): the editor switches it; when it
    // ends, the profile is committed and the mode switches to Learned
    void setLearning(bool on);
    bool isLearning() const noexcept { return learning.load(); }
    bool hasProfile() const noexcept { return engine.hasProfile() || !storedProfile.empty(); }

    juce::UndoManager undo;
    sa::PresetBank presetBank { fixnoise::factoryPresets() };
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    fixnoise::NoiseEngine engine;
    std::atomic<double> currentRate { 48000.0 };
private:
    template <typename T> void processT(juce::AudioBuffer<T>&);
    std::vector<float> currentProfile() const;
    fixnoise::params::Refs refs;
    std::atomic<bool> learning { false };
    std::vector<float> storedProfile;   // recalled from the state / kept over a re-prepare (message thread)
    bool prepared = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NoiseProcessor)
};
