#pragma once
// Fix Plosive — every tuning constant in one place (see Fix/docs/behavior_targets.md, P1-P3).
namespace fixplosive::tuning {
// ---- detection: plosive "pops" are short bursts of air pressure on the capsule, almost all energy below ~80 Hz
inline constexpr double kDetectHpHz = 20.0;        // detection band ...
inline constexpr double kDetectLpHz = 80.0;        // ... (below the fundamental of most voices)
inline constexpr double kFastAttackMs = 1.0;       // fast LF envelope (burst level)
inline constexpr double kFastReleaseMs = 15.0;
inline constexpr double kBgRiseDbPerSec = 6.0;     // LF background (in dB): rises at most this fast (a burst does not raise it) ...
inline constexpr double kBgFallSec = 0.15;         // ... and falls quickly (time constant in dB)
inline constexpr double kBgFloorDb = -70.0;        // background never assumed below this (dBFS, power)
inline constexpr double kMinBurstDb = -45.0;       // bursts quieter than this are ignored (dBFS)
// sensitivity 0..100 -> the burst must exceed the background by kRiseDbAt0 .. kRiseDbAt100 ...
inline constexpr double kRiseDbAt0 = 12.0, kRiseDbAt100 = 2.0;
// ... and stand out against the voice band (150 Hz-3 kHz): a pop's LF is about as loud as the voice or louder, the LF of a
// syllable onset is ~15-25 dB below it (measured on LibriSpeech)
inline constexpr double kVoiceHpHz = 150.0, kVoiceLpHz = 3000.0;
inline constexpr double kDominanceDbAt0 = 0.0, kDominanceDbAt100 = -16.0;   // LF minus voice band, dB
// ... and exceed the speaker's own typical LF-to-voice ratio (deep voices, proximity effect) by this much
inline constexpr double kAboveTypicalDbAt0 = 16.0, kAboveTypicalDbAt100 = 6.0;
inline constexpr double kTypicalSec = 2.0;         // time constant of the typical ratio (learned while the voice sounds)
inline constexpr double kTypicalStartDb = -25.0;   // initial typical ratio
inline constexpr double kVoiceActiveDb = -50.0;    // voice band louder than this counts as "voice sounds" (dBFS)
// ---- reduction: gain on the band below the frequency limit (complementary split: x = low + (x - low), exact when gain = 1)
inline constexpr double kLookaheadMs = 18.0;       // reported latency; covers the detection filters' delay (~8-10 ms at 20-80 Hz) + attack
inline constexpr double kMaxReductionDb = 30.0;    // at strength 100 %
inline constexpr double kTargetAboveBgDb = 3.0;    // reduce the burst to this far above the LF background
inline constexpr double kReleaseGentleMs = 80.0, kReleaseStrongMs = 40.0;
inline constexpr double kGentleDepth = 0.7;        // gentle mode: share of the computed reduction
inline constexpr double kEventDb = 3.0;            // an "event" (display / count) = reduction beyond this
} // namespace fixplosive::tuning
