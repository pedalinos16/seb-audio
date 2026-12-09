#pragma once
#include "CalmPresets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "CalmParameters.h"
#include "dsp/CalmEngine.h"
#include "AnalyzerFifo.h"
#include "assist/DynAssistTap.h"

class CalmProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    CalmProcessor();
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Calm"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }
    SA_PRESET_PROGRAMS
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(calm::params::kBypass); }

    juce::UndoManager undo;
    sa::PresetBank presetBank { calm::factoryPresets() };
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    calm::CalmEngine engine;
    std::atomic<double> currentRate { 48000.0 };
    // Mixing Assist "learn" pass: while set, the input (before Calm, interleaved L / R) is also pushed to assistFifo
    peq::AnalyzerFifo assistFifo;
    std::atomic<bool> assistActive { false };
private:
    juce::AudioBuffer<float> assistScratch { 1, 8192 };
    template <typename T> void processT(juce::AudioBuffer<T>&);
    void timerCallback() override;
    calm::params::Refs refs;
    std::atomic<int> wantedLatency { 0 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CalmProcessor)
};
