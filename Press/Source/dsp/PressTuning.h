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
// Dual release (optional per style): gain = min(fast branch, dualWeight x slow branch).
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
    // static curve (calibrated against reference bounces, tools/calibration): the detector reads a steady sine
    // detOffsetDb below its peak, the ratio acts as 1 + (R - 1) x ratioMul, and the slope grows by variMu per 10 dB over
    double detOffsetDb, ratioMul, variMu;
    // dual release: a parallel slow branch (attack dualAtkMs, release dualRelMs x Release / 150 ms) on the same target;
    // the gain is the deeper of the fast branch and dualWeight x the slow branch (0 = off)
    double dualWeight = 0, dualAtkMs = 50, dualRelMs = 1000;
    // > 0: the style locks the Ratio and Knee controls (as in the reference): ratio fixed to this value, knee = kneeMinDb
    double fixedRatio = 0;
};

inline constexpr int kNumStyles = 14;
// calibration tools may compile the engine with a writable table (PRESS_TUNING_TABLE defined as `inline`)
#ifndef PRESS_TUNING_TABLE
#define PRESS_TUNING_TABLE inline constexpr
#endif
PRESS_TUNING_TABLE StyleTuning kStyles[kNumStyles] = {
//   name         description                                                                pkW  rms  pkDc  FB    knee atk  rel  slwM slwX act  opD  opA  lin    up     mb     sat   detOff ratM  variMu
    { "Clean",     "All-round, low distortion, feed-forward, program dependent.", 0.4065, 0.893, 0.0348, false, 5.811, 0.523, 0.299, 2.226, 0.2285, 207, 0.0, 0.0, false, false, false, 0.00, 1.347, 0.8434, 0.01329 },
    { "Classic",   "Vintage feedback compression, very program dependent.", 0, 0.00257, 189, true, 4.786, 2.489, 0.1027, 6.42, 1, 49, 0, 0.0, false, false, false, 0.02663, 3.059, 0.9032, 0.4409 },
    { "Opto",      "Relatively slow, very soft knee, more linear opto style.", 0.1211, 0.927, 44, false, 1.1, 3.843, 0.3156, 3.288, 0.06139, 500, 0, 2.392, false, false, false, 0.05, 0.53, 0.93, 0.004 },
    { "Vocal",     "Brings a lead vocal forward; mostly a matter of the threshold.", 0, 0.808, 13439, false, 34.58, 1.595, 0.0008083, 44.96, 0.7258, 300, 9.006, 0, false, false, false, 0.00, -10.38, 0.2245, 0.2029, 0.5721, 54, 266, 4 },
    { "Mastering", "As transparent as possible while still catching fast transients.", 0.1495, 2.53, 40, false, 0.143, 1.03, 1.456, 2.543, 0.5704, 5258, 0.02886, 0.0, false, false, false, 0.00, 0.7559, 1.835, -0.04 },
    { "Bus",       "Glue for mixes and subgroups; releases more aggressively, breathes.", 1, 28, 10, false, 3.014, 0.3376, 0.4271, 2.217, 0.09657, 219, 0.0, 0.0, false, false, false, 0.03, -0.01649, 1.004, -0.0002965 },
    { "Punch",     "Traditional analog-like feedback compression; good on anything.", 0, 13, 3958, true, 0.8, 0.235, 0.571, 3.0, 0, 250, 0.0, 0.0, false, false, false, 0.08, 0.377, 0.847, 0.013 },
    { "Pumping",   "Deep, over-the-top pumping for drums and EDM.", 1, 4.38, 115, false, 0.1805, 0.5454, 0.8998, 2.403, 0, 200, 0.0, 0.0, true, false, false, 0.00, 0.06686, 1.148, 0.000 },
    { "Versatile", "Punchy at longer attack times, tight and smooth at shorter ones.", 0, 0.0672, 645, false, 1.908, 0.6104, 0.1441, 6.014, 0.2943, 33, 0.0, 0, false, false, false, 0.00, 2.547, 0.8136, 0.008516 },
    { "Smooth",    "Smooth at all times; gluing with low ratio and longer times.", 0.0599, 0.208, 1259, false, 2.767, 0.6424, 0.1, 31.41, 0, 577, 0, 0.0, false, false, false, 0.00, -4.593, 0.1491, 0.1178 },
    { "Op-El",     "Opto-like tube compression, smooth and warm.", 0.7904, 159, 0.0269, true, 6.1, 52, 0.394, 20.64, 0, 600, 0, 4.498, false, false, false, 0.20, -1.256, 1.002, 0.015 },
    { "Vari-Mu",   "Variable-mu feedback compression: ratio rises with level, colourful.", 0, 0.456, 37, true, 13.3, 2.846, 0.18, 2.531, 0.2624, 500, 0.3, 0.0, false, false, false, 0.25, 8.157, 0.352, 1.117 },
    { "Upward",    "Pumping upward compression: raises the level when it drops below.", 0.5277, 23, 29, false, 0, 0.5889, 1.618, 1.0, 0.0, 300, 0.0, 0.0, true, true, false, 0.00, 0.00, 1.00, 0.000 },
    { "TTM",       "To The Max: three-band downward and upward compression.", 0.9813, 300, 0.989, false, 10.41, 0.1085, 0.08042, 1.0, 0.0, 200, 0.0, 0.0, false, false, true, 0.00, 0.00, 1.00, 0.000 },
};

