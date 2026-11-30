#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/CalmParams.h"

namespace calm::params {
inline const juce::String kMode = "mode", kDepth = "depth", kDetail = "detail", kAttack = "attack", kRelease = "release",
    kMaxCut = "maxcut", kResolution = "resolution", kStereoMode = "stereo_mode", kLink = "link", kMix = "mix",
    kTrim = "wet_trim", kOut = "out_gain", kDelta = "delta", kBypass = "bypass", kSidechain = "sidechain", kLowLatency = "low_latency",
    kQuality = "quality", kPhase = "phase", kFocus = "focus",
    kDetailTiltLo = "detail_tilt_lo", kDetailTiltHi = "detail_tilt_hi", kAttackTiltLo = "attack_tilt_lo", kAttackTiltHi = "attack_tilt_hi",
    kReleaseTiltLo = "release_tilt_lo", kReleaseTiltHi = "release_tilt_hi", kHarmonic = "harmonic_protect", kAutoGain = "auto_gain", kListenBand = "listen_band";
juce::String bandId(int b, const char* what); // "w3_freq"
juce::String freezeId(int b, const char* what); // "fz2_gain"
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
struct Refs {
    std::atomic<float>*mode{}, *depth{}, *detail{}, *attack{}, *release{}, *maxcut{}, *res{}, *sm{}, *link{}, *mix{}, *trim{}, *out{},
        *delta{}, *bypass{}, *sc{}, *lowLat{}, *quality{}, *phase{}, *focus{}, *dtl{}, *dth{}, *atl{}, *ath{}, *rtl{}, *rth{}, *harm{}, *autoGain{}, *listenBand{};
    struct Band { std::atomic<float>*on{}, *type{}, *freq{}, *sens{}, *q{}, *slope{}; } bands[kNumWeightBands];
    struct Frz { std::atomic<float>*on{}, *freq{}, *gain{}, *q{}; } frz[kNumFreeze];
    void bind(juce::AudioProcessorValueTreeState&);
    CalmParams read() const noexcept;
};
inline const juce::StringArray kBandTypes { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Band Reject", "Band Pass", "Tilt" };
inline constexpr int kSlopes[] = { 6, 12, 18, 24, 36, 48 };
} // namespace calm::params
