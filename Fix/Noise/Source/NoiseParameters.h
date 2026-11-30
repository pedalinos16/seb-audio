#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/NoiseEngine.h"

namespace fixnoise::params {
inline const juce::String kMode = "mode", kReduction = "reduction", kTonal = "tonal_reduction", kThreshold = "threshold", kArtifact = "artifact_control",
    kDelta = "output_noise_only", kBypass = "bypass";
inline juce::String curveId(int i) { return "curve_" + juce::String(i + 1); }
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
struct Refs {
    std::atomic<float>*mode{}, *reduction{}, *tonal{}, *threshold{}, *artifact{}, *delta{}, *bypass{};
    std::array<std::atomic<float>*, 8> curve{};
    void bind(juce::AudioProcessorValueTreeState&);
    Params read() const noexcept;
};
} // namespace fixnoise::params
