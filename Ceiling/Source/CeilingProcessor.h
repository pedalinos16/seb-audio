#pragma once
#include "CeilingPresets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "CeilingParameters.h"
#include "dsp/CeilingEngine.h"
#include "AnalyzerFifo.h"
#include "assist/DynAssistTap.h"

class CeilingProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    CeilingProcessor();
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Ceiling"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }
    SA_PRESET_PROGRAMS
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(ceiling::params::kBypass); }

    juce::UndoManager undo;
    sa::PresetBank presetBank { ceiling::factoryPresets() };
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    ceiling::CeilingEngine engine;
    std::atomic<double> currentRate { 48000.0 };
    // Mixing Assist "learn" pass: while set, the input (before the limiter, interleaved L / R) is also pushed to assistFifo
    peq::AnalyzerFifo assistFifo;
    std::atomic<bool> assistActive { false };
private:
    juce::AudioBuffer<float> assistScratch { 1, 8192 };
    template <typename T> void processT(juce::AudioBuffer<T>&);
    void timerCallback() override;
    ceiling::params::Refs refs;
    std::atomic<int> wantedLatency { 0 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CeilingProcessor)
};
