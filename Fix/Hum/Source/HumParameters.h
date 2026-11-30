#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/HumEngine.h"

namespace fixhum::params {
inline const juce::String kBase = "base", kManualHz = "manual_hz", kHarmonics = "harmonics", kFundamental = "fundamental_reduction",
    kHarmonicsDb = "harmonics_reduction", kSlope = "slope", kQ = "q", kProtect = "protect_music", kLinear = "linear_phase",
    kDelta = "output_removed_only", kBypass = "bypass";
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
struct Refs {
    std::atomic<float>*base{}, *manual{}, *harm{}, *fund{}, *harmDb{}, *slope{}, *q{}, *protect{}, *linear{}, *delta{}, *bypass{};
    void bind(juce::AudioProcessorValueTreeState&);
    Params read() const noexcept;
};
} // namespace fixhum::params
