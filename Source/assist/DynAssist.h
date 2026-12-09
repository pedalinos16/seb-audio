#pragma once
// Mixing Assist for the dynamics plug-ins (Press, Ceiling, Bands): rule-based parameter proposals from a short
// "learn" pass over the playing input (no machine learning). Plain C++ (no JUCE) so it can be unit-tested;
// see docs/MIX_ASSIST.md ("Dynamics assists").
//
// The learner measures what a compressor / limiter needs to know: the distribution of the short-term level
// (10th ... 99th percentile of 50 ms RMS values), peak / true peak, crest factor, transient density, BS.1770
// loudness (integrated, loudness range) and, for Bands, the level of eight frequency regions over time.
// analyse() turns that into a few proposals; each proposal is a list of parameter changes (id + real value)
// with a plain-language reason. The GUI panel applies them to the plug-in's parameters.
#include <array>
#include <memory>
#include <string>
#include "MixAssist.h"
#include <vector>
#include "../dsp/FFT.h"
#include "../dsp/Loudness.h"

namespace peq::assist {

enum class DynPlugin { Press, Ceiling, Bands, Calm };

struct ParamChange {
    std::string id;       // parameter ID of the plug-in (e.g. "threshold", "b2_ratio")
    float value = 0.0f;   // real (not normalised) value; choices and bools: index / 0 or 1
    std::string text;     // for display, e.g. "-21.5 dB", "Vocal"
};

struct DynSuggestion {
    std::string title;    // short, e.g. "Threshold and ratio"
    std::string reason;   // one or two sentences for the user
    std::vector<ParamChange> changes;
};

// What the learner measured (levels in dBFS unless noted).
struct DynStats {
    double activeSeconds = 0;
    float rmsP10 = -200, rmsP50 = -200, rmsP90 = -200, rmsP99 = -200;   // 50 ms RMS, active material only
    float peakDb = -200, truePeakDb = -200;                              // input peak / true peak (dBTP)
    float crestDb = 0;                                                   // peak minus overall RMS
    float transientsPerSecond = 0;                                       // 10 ms steps that rise >= 6 dB over the last 50 ms
    float integratedLufs = -200, loudnessRange = 0;
    float dynamicRangeDb() const { return rmsP90 - rmsP10; }
};

constexpr int kDynRegions = 8;
// frequency regions for Bands: 20, 80, 200, 500, 1200, 3000, 6000, 12000, 20000 Hz
extern const float kDynRegionEdgeHz[kDynRegions + 1];

class DynLearner {
public:
    static constexpr double kNeededSeconds = 15.0;   // active (non-silent) audio wanted
    void prepare(double sampleRate, int channels = 2);   // channels: 1 or 2
    void reset();
    // interleaved L, R (R is ignored for 1 channel); silent parts are skipped
    void pushStereo(const float* interleaved, int frames);
    double activeSeconds() const { return double(active.size()) * 0.01; }
    float progress() const { return float(std::min(1.0, activeSeconds() / kNeededSeconds)); }
    bool ready() const { return activeSeconds() >= 4.0; }   // enough for a first result

    DynStats stats() const;
    // per active FFT frame: mean square (linear) of each region; used by the Bands proposals and the tests
    const std::vector<std::array<float, kDynRegions>>& regionFrames() const { return regions; }

    std::vector<DynSuggestion> analyse(DynPlugin, int source) const;
    static int sourceCount(DynPlugin);
    static const char* sourceName(DynPlugin, int source);
    static const char* defaultSourceHint(DynPlugin);   // GUI: question above the source list
    static std::string sourceHint(DynPlugin, int source);   // GUI help text: what this choice sets (built from its table)

private:
    void block10ms();
    void fftFrame();
    double fs = 48000.0; int ch = 2, blockLen = 480;
    std::unique_ptr<peq::LoudnessMeter> loud;
    std::vector<float> sl, sr, sm;                   // de-interleaved scratch, mono sum
    double accSq = 0; float accPeak = 0; int accN = 0;
    struct Block { float rmsDb, peakDb; };
    std::vector<Block> active;                       // active 10 ms blocks (> -60 dBFS)
    double sumMs = 0; float maxPeak = 0;
    std::unique_ptr<peq::FFT> fft;
    int fftN = 4096, fftHop = 2048, fftFill = 0;
    std::vector<float> ring, window;
    std::vector<std::complex<double>> work;
    std::vector<std::array<float, kDynRegions>> regions;
    std::unique_ptr<Learner> spec;                   // Calm: the spectral analysis of the EQ assist (resonances, regions) on the mono sum
    std::array<int, kDynRegions + 1> regionBin {};
    double windowSq = 1.0;
};

} // namespace peq::assist
