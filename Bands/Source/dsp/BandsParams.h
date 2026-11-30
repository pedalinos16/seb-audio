#pragma once
#include <array>

namespace bands {

inline constexpr int kMaxBands = 6;
enum class DynMode { Compress = 0, Limit = 1, Expand = 2, Gate = 3, Upward = 4 };
enum class StereoMode { Stereo = 0, Mid = 1, Side = 2 };
enum class PhaseMode { Dynamic = 0, Linear = 1, Minimum = 2 };

struct BandSettings {
    bool enabled = false;
    double loHz = 200, hiHz = 2000;   // processing band edges (half-gain points); lo <= 20 Hz = open below, hi >= 20 kHz = open above
    int slope = 24;                   // edge slope 6..48 dB/oct
    DynMode mode = DynMode::Compress;
    double thresholdDb = -20;         // -80..0 dBFS (sine peak)
    double ratio = 4;                 // 1..100 (Limit = infinite)
    double rangeDb = 24;              // maximum gain change (magnitude) 0..30
    double kneeDb = 6;                // 0..30
    double attackMs = 10, releaseMs = 100;
    double lookaheadMs = 0;           // 0..20
    double gainDb = 0;                // band output (make-up) gain, -30..30
    double link = 1.0;                // stereo link 0..1
    StereoMode stereo = StereoMode::Stereo;
    bool triggerSeparate = false; double trigLoHz = 200, trigHiHz = 2000;   // detection range
    bool sidechain = false;           // detect from the external side chain
    bool solo = false, mute = false, bypass = false;
};

struct BandsParams {
    std::array<BandSettings, kMaxBands> bands{};
    PhaseMode phase = PhaseMode::Dynamic;
    int oversampling = 0;             // 0 1x, 1 2x, 2 4x
    double mix = 1.0;                 // 0..2
    double outDb = 0;
    bool bypass = false;
};

// Static gain computer (dB in -> gain change dB). Exposed for tests and the GUI.
double staticGain(const BandSettings& b, double levelDb) noexcept;
// Magnitude (dB) of one band's dynamic-phase filter pair at frequency f when the band applies gainDb (analog prototype).
double bandResponseDb(const BandSettings& b, double gainDb, double f, PhaseMode mode = PhaseMode::Dynamic) noexcept;

} // namespace bands
