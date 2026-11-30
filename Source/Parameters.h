#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/AnalogPrototype.h"

namespace peq::params {

inline constexpr int kNumBands = 24;
inline const juce::StringArray kTypeNames { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Band Pass", "Tilt Shelf" };
inline const juce::StringArray kPlaceNames { "Stereo", "Left", "Right", "Mid", "Side" };
inline constexpr int kSlopes[] = { 6, 12, 18, 24, 36, 48, 72, 96 };
inline const juce::StringArray kSlopeNames { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct", "72 dB/oct", "96 dB/oct" };

juce::String id(int band, const char* what); // e.g. "b3_freq"
inline const juce::String kOutGain = "out_gain", kBypass = "bypass", kPhaseMode = "phase_mode", kLpRes = "lp_res";
inline const juce::StringArray kPhaseModeNames { "Zero Latency", "Natural Phase", "Linear Phase" };
inline const juce::StringArray kLpResNames { "Low", "Medium", "High", "Very High", "Max" };

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

juce::String freqToText(float hz, int maxLen = 0);
juce::String gainToText(float db, int maxLen = 0);
juce::String qToText(float q, int maxLen = 0);
float textToFreq(const juce::String&);

// Raw atomic pointers for one band (audio thread reads these).
struct BandRefs {
    std::atomic<float>* on {};
    std::atomic<float>* type {};
    std::atomic<float>* freq {};
    std::atomic<float>* gain {};
    std::atomic<float>* q {};
    std::atomic<float>* slope {};
    std::atomic<float>* place {};
    std::atomic<float>* dyn {};
    std::atomic<float>* range {};
    std::atomic<float>* thr {};
    std::atomic<float>* autoThr {};
    std::atomic<float>* atk {};
    std::atomic<float>* rel {};
    std::atomic<float>* knee {};
    std::atomic<float>* sc {};
    void bind(juce::AudioProcessorValueTreeState&, int band);
    BandParams read() const noexcept;
};

} // namespace peq::params
