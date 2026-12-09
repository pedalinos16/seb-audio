#pragma once
namespace ceiling {
struct CeilingParams {
    double gainDb = 0;            // input gain 0..30
    double ceilingDb = -0.1;      // output level -30..0
    double lookaheadMs = 1.0;     // 0..5
    double attackMs = 274.9;      // 0..1000 (slow stage); defaults = the reference's (calibrated)
    double releaseMs = 400.0;     // 1..1000 (slow stage)
    double linkTransient = 0.75;  // 0..1
    double linkRelease = 1.0;     // 0..1
    int style = 5;                // Modern
    bool truePeak = false;
    int oversamplingLog2 = 0;     // 0..5 (1x..32x)
    bool dcFilter = false;
    bool unityGain = false;
    bool audition = false;
    int ditherBits = 0;           // 0 off, 16, 24
    int noiseShaping = 0;         // 0 optimized-none (plain TPDF), 1 moderate, 2 strong
    bool bypass = false;
};
}
