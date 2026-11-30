#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/RiderParams.h"
#include "dsp/RiderTuning.h"

namespace rider::params {
inline const juce::String kTarget = "target", kVocalSens = "vocal_sens", kMusicSens = "music_sens", kRangeMin = "range_min", kRangeMax = "range_max",
    kAttack = "attack", kMode = "automation", kFader = "rider_fader", kLookahead = "lookahead", kOut = "out_gain", kUseMusic = "use_music", kBypass = "bypass";
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
struct Refs {
    std::atomic<float>*target{}, *vs{}, *ms{}, *rmin{}, *rmax{}, *atk{}, *mode{}, *fader{}, *la{}, *out{}, *music{}, *bypass{};
    void bind(juce::AudioProcessorValueTreeState&);
    RiderParams read() const noexcept;
};
}
