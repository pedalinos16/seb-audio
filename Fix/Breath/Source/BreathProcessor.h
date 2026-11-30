#pragma once
#include "BreathPresets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "BreathParameters.h"
#include "dsp/BreathEngine.h"

class BreathProcessor : public juce::AudioProcessor {
public:
    BreathProcessor();
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }   // clears the history (host reset; Fix suite: station switched on)
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Fix Breath"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    SA_PRESET_PROGRAMS
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(fixbreath::params::kBypass); }

    juce::UndoManager undo;
    sa::PresetBank presetBank { fixbreath::factoryPresets() };
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    fixbreath::BreathEngine engine;
    std::atomic<double> currentRate { 48000.0 };
private:
    template <typename T> void processT(juce::AudioBuffer<T>&);
    fixbreath::params::Refs refs;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BreathProcessor)
};
