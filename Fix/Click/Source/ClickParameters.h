#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/ClickEngine.h"

namespace fixclick::params {
inline const juce::String kMode = "mode", kSensitivity = "sensitivity", kWiden = "click_widening", kSkew = "frequency_skew", kLink = "stereo_link",
    kDelta = "output_clicks_only", kBypass = "bypass";
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
struct Refs {
    std::atomic<float>*mode{}, *sens{}, *widen{}, *skew{}, *link{}, *delta{}, *bypass{};
    void bind(juce::AudioProcessorValueTreeState&);
    Params read() const noexcept;
};
} // namespace fixclick::params
