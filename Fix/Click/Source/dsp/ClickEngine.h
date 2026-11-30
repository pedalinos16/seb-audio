#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

// Declick: click / mouth-click removal by autoregressive (AR) modelling.
//  detection: forward AND backward AR prediction errors both exceed T x robust residual level (clicks are unpredictable
//             from both sides; ordinary transients are predictable from at least one side)
//  repair:    least-squares AR interpolation (LSAR) of the detected gap from the surrounding signal (banded solve)
// Fixed latency (lookahead for right context). Samples without detections pass bit-exactly (delayed).
namespace fixclick {

enum class Mode { Clicks = 0, Mouth = 1 };
enum class Listen { Off = 0, Clicks = 1 };

struct Params {
    Mode mode = Mode::Clicks;
    double sensitivity = 5.0;     // 0..10
    double maxLenMs = 2.0;        // longest gap that is repaired
    double widenMs = 0.1;
    double minGapGain = 0.0;      // > 0: apply a repair only if it changes more than this x (gap length x prediction error power) (crackle)
    double skew = 0.0;            // frequency skew -1..+1 (clicks mode): < 0 favours low, wide clicks (vinyl), > 0 mid / high clicks        // click widening: repair area extended on both sides (0..2 ms; clicks with a decaying tail)
    bool link = true;             // repair the same positions in both channels
    Listen listen = Listen::Off;
    double outGainDb = 0.0;
    bool bypass = false;
};

struct Event { int64_t pos = 0; int len = 0; int ch = 0; };   // repaired gap (input sample index)

class ClickEngine {
public:
    static constexpr int kMaxCh = 2;
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const Params& np) noexcept { pending = np; }
    int latencySamples() const noexcept { return delay; }
    void reset() noexcept;
    void process(float* const* ch, int numCh, int n) noexcept { processT(ch, numCh, n); }
    void process(double* const* ch, int numCh, int n) noexcept { processT(ch, numCh, n); }

    // statistics / display (audio thread writes)
    std::atomic<int> totalRepairs { 0 };
    std::atomic<float> repairsPerSecond { 0 };
    static constexpr int kEvents = 1024;
    Event events[kEvents]; std::atomic<int> eventWrite { 0 };
    std::atomic<int64_t> processedSamples { 0 };
    std::atomic<float> inPeakDb { -120 }, outPeakDb { -120 };

    // internals exposed for tests
    double thresholdFor(double sensitivity) const noexcept;
    int order() const noexcept { return p; }

private:
    template <typename T> void processT(T* const* ch, int numCh, int n) noexcept;
    void analyse() noexcept;   // one hop
    bool arModel(const double* x0, int len, const double* x1, int len1, double* a, double reg = 0.0) noexcept;
    bool repair(int c, int64_t g0, int64_t g1, bool hfOnly) noexcept;
    bool periodicAt(int c, int64_t n, double f, const double* ar, const double* efBuf, int64_t E0, int nE) noexcept;
    bool lsar(int c, int64_t g0, int64_t g1, bool onHp) noexcept;
    bool residualClip(int c, int64_t g0, int64_t g1, double lim) noexcept;   // keep the predictable part, limit the unpredictable (click) part
    double& at(int c, int64_t i) noexcept { return ring[c][size_t(i & mask)]; }
    double& atHp(int c, int64_t i) noexcept { return hp[c][size_t(i & mask)]; }
    double& atOrig(int c, int64_t i) noexcept { return orig[c][size_t(i & mask)]; }
    double& atDet(int c, int64_t i) noexcept { return det[c][size_t(i & mask)]; }

    double fs = 48000;
    int nch = 2, p = 24, hop = 256, look = 1024, delay = 1280, frameExt = 512, maxLenMax = 384, dil = 6;
    Params pending, cur;
    std::vector<double> ring[kMaxCh], hp[kMaxCh], orig[kMaxCh], det[kMaxCh];   // det: skewed detection signal
    int64_t mask = 0, written = 0, nextHop = 0;
    // high-pass for mouth-click detection (2nd order, 1.5 kHz)
    double hb0 = 1, hb1 = 0, hb2 = 0, ha1 = 0, ha2 = 0, hz1[kMaxCh] {}, hz2[kMaxCh] {};
    // low-pass 2 kHz for negative skew
    double lb0 = 1, lb1 = 0, lb2 = 0, la1 = 0, la2 = 0, lz1[kMaxCh] {}, lz2[kMaxCh] {};
    // scratch
    std::vector<double> win, frame, ef, eb, mag, a, a2, band, rhs, cvec, saved;
    std::vector<float> score[kMaxCh];   // min(|forward|, |backward| residual) / threshold over the analysis range
    double gain = 1, thrC[kMaxCh] {}, sigC[kMaxCh] {};
    int repairsWindow = 0; int64_t windowStart = 0;
};
} // namespace fixclick
