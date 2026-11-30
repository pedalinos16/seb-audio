#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/EssParams.h"

namespace ess::params {
inline const juce::String kMode = "mode", kThreshold = "threshold", kRange = "range", kHp = "hp", kLp = "lp",
    kLookahead = "lookahead", kLink = "link", kStereoMode = "stereo_mode", kProcessing = "processing",
    kOversampling = "oversampling", kSidechain = "sidechain", kListen = "listen", kOutput = "output", kBypass = "bypass", kLookaheadOn = "lookahead_on", kInput = "input", kAutoThreshold = "auto_threshold", kSAmount = "s_amount", kShAmount = "sh_amount";
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
struct Refs {
    std::atomic<float>*mode{}, *thr{}, *range{}, *hp{}, *lp{}, *la{}, *link{}, *sm{}, *proc{}, *os{}, *sc{}, *listen{}, *out{}, *bypass{}, *laOn{}, *in{}, *autoThr{}, *sAmt{}, *shAmt{};
    void bind(juce::AudioProcessorValueTreeState&);
    EssParams read() const noexcept;
};
juce::String hzText(float hz);
} // namespace ess::params
