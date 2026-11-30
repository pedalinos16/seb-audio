#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/CrackleEngine.h"

namespace fixcrackle::params {
inline const juce::String kAmount = "amount", kQuality = "quality", kLink = "stereo_link", kDelta = "output_crackle_only", kBypass = "bypass";
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
struct Refs {
    std::atomic<float>*amount{}, *quality{}, *link{}, *delta{}, *bypass{};
    void bind(juce::AudioProcessorValueTreeState&);
    Params read() const noexcept;
};
} // namespace fixcrackle::params
