#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace align::params {
inline constexpr const char* kFlex = "flex";              // Flexibility 0..100 %
inline constexpr const char* kMaxShift = "maxshift";      // Max shift 10..1000 ms
inline constexpr const char* kTransient = "transient";    // Transient protection 0..100 %
inline constexpr const char* kMonitor = "monitor";        // playback: Guide / Dub / Aligned / Guide + Aligned
inline constexpr const char* kBypass = "bypass";          // hear / show the unaligned dub instead of the aligned one
inline constexpr const char* kVolume = "volume";          // playback volume
inline constexpr const char* kPitchMode = "pitchmode";    // Off / Contour / Notes (keep vibrato): one selector
inline constexpr const char* kPitchAmount = "pitchamount";// 0..100 %
inline constexpr const char* kLevel = "level";            // level match 0..100 %
inline const juce::StringArray kPitchModeNames { "Off", "Contour", "Notes (keep vibrato)" };
inline const juce::StringArray kMonitorNames { "Guide", "Dub", "Aligned", "Guide + Aligned" };
enum Monitor { Guide = 0, Dub = 1, Aligned = 2, GuideAligned = 3 };
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
}
