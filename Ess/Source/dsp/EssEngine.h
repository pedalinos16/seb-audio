#pragma once
#include "EssParams.h"
#include "SpscRing.h"
#include "SibilanceDetector.h"
#include "SpectralShaper.h"
#include "dsp/FirHalfband.h"
#include <array>
#include <atomic>
#include <vector>

namespace ess {

// 2nd-order TPT state-variable filter section (HP or LP), double precision.
struct Svf {
    double g = 0.1, k = 1.414, ic1 = 0, ic2 = 0;
    void set(double fc, double q, double fs) noexcept;
    double lp(double x) noexcept;
    double hp(double x) noexcept;
    void reset() noexcept { ic1 = ic2 = 0; }
};

// Fixed-capacity ring delay line.
struct Delay {
    std::vector<double> buf; int pos = 0;
    void init(int maxDelay) { buf.assign(size_t(maxDelay + 1), 0.0); pos = 0; }
    void reset() { std::fill(buf.begin(), buf.end(), 0.0); pos = 0; }
    double process(double x, int d) noexcept {
        const int n = int(buf.size());
        buf[size_t(pos)] = x;
        int r = pos - d; if (r < 0) r += n;
        pos = pos + 1 == n ? 0 : pos + 1;
        return buf[size_t(r)];
    }
};

// Sliding maximum over the last W samples (monotonic deque in fixed arrays).
struct SlidingMax {
    std::vector<double> val; std::vector<long> idx; int head = 0, tail = 0, cap = 1; long t = 0;
    void init(int maxW) { cap = maxW + 2; val.assign(size_t(cap), 0); idx.assign(size_t(cap), 0); reset(); }
    void reset() { head = tail = 0; t = 0; }
    double process(double x, int W) noexcept;
};

class EssEngine {
public:
    static constexpr int kMaxCh = 2;
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const EssParams& p) noexcept { pending = p; }
    void process(float* const* ch, int numCh, int n, const float* const* sc = nullptr, int scCh = 0) noexcept;
    void process(double* const* ch, int numCh, int n, const double* const* sc = nullptr, int scCh = 0) noexcept;
    int latencySamples() const noexcept { return latencyFor(pending); } // for the pending parameters
    int latencyFor(const EssParams& p) const noexcept;
    int splitDelay() const noexcept { return (firLen - 1) / 2; }
    void reset() noexcept;

    // metering (audio thread writes, GUI reads)
    std::atomic<float> meterGrDb{0}, meterDetectDb{-120}, meterSidechainDb{-120}, meterLoudnessDb{-40}, meterInDb{-120}, meterOutDb{-120};
    // Learn (GUI requests, audio thread collects, GUI reads after learnReadyCount changes)
    void requestLearn(double seconds) noexcept { learnRequest.store(int(seconds * fs)); }
    std::atomic<int> eventCount{0};   // number of reduction events (sibilants) so far
    std::atomic<int> learnRequest{0}, learnProgressPct{0}, learnReadyCount{0};
    LearnSuggestion learnSuggestion() const noexcept { return learnResult; }
    SpscRing<DisplayFrame, 4096> display;

private:
    template <typename T> void processT(T* const* ch, int numCh, int n, const T* const* sc, int scCh) noexcept;
    void applyStructure() noexcept;
    void updateFilters() noexcept;
    double fs = 48000;
    int nch = 2;
    EssParams pending, cur;
    bool first = true;
    int lookahead = 0, latency = 0, preDelay = 0, laFixed = 0;
    // detection
    Svf hp1[kMaxCh], hp2[kMaxCh], lp1[kMaxCh], lp2[kMaxCh];
    double env[kMaxCh]{}, peakDecay = 0.99;
    SlidingMax smax[kMaxCh];
    double grCur[kMaxCh]{};            // smoothed reduction in dB (positive)
    double activeSamples[kMaxCh]{};    // time the reduction target has been active (program-dependent release)
    double relCoef[kMaxCh]{}, fastRel = 0.01;
    Delay audioDelay[kMaxCh], detDelay[kMaxCh], bandDelay[kMaxCh], gainDelay[kMaxCh];
    // split band: linear-phase band-pass FIR (complementary subtraction keeps perfect reconstruction)
    int firLen = 193;
    std::vector<double> kernel, window, firHist[kMaxCh]; int firPos = 0;
    double kernHp = -1, kernLp = -1;
    void designKernel(double hp, double lp) noexcept;
    double firProcess(int c, double x) noexcept;
    // oversampling around the gain stage (linear phase)
    peq::FirHalfband2x upA1[kMaxCh], upA2[kMaxCh], upB1[kMaxCh], upB2[kMaxCh], upG1[kMaxCh], upG2[kMaxCh], dn1[kMaxCh], dn2[kMaxCh];
    Delay osAlign[kMaxCh][3];
    Delay dryOs[kMaxCh], detOs[kMaxCh];
    SpectralShaper spectral[kMaxCh];
    // Single Vocal
    SibilanceDetector sib;
    bool inEvent = false; double eventPeak = 0;
    long learnLeft = 0, learnTotal = 0; std::array<int, 90> learnHist{}; std::vector<float> learnSpec; LearnSuggestion learnResult;
    Delay levelAlign[kMaxCh]; int vocalDelay = 0; double sibL = 0; // 1-sample alignment at the 2x rate for the 4x chain (audio, band, gain)
    int osLatency[3] = {0, 0, 0};
    std::vector<double> osBuf[kMaxCh][4];
    // smoothed parameters
    double loudPow = 1e-4, loudDb = -40;
    double inS = 1, thrS = -20, rangeS = 12, outS = 1, bypassMix = 0, hpS = 6000, lpS = 20000;
    int filterCountdown = 0;
    // display accumulation
    int dispCount = 0, dispLen = 240;
    DisplayFrame acc;
};

} // namespace ess
