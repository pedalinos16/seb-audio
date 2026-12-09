#pragma once
// Calm — central tuning (calibrated against reference bounces, tools/calibration).
// Detection: per-bin power smoothed with detRiseMs / detFallMs (Soft: fall x (1 + softFallPerDetail x Detail)).
// Envelope: mean of dB over +-width/2 octaves, width = envWidthOct x 2^(-Detail / envDetailDiv).
// Excess e = level - envelope - (marginBase + marginPerDetail x Detail) + depth curve.
// Soft: reduction = D x softGain x softKnee x ln(1 + e / softKnee)        (saturating, level independent)
// Hard: reduction = D x hardGain x e x clamp((level + 60 - hardLevelOffset) / hardLevelSpan, 0, 1)
// D = 0.5 x (Depth / 5)^depthExp (Hard: hardDepthExp).
// Times: attack / release at 1 kHz, scaled by (f / 1 kHz)^timeExp.
namespace calm {
struct CalmTuning {
    double detRiseMs, detFallMs, softFallPerDetail, envWidthOct, envDetailDiv, marginBase, marginPerDetail;
    double softGain, softKnee, hardGain, hardLevelOffset, hardLevelSpan, timeExp;
    double depthExp = 2.187;       // depth factor = 0.5 x (Depth / 5)^depthExp (1 = proportional)
    double hardDepthExp = 3.0;     // the same for Mode Hard (round 3: Hard Depth 10 4.38 -> 3.56 dB)
};
#ifndef CALM_TUNING_DECL
#define CALM_TUNING_DECL inline constexpr
#endif
CALM_TUNING_DECL CalmTuning kTune = {
    /* detRiseMs */ 2.0, /* detFallMs */ 87.88, /* softFallPerDetail */ 0.1, /* envWidthOct */ 7.288, /* envDetailDiv */ 10.03,
    /* marginBase */ 4.387, /* marginPerDetail */ 0.05398, /* softGain */ 0.1474, /* softKnee */ 85.45, /* hardGain */ 0.1022,
    /* hardLevelOffset */ 0.01601, /* hardLevelSpan */ 50.0, /* timeExp */ -0.5,
};
} // namespace calm
