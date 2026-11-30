#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/CeilingParams.h"
#include "dsp/CeilingTuning.h"

namespace ceiling::params {
inline const juce::String kGain = "gain", kCeiling = "ceiling", kLookahead = "lookahead", kAttack = "attack", kRelease = "release",
    kLinkT = "link_transient", kLinkR = "link_release", kStyle = "style", kTruePeak = "true_peak", kOversampling = "oversampling",
    kDc = "dc_filter", kUnity = "unity_gain", kAudition = "audition", kDither = "dither", kShaping = "noise_shaping", kBypass = "bypass";
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
juce::StringArray styleNames();
struct Refs {
    std::atomic<float>*gain{}, *ceil{}, *la{}, *atk{}, *rel{}, *lt{}, *lr{}, *style{}, *tp{}, *os{}, *dc{}, *unity{}, *aud{}, *dither{}, *shape{}, *bypass{};
    void bind(juce::AudioProcessorValueTreeState&);
    CeilingParams read() const noexcept;
};
} // namespace ceiling::params
