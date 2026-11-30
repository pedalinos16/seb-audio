#pragma once
#include "HumPresets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "HumParameters.h"
#include "AnalyzerFifo.h"
#include "dsp/HumEngine.h"

class HumProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    HumProcessor();
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }   // clears the history (host reset; Fix suite: station switched on)
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Fix Hum"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    // bounce: design the linear-phase kernel inline so it follows the audio at any render speed (host thread, not audio thread)
    void setNonRealtime(bool offline) noexcept override { AudioProcessor::setNonRealtime(offline); engine.setNonRealtime(offline); }
    SA_PRESET_PROGRAMS
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(fixhum::params::kBypass); }

    juce::UndoManager undo;
    sa::PresetBank presetBank { fixhum::factoryPresets() };
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    fixhum::HumEngine engine;
    peq::AnalyzerFifo inputFifo, outputFifo;   // mono, for the spectrum display
    std::atomic<double> currentRate { 48000.0 };

private:
    template <typename T> void processT(juce::AudioBuffer<T>&);
    void timerCallback() override;
    fixhum::params::Refs refs;
    std::atomic<int> wantedLatency { 0 };
    juce::AudioBuffer<float> monoScratch;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(HumProcessor)
};
