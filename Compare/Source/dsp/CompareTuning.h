#pragma once
namespace compare {
inline constexpr int kMaxTracks = 12;
inline constexpr int kSendSlot = kMaxTracks;          // extra slot for the send companion (phase D)
inline constexpr int kSlots = kMaxTracks + 1;
inline constexpr double kSwitchFadeMs = 20.0;         // original / reference crossfade
inline constexpr double kMinusFourteen = -14.0;       // "all to -14 LUFS" target
inline constexpr int kResampleHalfTaps = 48;          // windowed-sinc half length (taps per side) for loading
inline constexpr double kResampleBeta = 9.0;
inline constexpr int kOverviewBuckets = 4096;         // waveform overview resolution
inline constexpr double kAlignSeconds = 8.0;          // original capture used for track align
inline constexpr double kAlignMinScore = 0.5;         // normalised correlation needed to call it "a version of the same song"
}
