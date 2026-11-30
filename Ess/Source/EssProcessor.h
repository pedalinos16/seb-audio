#pragma once
#include "EssPresets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "EssParameters.h"
#include "AnalyzerFifo.h"
#include "dsp/EssEngine.h"

class EssProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    EssProcessor();
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Ess"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    SA_PRESET_PROGRAMS
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(ess::params::kBypass); }

    juce::UndoManager undo;
    sa::PresetBank presetBank { ess::factoryPresets() };
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    ess::EssEngine engine;
    peq::AnalyzerFifo inputFifo;            // mono input for the band-controller spectrum
    std::atomic<double> currentRate { 48000.0 };

private:
    template <typename T> void processT(juce::AudioBuffer<T>&);
    void timerCallback() override;
    ess::params::Refs refs;
    std::atomic<int> wantedLatency { 0 };
    juce::AudioBuffer<float> monoScratch;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EssProcessor)
};
