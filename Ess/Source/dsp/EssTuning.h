#pragma once
// Ess — central tuning (calibrated against reference bounces, tools/calibration).
// Gain law: the reduction is a fraction of Range that grows with the detection level over the threshold:
//   reduction = min(Range, Range x rangeScale x (1 - exp(-over_k / satDb))),  over_k = soft-knee (kneeDb) amount over the threshold
//   (satDb <= 0: legacy limiter-like law, reduction = min(over, Range)).
// Detector: band-limited signal, peak envelope (instant rise, peakDecayMs fall).
// Ballistics: attack time = lookahead / attackDiv (>= attackMinMs); release program dependent:
//   relMinMs + relPerActive x (duration of the reduction), at most relMaxMs; Single Vocal: fastRelMs once the voice is voiced.
// Single Vocal: reduction weighted by smoothstep((likelihood - sibLo) / sibSpan).
namespace ess {
struct EssTuning {
    double peakDecayMs, attackDiv, attackMinMs, relMinMs, relPerActive, relMaxMs, fastRelMs;
    double rangeScale, satDb, kneeDb, sibLo, sibSpan;
};
// calibration tools may compile the engine with a writable tuning (ESS_TUNING_DECL defined as `inline`)
#ifndef ESS_TUNING_DECL
#define ESS_TUNING_DECL inline constexpr
#endif
ESS_TUNING_DECL EssTuning kTune = {
    /* peakDecayMs */ 7.464, /* attackDiv */ 1.738, /* attackMinMs */ 5.246, /* relMinMs */ 2.905, /* relPerActive */ 0.0001148, /* relMaxMs */ 1594,
    /* fastRelMs */ 0.6938, /* rangeScale */ 2.015, /* satDb */ 49.71, /* kneeDb */ 1.515, /* sibLo */ 0.3, /* sibSpan */ 0.3,
};
// Threshold law: the detector works with a piecewise-linear map of the user threshold. Measured on the reference:
// -40 / -30 / -20 dB act like -36 / -30 / -24 dB (~0.6 dB per dB around -30); the ends stay at -80 and 0 dB so that the
// full range keeps its meaning (0 dB: never triggers).
ESS_TUNING_DECL double kThrIn[5] = { -80.0, -40.0, -30.0, -20.0, 0.0 }, kThrOut[5] = { -80.0, -36.15, -30.0, -23.33, 0.0 };
inline double effectiveThresholdDb(double t) {
    if (t <= kThrIn[0]) return t;
    for (int i = 1; i < 5; ++i)
        if (t <= kThrIn[i]) return kThrOut[i - 1] + (t - kThrIn[i - 1]) * (kThrOut[i] - kThrOut[i - 1]) / (kThrIn[i] - kThrIn[i - 1]);
    return t;
}
} // namespace ess
