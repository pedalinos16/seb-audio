#pragma once
#include "PeqPresets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "AnalyzerFifo.h"
#include "Parameters.h"
#include "dsp/EqEngine.h"
#include "dsp/SoloFilter.h"

class PeqProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    PeqProcessor();
    ~PeqProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Equal"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }
    SA_PRESET_PROGRAMS

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    juce::UndoManager undo;
    sa::PresetBank presetBank { peq::factoryPresets() };
    juce::AudioProcessorValueTreeState apvts;
    // GUI-only state (size, dB range, analyzer); stored with the plugin state
    juce::ValueTree uiState { "UI" };
    peq::AnalyzerFifo preFifo, postFifo, scFifo;
    float dynamicOffsetDb(int band) const noexcept { return engine.dynamicOffsetDb(band); }
    std::atomic<bool> analyzerActive { true };
    // band solo (GUI only, not saved / automated): index of the soloed band, -1 = off
    std::atomic<int> soloBand { -1 };
    std::atomic<double> currentRate { 48000.0 };
    // in/out peak (linear, max over both channels) since the editor last read it: GUI takes it with exchange(0)
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };
    // Mixing Assist "learn" pass: while set, the input (before the EQ, mono) is also pushed to assistFifo
    peq::AnalyzerFifo assistFifo;
    std::atomic<bool> assistActive { false };

private:
    template <typename T> void processT(juce::AudioBuffer<T>&);
    void pushAnalyzer(peq::AnalyzerFifo&, const float* const* ch, int nch, int n) noexcept;
    template <typename T> static void accumulatePeak(std::atomic<float>&, const T* const* ch, int nch, int n) noexcept;
    peq::EqEngine engine;
    peq::SoloFilter solo;
    std::array<peq::params::BandRefs, peq::params::kNumBands> refs;
    std::atomic<float>* outGain {};
    std::atomic<float>* bypass {};
    std::atomic<float>* phaseMode {};
    std::atomic<float>* lpRes {};
    std::atomic<int> wantedLatency { 0 };
    void timerCallback() override;
    juce::AudioProcessorParameter* bypassParam {};
    juce::AudioBuffer<float> monoScratch;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PeqProcessor)
};
