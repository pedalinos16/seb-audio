#pragma once
// Ceiling — central tuning file. Every style is a documented parameter set; calibrate here (see docs/calibration_guide.md).
//
// Signal path per style (oversampled rate):
//   [transient shaper] -> [soft clipper] -> two-stage gain computer (dB) -> sliding minimum + 2 box smoothers (lookahead)
//   slow stage s: attack = Attack x attackScale, release = Release x releaseScale x (1 + releaseAdapt x activity)
//   fast stage f: what s does not cover; instant down, holds holdMs, recovers with transientMs x (1 + transientAdapt x activity)
//   gain = min(required, s + f); the lookahead smoothing never lets a sample exceed the ceiling.
namespace ceiling {

struct StyleTuning {
    const char* name;
    const char* description;
    double attackScale;      // x user Attack (slow stage attack); 0 = slow stage reacts instantly
    double releaseScale;     // x user Release (slow stage)
    double releaseAdapt;     // program dependence: release slows by (1 + adapt * activity), activity = sustained GR (0..1)
    double slowShare;        // 0..1: how much of the required reduction the slow stage tries to take (rest = fast stage)
    double transientMs;      // fast-stage recovery
    double transientAdapt;   // fast stage recovers slower when transients are dense
    double clipDb;           // soft clipper before the limiter: reduces peaks by up to this many dB (0 = off)
    double clipKneeDb;       // the clipper acts on what rises more than this above the sustained (slow) level
    double shaperDb;         // transient emphasis before limiting (max dB boost of the attack portion), 0 = off
    double minLookaheadMs;   // the style uses at least this lookahead (Safe: long, smooth gain ramps)
    double activityMs;       // time constant of the activity (sustained-GR) detector
    double holdMs = 0;       // fast stage holds its reduction this long before recovering (calibrated: no LF waveform following)
};

inline constexpr int kNumStyles = 8;
// calibration tools may compile the engine with a writable table (CEILING_TUNING_TABLE defined as `inline`)
#ifndef CEILING_TUNING_TABLE
#define CEILING_TUNING_TABLE inline constexpr
#endif
CEILING_TUNING_TABLE StyleTuning kStyles[kNumStyles] = {
    // name          description                                                        atk  rel  adapt slow  trMs trAd clip knee shp  minLA actMs
    { "Transparent", "Clean, avoids pumping and colouration; pop and rock.", 0.1174, 0.3137, 2.868, 0.7357, 0.003619, 2.431, 0.0, 0.0, 0.0, 0.9372, 800, 0 },
    { "Punchy",      "Most audible; pushed hard it gets punchy with some pumping.", 0.3886, 0.6314, 0.4167, 0.9968, 3.251, 0.5008, 0.0, 0.0, 0.0, 0.131, 400, 0 },
    { "Dynamic",     "Transient shaping before limiting; for very dynamic material.", 31.4, 0.1055, 2.659, 0.4241, 0.6224, 0, 0.9637, 0.4091, 0.09406, 0.09307, 600, 0.2399 },
    { "Allround",    "Balance between loudness and transparency.", 1.478, 1.365, 1.05, 0.6442, 6.617, 0.6924, 0.5, 1.0, 0.0, 0.695, 600, 12.04 },
    { "Aggressive",  "Near-clipping, loud; metal and EDM.", 0.9406, 0.9202, 0.2788, 0.3037, 1.245, 0.8895, 3.0, 1.5, 0.0, 5, 300, 6.343 },
    { "Modern",      "Default, all-purpose transparent limiting, adaptive release.", 0.2185, 1.348, 2.145, 0.6149, 0.4285, 3.185, 0.0, 0.0, 0.0, 0.3506, 473, 12.13 },
    { "Bus",         "Not transparent: glue, pump, squash; drum buses and tracks.", 0.8737, 0.7671, 0.6136, 0.3, 2.054, 0.5094, 1.0, 2.0, 0.0, 5, 300, 6.111 },
    { "Safe",        "Avoids distortion at all times rather than maximum loudness.", 0.02377, 4.715, 1.984, 0.6759, 0.1742, 1.302, 0.0, 0.0, 0.0, 4.451, 900, 12.58 },
};

// final brickwall stage at the host rate (catches resampler overshoot and inter-sample peaks)
inline constexpr double kSafetyLookaheadMs = 0.5;
inline constexpr double kTruePeakMarginDb = 0.02;   // true-peak target sits this far under the ceiling
inline constexpr double kDcCutHz = 5.0;
// true-peak mode: linear-phase low-pass before the true-peak stage (inaudible band above ~20 kHz, where no finite
// interpolator - nor a DAC's reconstruction - can be trusted); passband edge min(20 kHz, 0.43 fs), stop 0.49 fs
inline constexpr double kTpLowpassPassHz = 20000.0, kTpLowpassPassRel = 0.43, kTpLowpassStopRel = 0.49, kTpLowpassAttenDb = 90.0;
inline constexpr double kParamSmoothMs = 20.0;
} // namespace ceiling
