#pragma once
// Press — central tuning file. Every style and character mode is a documented parameter set; calibrate here
// (docs/calibration_guide.md, tools/compare_comp.py).
//
// Detector: level = peakWeight * peak envelope (instant rise, peakDecayMs fall) + (1 - peakWeight) * RMS (rmsMs window);
//           a steady sine reads its peak level with either detector.
// Topology: feed-forward = gain computer on the detector level; feedback = gain computer on (detector level + current gain),
//           with slope (R - 1) so that the equilibrium follows the same static curve.
// Gain computer (dB): threshold, ratio, knee = max(user knee, kneeMinDb), range; Upward: boosts below the threshold.
// Ballistics (dB domain): attack when the gain goes down, release when it goes up (after Hold).
//   attack  = Attack x attackScale / (1 + optoAttack x overshoot/6 dB)
//   release = Release x releaseScale x (1 + optoDepth x |GR|/10 dB), blended towards a slow release (x relSlowMult) by
//             relSlowMax x activity (activity = sustained gain change, time constant activityMs); relLinear = release
//             runs at a constant dB/s (pumping) instead of exponentially.
//   Auto release: Release x f(program crest factor, learned while compressing and held during the release):
//   percussive (high crest) faster, sustained slower.
// Gain path: VCA with optional saturation proportional to the gain reduction (gainSat).
namespace press {

struct StyleTuning {
    const char* name; const char* description;
    double peakWeight, rmsMs, peakDecayMs;
    bool feedback;
    double kneeMinDb;
    double attackScale, releaseScale, relSlowMult, relSlowMax, activityMs;
    double optoDepth, optoAttack;
    bool relLinear, upward, multiband;
    double gainSat;
};

inline constexpr int kNumStyles = 14;
inline constexpr StyleTuning kStyles[kNumStyles] = {
//   name         description                                                                pkW  rms  pkDc  FB    knee atk  rel  slwM slwX act  opD  opA  lin    up     mb     sat
    { "Clean",     "All-round, low distortion, feed-forward, program dependent.",             0.5,  5,  50, false,  0,  1.0, 1.0, 3.0, 0.4, 300, 0.0, 0.0, false, false, false, 0.00 },
    { "Classic",   "Vintage feedback compression, very program dependent.",                   0.3, 10,  50, true,   3,  1.2, 1.0, 5.0, 0.8, 200, 0.3, 0.0, false, false, false, 0.15 },
    { "Opto",      "Relatively slow, very soft knee, more linear opto style.",                0.0, 20,  50, false, 12,  2.0, 1.5, 4.0, 0.7, 500, 0.8, 0.5, false, false, false, 0.05 },
    { "Vocal",     "Brings a lead vocal forward; mostly a matter of the threshold.",          0.4,  8,  50, false,  6,  1.0, 0.8, 3.0, 0.6, 300, 0.2, 0.3, false, false, false, 0.00 },
    { "Mastering", "As transparent as possible while still catching fast transients.",        1.0,  5,  80, false,  0,  1.0, 1.5, 2.0, 0.5, 800, 0.0, 0.0, false, false, false, 0.00 },
    { "Bus",       "Glue for mixes and subgroups; releases more aggressively, breathes.",     0.4, 10,  50, false,  3,  1.3, 0.6, 2.0, 0.3, 200, 0.0, 0.0, false, false, false, 0.03 },
    { "Punch",     "Traditional analog-like feedback compression; good on anything.",         1.0,  5,  40, true,   0,  1.6, 0.9, 3.0, 0.5, 250, 0.0, 0.0, false, false, false, 0.08 },
    { "Pumping",   "Deep, over-the-top pumping for drums and EDM.",                           1.0,  5,  30, false,  0,  0.8, 0.7, 1.0, 0.0, 200, 0.0, 0.0, true,  false, false, 0.00 },
    { "Versatile", "Punchy at longer attack times, tight and smooth at shorter ones.",        0.6,  5,  50, false,  0,  1.0, 1.0, 4.0, 0.6, 300, 0.0, 0.3, false, false, false, 0.00 },
    { "Smooth",    "Smooth at all times; gluing with low ratio and longer times.",            0.0, 25,  50, false,  9,  1.5, 1.3, 4.0, 0.8, 600, 0.2, 0.0, false, false, false, 0.00 },
    { "Op-El",     "Opto-like tube compression, smooth and warm.",                            0.0, 15,  50, true,  10,  1.8, 1.4, 5.0, 0.8, 600, 0.9, 0.5, false, false, false, 0.20 },
    { "Vari-Mu",   "Variable-mu feedback compression: ratio rises with level, colourful.",    0.2, 12,  50, true,  24,  1.5, 1.2, 3.0, 0.6, 500, 0.3, 0.0, false, false, false, 0.25 },
    { "Upward",    "Pumping upward compression: raises the level when it drops below.",       0.5, 10,  50, false,  0,  1.0, 1.0, 1.0, 0.0, 300, 0.0, 0.0, true,  true,  false, 0.00 },
    { "TTM",       "To The Max: three-band downward and upward compression.",                 1.0,  5,  30, false,  6,  0.5, 0.5, 1.0, 0.0, 200, 0.0, 0.0, false, false, true,  0.00 },
};

// auto release: release multiplier from the program crest factor (dB above a sine's): <= crestLo -> autoSlow, >= crestHi -> autoFast
inline constexpr double kAutoCrestLo = 1.0, kAutoCrestHi = 8.0, kAutoSlow = 2.5, kAutoFast = 0.3;
// auto gain: compensate this fraction of the static gain change a 0 dBFS signal would get
inline constexpr double kAutoGainFraction = 0.5;
// TTM: crossovers and the upward part (threshold offset below the user threshold, ratio)
inline constexpr double kTtmLowHz = 120.0, kTtmHighHz = 2500.0, kTtmUpOffsetDb = -20.0, kTtmUpRatio = 3.0;

// character modes (saturation at the oversampled rate; Drive 0..24 dB, small-signal gain stays 1)
// Tube: asymmetric exponential transfer y = (1 - e^{-k u}) / k with k = curvePos for u >= 0 and curveNeg for u < 0
//       (slope 1 at 0; the asymmetry keeps H2 above H3 at every drive). Diode / Bright: biased soft clipper of the given
//       hardness. Bright adds an HF pre-emphasis in front of the saturation and a partial de-emphasis after it.
struct CharacterTuning { const char* name; double bias, hardness, curvePos, curveNeg, preEmphDb, preEmphHz, deEmphDb; double driftDb, driftHz; };
inline constexpr CharacterTuning kCharacters[4] = {
    { "Off",    0.0,  0.0, 0.0, 0.0, 0.0,    0.0,  0.0, 0.0,  0.0 },
    { "Tube",   0.0,  0.0, 0.8, 0.2, 0.0,    0.0,  0.0, 0.12, 0.17 },   // asymmetric: even harmonics, warm
    { "Diode",  0.05, 2.5, 0.0, 0.0, 0.0,    0.0,  0.0, 0.08, 0.23 },   // harder, mostly odd harmonics
    { "Bright", 0.08, 1.4, 0.0, 0.0, 6.0, 3000.0, -3.0, 0.10, 0.19 },   // saturation behind an HF pre-emphasis: added air
};
inline constexpr double kParamSmoothMs = 20.0;
} // namespace press
