#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "presets/FactoryPresets.h"
#include <array>

// Fix: the seven repair modules as stations of one chain. Each station is the module's own processor (same DSP, same
// page as the single plug-in); stations can be switched on / off and reordered. Only active stations process and only
// their latency is reported.
namespace fixsuite {
inline constexpr int kStations = 7;
inline const std::array<const char*, kStations> kIds { "hum", "plosive", "breath", "click", "crackle", "clip", "noise" };
inline const std::array<const char*, kStations> kNames { "Hum", "Plosive", "Breath", "Click", "Crackle", "Clip", "Noise" };
inline const std::array<int, kStations> kDefaultOrder { 5, 3, 4, 0, 1, 6, 2 };   // clip, click, crackle, hum, plosive, noise, breath
inline juce::String onId(int station) { return juce::String(kIds[size_t(station)]) + "_on"; }
inline const juce::String kBypass = "bypass";
std::vector<sa::Preset> factoryPresets();
}

class SuiteProcessor : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::AudioProcessorValueTreeState::Listener,
                       private juce::AudioProcessorListener {
public:
    SuiteProcessor();
    ~SuiteProcessor() override;
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Fix"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    void setNonRealtime(bool offline) noexcept override;
    SA_PRESET_PROGRAMS
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(fixsuite::kBypass); }

    juce::AudioProcessor& station(int i) noexcept { return *mods[size_t(i)]; }
    bool isOn(int i) const noexcept { return on[size_t(i)]->load() > 0.5f; }
    std::array<int, fixsuite::kStations> order() const noexcept;      // processing order (station indices)
    void setOrder(const std::array<int, fixsuite::kStations>&);       // message thread
    void move(int station, int delta);                                // up (-1) / down (+1) in the chain
    int activeLatency() const noexcept;                               // sum over the active stations

    juce::UndoManager undo;
    sa::PresetBank presetBank { fixsuite::factoryPresets() };
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    std::atomic<double> currentRate { 48000.0 };
    std::function<void()> onChainChanged;   // editor: order / latency changed (message thread)
private:
    template <typename T> void processT(juce::AudioBuffer<T>&);
    void parameterChanged(const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override;
    // a station that changes its own latency (e.g. Hum: zero latency <-> linear phase) -> report the new sum
    void audioProcessorChanged(juce::AudioProcessor*, const juce::AudioProcessorListener::ChangeDetails& d) override { if (d.latencyChanged) triggerAsyncUpdate(); }
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    std::array<std::unique_ptr<juce::AudioProcessor>, fixsuite::kStations> mods;
    std::array<std::atomic<float>*, fixsuite::kStations> on {};
    std::atomic<float>* bypass = nullptr;
    std::atomic<juce::uint32> packedOrder { 0 };
    std::array<bool, fixsuite::kStations> wasOn {};   // audio thread
    juce::AudioBuffer<double> dry;                     // bypass: input delayed by the reported latency
    int dryPos = 0, dryLen = 1;
    juce::MidiBuffer noMidi;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SuiteProcessor)
};
