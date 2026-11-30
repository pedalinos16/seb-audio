#pragma once
#include "dsp/AnalogPrototype.h"
#include <array>
#include <vector>

namespace calm {

enum class Mode { Soft = 0, Hard = 1 };
enum class StereoMode { LeftRight = 0, MidSide = 1 };
enum class Phase { Minimum = 0, Linear = 1 };
inline constexpr int kNumWeightBands = 8;
inline constexpr int kNumFreeze = 6;

struct CalmParams {
    Mode mode = Mode::Soft;
    double depth = 5.0;        // 0..20  (10 = remove the full excess above the envelope in Hard mode)
    double detail = 5.0;       // 0..10  (higher = narrower, more selective cuts)
    double attackMs = 5.0;     // 0.5..100 (at 1 kHz; built-in: faster at HF)
    double releaseMs = 60.0;   // 5..500  (at 1 kHz)
    // tilt section (-1..+1): separate low (< ~500 Hz) and high (> ~2 kHz) scaling, gentle shelves
    double detailTiltLow = 0, detailTiltHigh = 0, attackTiltLow = 0, attackTiltHigh = 0, releaseTiltLow = 0, releaseTiltHigh = 0;
    double maxCutDb = 24.0;    // 0..40
    double harmonicProtect = 0.5; // 0..1: protect moving harmonics of a pitched source, cut only stationary resonances
    int resolution = 1;        // 0 Low, 1 Normal, 2 High (FFT 1024/2048/4096 @48 kHz)
    int quality = 0;           // 0 Normal, 1 High, 2 Ultra (time resolution: hop N/4, N/8, N/16)
    Phase phase = Phase::Minimum;
    bool lowLatency = false;   // forces minimum phase without lookahead: 0 latency
    StereoMode stereoMode = StereoMode::LeftRight;
    double link = 1.0;         // 0..1
    double focus = 0.0;        // -1 (only L/M) .. +1 (only R/S)
    double mix = 1.0;          // 0..1
    double trimDb = 0.0;       // wet trim (before mix)
    double outDb = 0.0;        // out gain (after mix)
    bool autoGain = false;     // loudness compensation of the processing (slow, +-12 dB)
    int listenBand = 0;        // 0 = off, 1..8: hear the removed signal (delta) in that band's region
    bool delta = false, bypass = false, sidechain = false;
    // sensitivity ("depth curve") bands: PEQ prototypes, gain = sensitivity in dB (+ = more reduction)
    std::array<peq::BandParams, kNumWeightBands> bands{};
    // frozen (static) notches: bells with negative gain, applied together with the dynamic reduction
    std::array<peq::BandParams, kNumFreeze> freeze{};
};

// Default depth curve: low cut 40 Hz, high cut 20 kHz (off), six neutral bells (off).
inline CalmParams defaultParams() {
    CalmParams p;
    for (int i = 0; i < kNumWeightBands; ++i) { p.bands[size_t(i)] = peq::BandParams::off(); p.bands[size_t(i)].q = 1.0; }
    for (auto& f : p.freeze) { f = peq::BandParams::off(); f.type = peq::BandType::Bell; f.freq = 1000; f.q = 4; f.gainDb = 0; }
    p.bands[0].type = peq::BandType::LowCut; p.bands[0].freq = 40; p.bands[0].slopeDbPerOct = 12; p.bands[0].enabled = true;
    p.bands[1].type = peq::BandType::HighCut; p.bands[1].freq = 20000; p.bands[1].slopeDbPerOct = 12;
    const double f[] = {100, 300, 1000, 3000, 6000, 12000};
    for (int i = 2; i < kNumWeightBands; ++i) { p.bands[size_t(i)].type = peq::BandType::Bell; p.bands[size_t(i)].freq = f[i - 2]; }
    return p;
}

inline constexpr int kDisplayPoints = 256;
struct SpectrumFrame { float inputDb[kDisplayPoints]; float reductionDb[kDisplayPoints]; };

} // namespace calm

namespace calm {
// Peak of a per-bin curve (learn / freeze analysis).
struct CurvePeak { double freq = 0, valueDb = 0, q = 1; };
// Local maxima above minDb, 40 Hz..16 kHz, at least 1/3 octave apart, strongest first; Q from the -50 % width.
std::vector<CurvePeak> findCurvePeaks(const float* curve, int K, double fs, int N, int maxPeaks, double minDb);
}
