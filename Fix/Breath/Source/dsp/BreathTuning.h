#pragma once
// Fix Breath — every tuning constant in one place (see Fix/docs/behavior_targets.md, B1-B3).
namespace fixbreath::tuning {
// ---- frame features (ess::SibilanceDetector, reused: periodicity = voicing, ratio = HF vs. < 3 kHz)
inline constexpr double kHfBandLo = 4000.0, kHfBandHi = 16000.0;   // "ratio" band: high for sibilants, low for breaths
inline constexpr double kLevelMs = 20.0;           // short-term level (RMS) window
// sensitivity 0..100 maps linearly between these (50 = default)
inline constexpr double kPeriodicityAt0 = 0.25, kPeriodicityAt100 = 0.5;   // below: unvoiced
inline constexpr double kRatioDbAt0 = -6.0, kRatioDbAt100 = 2.0;           // below: not a sibilant
inline constexpr double kBelowVoiceDbAt0 = 9.0, kBelowVoiceDbAt100 = 1.0; // at least this far below the voice level
inline constexpr double kAboveFloorDb = 8.0;       // and this far above the noise floor (else it is silence)
inline constexpr double kMinBreathMs = 90.0;       // unvoiced noise must last this long to count as a breath ...
inline constexpr double kMinCandShare = 0.6;       // ... with at least this share of its frames breath-like (consonant clusters are patchy)
inline constexpr double kHangMs = 25.0;            // ... and its end is extended by this much
inline constexpr double kMergeMs = 60.0;           // breaths closer than this are joined
// ---- level references
inline constexpr double kVoiceTauSec = 2.0;        // voice level: average of clearly voiced frames
inline constexpr double kVoiceStartDb = -20.0;
inline constexpr double kFloorRiseDbPerSec = 3.0;  // noise floor: minimum tracking (falls at once, rises slowly)
// ---- processing
inline constexpr double kLookaheadMs = 200.0;      // detection (frame + minimum length) + longest fade-in
inline constexpr double kMaxFadeMs = 100.0;
inline constexpr double kMaxReductionDb = 40.0;
} // namespace fixbreath::tuning
