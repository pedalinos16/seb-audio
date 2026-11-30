#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/PressParams.h"
#include "dsp/PressTuning.h"

namespace press::params {
inline const juce::String kThreshold = "threshold", kRatio = "ratio", kKnee = "knee", kRange = "range", kAttack = "attack", kRelease = "release",
    kAutoRelease = "auto_release", kHold = "hold", kLookahead = "lookahead", kLookaheadMax = "lookahead_max", kMakeup = "makeup", kAutoGain = "auto_gain",
    kMix = "mix", kOut = "out_gain", kStyle = "style", kCharacter = "character", kDrive = "drive", kCharPost = "char_post", kLink = "link",
    kStereo = "stereo_mode", kSidechain = "sidechain", kScListen = "sc_listen", kOversampling = "oversampling", kBypass = "bypass";
juce::String scId(int b, const char* what);   // "sc3_freq"
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
juce::StringArray styleNames();
inline const juce::StringArray kStereoNames { "Stereo", "Mid/Side", "Mid only", "Side only", "Mid > Side", "Side > Mid" };
inline const juce::StringArray kCharNames { "Off", "Tube", "Diode", "Bright" };
inline const juce::StringArray kScTypeNames { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Band Pass", "Tilt Shelf", "Brickwall Low", "Brickwall High", "All Pass" };
inline const juce::StringArray kScPlaceNames { "Stereo", "Mid", "Side" };
inline constexpr int kScSlopes[] = { 6, 12, 18, 24, 36, 48, 72, 96 };
struct Refs {
    std::atomic<float>*thr{}, *ratio{}, *knee{}, *range{}, *atk{}, *rel{}, *autoRel{}, *hold{}, *la{}, *laMax{}, *makeup{}, *autoGain{}, *mix{}, *out{},
        *style{}, *chr{}, *drive{}, *post{}, *link{}, *stereo{}, *sc{}, *scListen{}, *os{}, *bypass{};
    struct Sc { std::atomic<float>*on{}, *type{}, *freq{}, *gain{}, *q{}, *slope{}, *place{}; } bands[kScBands];
    void bind(juce::AudioProcessorValueTreeState&);
    PressParams read() const noexcept;
};
} // namespace press::params
