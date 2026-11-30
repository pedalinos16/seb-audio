#pragma once
#include "RiderPresets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "RiderParameters.h"
#include "dsp/RiderEngine.h"

class RiderProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    RiderProcessor();
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Rider"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    SA_PRESET_PROGRAMS
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(rider::params::kBypass); }

    juce::UndoManager undo;
    sa::PresetBank presetBank { rider::factoryPresets() };
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    rider::RiderEngine engine;
    std::atomic<bool> touching { false };   // GUI rider fader held
    std::atomic<double> currentRate { 48000.0 };
    void timerTick() { timerCallback(); }   // tests
private:
    template <typename T> void processT(juce::AudioBuffer<T>&);
    void timerCallback() override;
    rider::params::Refs refs;
    std::atomic<int> wantedLatency { 0 };
    bool writing = false;   // a host gesture is open on the rider fader (Write mode)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RiderProcessor)
};
