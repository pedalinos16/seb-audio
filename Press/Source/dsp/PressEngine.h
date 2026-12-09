#pragma once
#include "PressParams.h"
#include "PressTuning.h"
#include "dsp/EqBand.h"
#include "dsp/Loudness.h"
#include "dsp/Oversampler.h"
#include <array>
#include <atomic>
#include <vector>

namespace press {

// Static gain change (dB) for a steady detector level L (dBFS, sine peak) — the curve the knee display draws and the tests
// check. Feedback styles: equilibrium of the output-referenced gain computer (equals the feed-forward curve for a hard knee).
PressParams withStyleLocks(const PressParams& p) noexcept;
double staticGain(const PressParams& p, double L) noexcept;

// Side-chain EQ: 6 bands, PEQ shapes (analog-matched EqBand) + brickwall (2 x 96 dB/oct) + all-pass; Stereo/Mid/Side bands.
class ScEq {
public:
    void prepare(double fs);
    void set(const std::array<ScBand, kScBands>& b) noexcept;
    void process(double* L, double* R, int n, bool stereo) noexcept;   // in place, any n
    void reset() noexcept;
    bool active() const noexcept { return any; }
private:
    peq::EqBand eq[kScBands][2];
    struct Ap { double g = 0.1, k = 1.4, s1[2]{}, s2[2]{}; } ap[kScBands];
    std::array<ScBand, kScBands> cur{};
    double fs = 48000; bool any = false;
};

// Linkwitz-Riley 24 dB/oct crossover (two Butterworth SVF stages per side) + the matching all-pass (LP + HP = AP).
struct Lr4 {
    double g = 0.1, k = 1.4142135623730951, s[5][2]{};   // [lp1, lp2, hp1, hp2, ap]
    void set(double fc, double fs) noexcept;
    double run(int idx, double x, int mode) noexcept;     // mode 0 lp, 1 hp, 2 ap
    double lp(double x) noexcept { return run(1, run(0, x, 0), 0); }
    double hp(double x) noexcept { return run(3, run(2, x, 1), 1); }
    double ap(double x) noexcept { return run(4, x, 2); }
    void reset() noexcept { for (auto& a : s) a[0] = a[1] = 0; }
};

class PressEngine {
public:
    static constexpr int kMaxCh = 2, kChunk = 256;
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const PressParams& p) noexcept { pending = p; }
    void process(float* const* ch, int numCh, int n, const float* const* sc = nullptr, int scCh = 0) noexcept;
    void process(double* const* ch, int numCh, int n, const double* const* sc = nullptr, int scCh = 0) noexcept;
    int latencySamples() const noexcept { return latencyFor(pending); }
    int latencyFor(const PressParams& p) const noexcept;
    void reset() noexcept;
    // meters
    std::atomic<float> inPeakDb{-120}, outPeakDb{-120}, scPeakDb{-120}, grDb{0}, dotLevelDb{-120}, dotGainDb{0}, programCrestDb{0};
    std::array<std::atomic<float>, 2> grChDb{};
    peq::LoudnessMeter loudness;
    struct HistPoint { float in, out, gr; };
    static constexpr int kHist = 4096;
    std::array<HistPoint, kHist> hist{}; std::atomic<int> histWrite{0};
private:
    template <typename T> void processT(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept;
    template <typename T> void chunk(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept;
    double saturate(double x, int c) noexcept;
    double curve(double u) const noexcept;
    // TTM (three-band): audio and detector splits per channel, per-band detector / gain
    struct Ttm { Lr4 aLo, aHi, dLo, dHi; double pk[3]{}, ms[3]{}, g[3]{}; } ttm[2];
    double fs = 48000; int nch = 2;
    PressParams pending, cur;
    bool first = true;
    ScEq scEq;
    // detector / gain state per detection channel
    struct Det { double pk = 0, ms = 0, g = 0, gs = 0, activity = 0, pkS = 0, msS = 0, crest = 3; int hold = 0; } det[2];
    std::vector<double> gDelay[2]; int gPos = 0;
    std::vector<double> aDelay[2]; int aPos = 0;
    std::vector<double> dryDelay[2]; int dPos = 0;
    // oversampling
    int activeOs = 0; double osGate = 1;
    peq::Oversampler osA[2], osG[2];
    int osLatTable[peq::Oversampler::kMaxLog2 + 1]{};
    std::vector<double> bufA[2], bufG[2], upA[2], upG[2], padBuf[2]; int padPos = 0;
    // character state (oversampled rate)
    double emphS[2]{}, deemphS[2]{}, dcX[2]{}, dcY[2]{}, driftA = 0, driftB = 0, driftV = 0; unsigned rng = 0x2468ace1u;
    // smoothing
    double mixS = 1, outS = 1, bypassMix = 0;
    double histIn = -120, histOut = -120, histGr = 0; int histCount = 0, histLen = 480;
};
} // namespace press
