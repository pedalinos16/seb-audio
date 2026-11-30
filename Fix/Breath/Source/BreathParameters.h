#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/BreathEngine.h"

namespace fixbreath::params {
inline const juce::String kMode = "mode", kGain = "breath_gain", kTarget = "target_level", kFade = "fade", kSensitivity = "sensitivity",
    kDelta = "output_removed_only", kBypass = "bypass";
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
struct Refs {
    std::atomic<float>*mode{}, *gain{}, *target{}, *fade{}, *sens{}, *delta{}, *bypass{};
    void bind(juce::AudioProcessorValueTreeState&);
    Params read() const noexcept;
};
} // namespace fixbreath::params
