#pragma once

namespace ess {

enum class DetectMode { Allround = 0, SingleVocal = 1 };
enum class Processing { Wide = 0, Split = 1, Spectral = 2 };
enum class StereoMode { Stereo = 0, Mid = 1, Side = 2 };
enum class Listen { Off = 0, Trigger = 1, Delta = 2 };

struct EssParams {
    DetectMode mode = DetectMode::SingleVocal;
    double thresholdDb = -20.0;   // detection level threshold (dBFS of the band-limited detection signal); <= -80 = -inf
    double rangeDb = 12.0;        // maximum reduction (positive dB)
    double hpHz = 6000.0;         // detection band high-pass (2..20 kHz)
    double lpHz = 20000.0;        // detection band low-pass  (2..20 kHz)
    double lookaheadMs = 10.0;    // 0..15 ms (manual: ~10 ms often optimal for vocals)
    double sAmount = 1.0, shAmount = 1.0;  // 0..1: separate strength for S (high) and SH (low) sibilants
    bool autoThreshold = false;   // threshold relative to the running vocal level (consistent in quiet and loud parts)
    bool lookaheadOn = true;      // on: constant 15 ms latency; off: zero latency, wide band, no oversampling
    double stereoLink = 1.0;      // 0..1
    StereoMode stereoMode = StereoMode::Stereo;
    Processing processing = Processing::Wide;
    int oversampling = 0;         // 0 = 1x, 1 = 2x, 2 = 4x
    bool sidechain = false;       // detect from the external side chain
    Listen listen = Listen::Off;
    double inputDb = 0.0;
    double outputDb = 0.0;
    bool bypass = false;
};

// One display frame (~5 ms) for the scrolling GUI display.
struct DisplayFrame {
    float inPeak = 0, outPeak = 0, grDb = 0, sibilance = 0, detectDb = -120;
    float eventDb = 0;   // > 0 on the frame where a reduction event (one sibilant) ended: its peak reduction
};

} // namespace ess

namespace ess {
struct LearnSuggestion { double hpHz = 6000, lpHz = 20000, thresholdDb = -20; long frames = 0; bool valid = false; };
// From the mean sibilant spectrum (power per bin) and a histogram of sibilant detection levels (1 dB bins, -90..0 dBFS).
LearnSuggestion suggestFromLearn(const float* spec, int bins, double binHz, const int* hist, int histSize, long frames);
}
