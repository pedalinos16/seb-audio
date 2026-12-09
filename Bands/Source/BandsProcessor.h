#pragma once
#include "BandsPresets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "BandsParameters.h"
#include "dsp/BandsEngine.h"
#include "AnalyzerFifo.h"
#include "assist/DynAssistTap.h"

class BandsProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    BandsProcessor();
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Bands"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }
    SA_PRESET_PROGRAMS
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(bands::params::kBypass); }

    juce::UndoManager undo;
    sa::PresetBank presetBank { bands::factoryPresets() };
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    bands::BandsEngine engine;
    std::atomic<double> currentRate { 48000.0 };
    peq::AnalyzerFifo preFifo, postFifo;
    std::atomic<bool> analyzerActive { true };
    // Mixing Assist "learn" pass: while set, the input (before the bands, interleaved L / R) is also pushed to assistFifo
    peq::AnalyzerFifo assistFifo;
    std::atomic<bool> assistActive { false };
private:
    template <typename T> void processT(juce::AudioBuffer<T>&);
    void timerCallback() override;
    void pushAnalyzer(peq::AnalyzerFifo&, const float* const* ch, int nch, int n) noexcept;
    juce::AudioBuffer<float> monoScratch { 1, 8192 }, assistScratch { 1, 8192 };
    bands::params::Refs refs;
    std::atomic<int> wantedLatency { 0 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BandsProcessor)
};
