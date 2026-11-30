#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/BandsParams.h"

namespace bands::params {
inline const juce::String kPhase = "phase", kOversampling = "oversampling", kMix = "mix", kOut = "out_gain", kBypass = "bypass";
juce::String bandId(int b, const char* what);   // "b3_thresh"
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
inline const juce::StringArray kModes { "Compress", "Limit", "Expand", "Gate", "Upward" };
inline const juce::StringArray kStereo { "Stereo", "Mid", "Side" };
inline constexpr int kSlopes[] = { 6, 12, 18, 24, 30, 36, 42, 48 };
inline const juce::StringArray kSlopeNames { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "30 dB/oct", "36 dB/oct", "42 dB/oct", "48 dB/oct" };
struct Refs {
    std::atomic<float>*phase{}, *os{}, *mix{}, *out{}, *bypass{};
    struct Band { std::atomic<float>*on{}, *lo{}, *hi{}, *slope{}, *mode{}, *thr{}, *ratio{}, *range{}, *knee{}, *atk{}, *rel{}, *la{}, *gain{},
        *link{}, *stereo{}, *trig{}, *tlo{}, *thi{}, *sc{}, *solo{}, *mute{}, *byp{}; } bands[kMaxBands];
    void bind(juce::AudioProcessorValueTreeState&);
    BandsParams read() const noexcept;
};
} // namespace bands::params
