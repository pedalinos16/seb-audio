#pragma once
#include "CeilingParams.h"
#include "CeilingTuning.h"
#include "dsp/Oversampler.h"
#include "dsp/Loudness.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace ceiling {

// Lookahead brickwall smoother for a stream of required gains r[n] (linear, <= 1):
// h = sliding minimum over (L + 1 + ext) samples, g = two cascaded moving averages spanning L + 1 samples.
// Every weight is non-negative, so g[n] <= r[j] for all j in [n - L - ext, n - L]: with the audio delayed by L + ext,
// every gain applied to a sample is below the requirement of each window (of ext + 1 samples) that contains it.
class Brickwall {
public:
    void prepare(int maxWindow);
    void configure(int lookahead, int ext) noexcept;   // resets
    double push(double r) noexcept;
    int delay() const noexcept { return L + ext; }
private:
    struct Box { std::vector<double> buf; int len = 1, pos = 0; double sum = 0;
        double push(double v) noexcept; void reset(int n) noexcept; };
    std::vector<double> dv; std::vector<long long> di; int head = 0, tail = 0, cap = 1; long long t = 0;
    Box b1, b2; int L = 0, ext = 0;
};

class DelayLine {
public:
    void prepare(int maxDelay) { buf.assign(size_t(maxDelay + 1), 0.0); pos = 0; }
    void reset() noexcept { std::fill(buf.begin(), buf.end(), 0.0); pos = 0; }
    double process(double x, int d) noexcept {
        const int n = int(buf.size()); buf[size_t(pos)] = x;
        const double y = buf[size_t((pos - d + n) % n)]; pos = (pos + 1) % n; return y;
    }
private:
    std::vector<double> buf; int pos = 0;
};

// Symmetric (linear-phase) Kaiser-windowed low-pass, odd length -> integer delay (len - 1) / 2.
class FirLowpass {
public:
    void design(double fs, double passHz, double stopHz, double attenDb);
    void reset() noexcept { std::fill(hist.begin(), hist.end(), 0.0); pos = 0; }
    double process(double x) noexcept;
    int delay() const noexcept { return (int(h.size()) - 1) / 2; }
private:
    std::vector<double> h, hist; int pos = 0;
};

class CeilingEngine {
public:
    static constexpr int kMaxCh = 2, kChunk = 256;
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const CeilingParams& p) noexcept { pending = p; }
    void process(float* const* ch, int numCh, int n) noexcept;
    void process(double* const* ch, int numCh, int n) noexcept;
    int latencySamples() const noexcept { return latencyFor(pending); }
    int latencyFor(const CeilingParams& p) const noexcept;
    void reset() noexcept;
    // meters (audio thread writes)
    std::atomic<float> inPeakDb{-120}, outPeakDb{-120}, grDb{0}, grPeakHoldDb{0};
    peq::LoudnessMeter loudness;                      // output loudness / true peak
    std::atomic<bool> loudnessReset{false};
    // GUI history: one point per ~1/100 s (input peak, output peak, gain reduction, all dB); SPSC ring
    struct HistPoint { float in, out, gr; };
    static constexpr int kHist = 4096;
    std::array<HistPoint, kHist> hist{}; std::atomic<int> histWrite{0};
private:
    template <typename T> void processT(T* const* io, int numCh, int n) noexcept;
    template <typename T> void chunk(T* const* io, int numCh, int n) noexcept;
    struct Layout { int f, lw, det, osLat, safety, safetyExt; };
    Layout layoutFor(const CeilingParams& p) const noexcept;
    void configure(const Layout& l) noexcept;
    double fs = 48000; int nch = 2;
    CeilingParams pending, cur;
    int activeLog2 = 0; Layout lay{1, 0, 0, 0, 0, 0}; bool layValid = false; double gate = 1;
    int osLatTable[peq::Oversampler::kMaxLog2 + 1]{};
    peq::Oversampler os[kMaxCh];
    std::vector<double> inB[kMaxCh], osB[kMaxCh], outB[kMaxCh];
    // limiter state (oversampled rate)
    peq::TruePeak4x tpDet[kMaxCh];
    DelayLine aDelay[kMaxCh];
    Brickwall wall[kMaxCh];
    int fastHold[kMaxCh]{};
    double slow[kMaxCh]{}, fast[kMaxCh]{}, activity = 0, shFast[kMaxCh]{}, shSlow[kMaxCh]{}, shG[kMaxCh]{}, sus[kMaxCh]{};
    // final safety stage (host rate)
    peq::TruePeak4x tpOut[kMaxCh];
    FirLowpass tpLp[kMaxCh];
    DelayLine sDelay[kMaxCh], sDetDelay[kMaxCh];
    Brickwall sWall;
    // dry for audition / bypass
    DelayLine dryDelay[kMaxCh], rawDelay[kMaxCh];
    // smoothing, DC, dither
    double gainS = 1, ceilS = 1, outS = 1, bypassMix = 0, dcState[kMaxCh]{}, dcPrevIn[kMaxCh]{};
    double ditherErr[kMaxCh][9]{}; uint32_t rng[kMaxCh]{0x12345678u, 0x9abcdef1u};
    double grMin = 1; int histCount = 0, histLen = 480; float hIn = -120, hOut = -120, hGr = 0;
    bool first = true;
};
} // namespace ceiling
