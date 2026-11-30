#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/ClipEngine.h"

namespace fixclip::params {
inline const juce::String kAuto = "auto_threshold", kThreshold = "threshold", kQuality = "quality", kGain = "output_gain", kAutoGain = "auto_gain",
    kDelta = "output_restored_only", kBypass = "bypass";
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
struct Refs {
    std::atomic<float>*autoT{}, *threshold{}, *quality{}, *gain{}, *autoGain{}, *delta{}, *bypass{};
    void bind(juce::AudioProcessorValueTreeState&);
    Params read() const noexcept;
};
} // namespace fixclip::params