// auto release: release multiplier from the program crest factor (dB above a sine's): <= crestLo -> autoSlow, >= crestHi -> autoFast
PRESS_TUNING_TABLE double kAutoCrestLo = 3.29, kAutoCrestHi = 8.92, kAutoSlow = 1.28, kAutoFast = 0.797;   // fitted to the reference
// knob laws (all styles; normalised so that Attack 10 ms, Release 150 ms, Ratio 4:1 are unchanged):
//   attack  = 10 ms x (Attack / 10 ms)^kAttackExp,  release = 150 ms x (Release / 150 ms)^kReleaseExp,
//   ratio   = 1 + 3 x ((R - 1) / 3)^kRatioExp (before the style's ratioMul), hold = kHoldScale x 50 ms x (Hold / 50 ms)^kHoldExp
PRESS_TUNING_TABLE double kAttackExp = 1.188, kReleaseExp = 1.046, kRatioExp = 0.945, kHoldScale = 1.306;   // fitted (Clean, round 2; hold: round 3)
PRESS_TUNING_TABLE double kHoldExp = 1.297;
// per-style release exponent where measured (Release 150 / 500 ms bounces); 0 = use kReleaseExp
PRESS_TUNING_TABLE double kStyleReleaseExp[kNumStyles] = { 0, 0.7102, 1.311, 0.1353, 0.3111, 0, 0, 0, 0, 0, 0.9401, 0, 0, 0 };
// Upward style: the detector level is floored at kUpwardFloorDb (no endless boost of silence / fade-ins), and the
// output sits kUpwardOutDb lower (measured on the reference: the same offset above and below the threshold)
PRESS_TUNING_TABLE double kUpwardFloorDb = -70.39, kUpwardOutDb = -2.631;
// auto gain: compensate this fraction of the static gain change a 0 dBFS signal would get
inline constexpr double kAutoGainFraction = 0.5;
// TTM: crossovers and the upward part (threshold offset below the user threshold, ratio)
PRESS_TUNING_TABLE double kTtmLowHz = 119.6, kTtmHighHz = 2500.0, kTtmUpOffsetDb = -19.79, kTtmUpRatio = 3.10;

// character modes (saturation at the oversampled rate; Drive 0..24 dB, small-signal gain stays 1)
// Tube: asymmetric exponential transfer y = (1 - e^{-k u}) / k with k = curvePos for u >= 0 and curveNeg for u < 0
//       (slope 1 at 0; the asymmetry keeps H2 above H3 at every drive). Diode / Bright: biased soft clipper of the given
//       hardness. Bright adds an HF pre-emphasis in front of the saturation and a partial de-emphasis after it.
// driveScale: the saturation runs at Drive x driveScale (dB); calibrated against the reference's harmonic content
struct CharacterTuning { const char* name; double bias, hardness, curvePos, curveNeg, preEmphDb, preEmphHz, deEmphDb; double driftDb, driftHz; double driveScale = 1.0; };
PRESS_TUNING_TABLE CharacterTuning kCharacters[4] = {
    { "Off",    0.0,  0.0, 0.0, 0.0, 0.0,    0.0,  0.0, 0.0,  0.0 },
    { "Tube",   0.0,  0.0, -0.01279, 0.001706, 0.0, 0.0, 0.0, 0.12, 0.17, 0.6437 },   // nearly linear (reference: no audible harmonics at -20 dBFS)
    { "Diode",  0.008014, 2.65, 0.0, 0.0, 0.0, 0.0, 0.0, 0.08, 0.23, 0.418 },   // harder, mostly odd harmonics
    { "Bright", 0.03135, 0.986, 0.0, 0.0, 6.181, 3000.0, -3.0, 0.10, 0.19, 0.4194 },   // saturation behind an HF pre-emphasis: added air
};
// pre-compressor character: the detector follows the saturated signal (as measured on the reference)
PRESS_TUNING_TABLE bool kCharDetect = true;
inline constexpr double kParamSmoothMs = 20.0;
} // namespace press
