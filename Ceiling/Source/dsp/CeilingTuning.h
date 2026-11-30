#pragma once
// Ceiling — central tuning file. Every style is a documented parameter set; calibrate here (see docs/calibration_guide.md).
//
// Signal path per style (oversampled rate):
//   [transient shaper] -> [soft clipper] -> two-stage gain computer (dB) -> sliding minimum + 2 box smoothers (lookahead)
//   slow stage s: attack = Attack x attackScale, release = Release x releaseScale x (1 + releaseAdapt x activity)
//   fast stage f: what s does not cover; instant down, recovers with transientMs x (1 + transientAdapt x activity)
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
};

inline constexpr int kNumStyles = 8;
inline constexpr StyleTuning kStyles[kNumStyles] = {
    // name          description                                                        atk  rel  adapt slow  trMs trAd clip knee shp  minLA actMs
    { "Transparent", "Clean, avoids pumping and colouration; pop and rock.",             1.0, 1.0, 1.5, 0.90,  8.0, 1.0, 0.0, 0.0, 0.0, 1.0, 800 },
    { "Punchy",      "Most audible; pushed hard it gets punchy with some pumping.",      2.0, 0.5, 0.2, 0.75, 25.0, 0.5, 0.0, 0.0, 0.0, 0.5, 400 },
    { "Dynamic",     "Transient shaping before limiting; for very dynamic material.",    1.0, 1.0, 1.0, 0.75, 10.0, 1.0, 0.0, 0.0, 2.0, 1.0, 600 },
    { "Allround",    "Balance between loudness and transparency.",                       1.0, 1.0, 1.0, 0.70, 12.0, 0.8, 0.5, 1.0, 0.0, 0.5, 600 },
    { "Aggressive",  "Near-clipping, loud; metal and EDM.",                              0.5, 0.6, 0.5, 0.40,  4.0, 0.3, 3.0, 1.5, 0.0, 0.1, 300 },
    { "Modern",      "Default, all-purpose transparent limiting, adaptive release.",    1.0, 1.0, 2.0, 0.85,  6.0, 2.0, 0.0, 0.0, 0.0, 0.5, 700 },
    { "Bus",         "Not transparent: glue, pump, squash; drum buses and tracks.",      2.5, 1.5, 0.5, 0.80, 40.0, 0.3, 1.0, 2.0, 0.0, 0.5, 300 },
    { "Safe",        "Avoids distortion at all times rather than maximum loudness.",     1.5, 1.5, 1.0, 1.00, 30.0, 1.0, 0.0, 0.0, 0.0, 5.0, 900 },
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
