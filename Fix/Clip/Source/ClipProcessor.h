#pragma once
#include "ClipPresets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "ClipParameters.h"
#include "dsp/ClipEngine.h"

class ClipProcessor : public juce::AudioProcessor {
public:
    ClipProcessor();
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }   // clears the history (host reset; Fix suite: station switched on)
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Fix Clip"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    SA_PRESET_PROGRAMS
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(fixclip::params::kBypass); }

    juce::UndoManager undo;
    sa::PresetBank presetBank { fixclip::factoryPresets() };
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    fixclip::ClipEngine engine;
    std::atomic<double> currentRate { 48000.0 };
private:
    template <typename T> void processT(juce::AudioBuffer<T>&);
    fixclip::params::Refs refs;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ClipProcessor)
};
