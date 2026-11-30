#pragma once
#include <array>
#include <atomic>
#include <vector>
#include "dsp/SibilanceDetector.h"

// Fix Breath: finds breaths - unvoiced (no periodicity), not sibilant (little energy above 4 kHz relative to below
// 3 kHz), clearly quieter than the voice but above the noise floor, lasting at least ~70 ms - and lowers them by a
// fixed amount (gain mode) or down to a target level (target mode), with lookahead fades. Everything else passes as is.
namespace fixbreath {
enum class Mode { Gain = 0, Target = 1 };
struct Params {
    Mode mode = Mode::Gain;
    double gainDb = -15.0;        // -40 .. -3 (gain mode)
    double targetDb = -50.0;      // dBFS (target mode): breaths louder than this are brought down to it
    double fadeMs = 30.0;         // 5 .. 100
    double sensitivity = 50.0;    // 0 .. 100
    bool deltaOnly = false, bypass = false;
};

class BreathEngine {
public:
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const Params& p) noexcept { pending = p; }
    void reset() noexcept;
    int latencySamples() const noexcept { return D; }
    void process(double* const* io, int numCh, int n) noexcept { processT(io, numCh, n); }
    void process(float* const* io, int numCh, int n) noexcept { processT(io, numCh, n); }
    void setAnalysisChannels(int n) noexcept { analysisCh = n; }   // evaluation hook (ground truth rides along)
    // meters / display (audio thread writes, GUI reads)
    std::atomic<float> meterLevelDb { -120 }, meterVoiceDb { -120 }, meterFloorDb { -120 }, meterReductionDb { 0 }, meterLikelihood { 0 };
    std::atomic<int> breathCount { 0 };
    std::vector<long>* eventLog = nullptr;   // breath starts (input samples), command line / tests
    std::vector<float>* gainTrace = nullptr; // applied gain per output sample (tests)
private:
    template <typename T> void processT(T* const* io, int numCh, int n) noexcept;
    void analyseHop() noexcept;
    double gainAt(long u) noexcept;
    double fs = 48000; int nch = 2, D = 9600, analysisCh = 2;
    Params cur, pending;
    ess::SibilanceDetector det;
    // short-term level
    std::vector<double> lvRing; int lvPos = 0, lvLen = 960; double lvSum = 0;
    double voiceDb = -20, voicePow = 0.01, floorDb = -90, voiceCoef = 0, floorRise = 0;
    // breath segments in input time
    struct Seg { long start = 0, end = -1; double sumDb = 0; int frames = 0; };   // sumDb: sum of frame powers (linear)
    static constexpr int kSegs = 64;
    std::array<Seg, kSegs> segs {}; int segHead = 0, segCount = 0;
    long runStart = -1, lastCand = -1000000; double runSumDb = 0; int runFrames = 0; bool runConfirmed = false;
    long t = 0;   // input sample index
    int hop = 120, hopCount = 0;
    std::array<std::vector<double>, 2> delay; int dPos = 0;
    double gainSmooth = 1.0;
};
} // namespace fixbreath
