#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/UnmaskEngine.h"

namespace reveal::params {
inline const juce::String kMode = "mode", kCalSpl = "cal_spl", kAnalysis = "analysis", kBypass = "bypass",
    kAmount = "amount", kSensitivity = "sensitivity", kAttack = "attack", kRelease = "release", kMaxCut = "max_cut",
    kMaxLift = "max_lift", kFreqLo = "freq_lo", kFreqHi = "freq_hi", kApply = "apply", kEngine = "engine", kMix = "mix",
    kOutput = "output", kListen = "listen", kModel = "model", kLevelMode = "level_mode", kListening = "listening",
    kCalSplHp = "cal_spl_hp";
// mutually exclusive modes are single selectors (house rule)
inline const juce::StringArray kModes { "Cut Masker", "Lift Target" };
inline const juce::StringArray kAnalysisModes { "Auto", "Mono", "Left / Right", "Mid / Side" };   // Auto: by listening profile
inline const juce::StringArray kModels { "Psychoacoustic", "Level (simple)" };
inline const juce::StringArray kLevelModes { "Auto: Quiet", "Auto: Normal", "Auto: Loud", "Manual" };
inline constexpr float kAutoPhon[3] = { 70.0f, 80.0f, 90.0f };   // loudness level of the mix assumed by the Auto modes
inline const juce::StringArray kListenings { "Monitors", "Headphones" };
inline const juce::StringArray kApplyModes { "Stereo", "Mid", "Side" };
inline const juce::StringArray kEngines { "Low Latency", "Linear Phase" };
inline const juce::StringArray kListenModes { "Off", "Delta", "Target: Masked Parts", "Masker: Masking Parts" };
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
struct Refs {
    std::atomic<float>*mode{}, *calSpl{}, *analysis{}, *bypass{}, *amount{}, *sens{}, *attack{}, *release{}, *maxCut{},
        *maxLift{}, *freqLo{}, *freqHi{}, *apply{}, *engine{}, *mix{}, *output{}, *listen{}, *model{}, *levelMode{},
        *listening{}, *calSplHp{};
    void bind(juce::AudioProcessorValueTreeState&);
    UnmaskParams read() const noexcept;
};
} // namespace reveal::params
