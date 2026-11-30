#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/PlosiveEngine.h"

namespace fixplosive::params {
inline const juce::String kSensitivity = "sensitivity", kStrength = "strength", kLimit = "frequency_limit", kMode = "mode",
    kDelta = "output_removed_only", kBypass = "bypass";
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
struct Refs {
    std::atomic<float>*sens{}, *strength{}, *limit{}, *mode{}, *delta{}, *bypass{};
    void bind(juce::AudioProcessorValueTreeState&);
    Params read() const noexcept;
};
} // namespace fixplosive::params
