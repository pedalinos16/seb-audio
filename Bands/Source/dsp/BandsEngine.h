#pragma once
#include "BandsParams.h"
#include "dsp/EqBand.h"
#include "LinPhaseBank.h"
#include "dsp/FirHalfband.h"
#include <atomic>
#include <vector>

namespace bands {

// 2nd-order TPT state-variable section (HP/LP), used for the detection band and solo filters.
struct Svf2 {
    double g = 0.1, k = 1.414, i1 = 0, i2 = 0;
    void set(double fc, double q, double fs) noexcept;
    double lp(double x) noexcept; double hp(double x) noexcept;
    double ap(double x) noexcept;   // (s^2 - k s + 1) / (s^2 + k s + 1)
    void reset() noexcept { i1 = i2 = 0; }
};

// Linkwitz-Riley crossover edge built from Butterworth order n (1, 2, 4): LR(2n) low/high pass and the matching allpass.
// LP + HP = AP exactly (for n = 1 the high pass is polarity-inverted).
struct LREdge {
    int n = 2; double g = 0.1; double q[2] = {0.7071067811865476, 0.7071067811865476};
    Svf2 lpS[2][2], hpS[2][2], apS[2]; double l1[2]{}, h1[2]{}, a1 = 0;   // 2nd-order sections / 1st-order states
    void set(double fc, double fs, int order) noexcept;
    double lp(double x) noexcept; double hp(double x) noexcept; double ap(double x) noexcept;
    void reset() noexcept;
};

// Per-band, per-channel level detector + gain computer + ballistics (+ lookahead).
struct BandDynamics {
    Svf2 hp[2], lp[2];
    double ms = 0, gain = 0, activity = 0;
    std::vector<double> win, gdelay; int head = 0, tail = 0; long t = 0; std::vector<long> idx; int gpos = 0;
    void prepare(int maxLookahead);
    void reset() noexcept;
};

class BandsCore {
public:
    static constexpr int kMaxCh = 2;
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const BandsParams& p) noexcept { pending = p; }
    void process(float* const* ch, int numCh, int n, const float* const* sc = nullptr, int scCh = 0) noexcept;
    void process(double* const* ch, int numCh, int n, const double* const* sc = nullptr, int scCh = 0) noexcept;
    int latencySamples() const noexcept { return latencyFor(pending); }
    int latencyFor(const BandsParams& p) const noexcept;
    void reset() noexcept;
    int laQuant = 1;   // lookahead (latency) is quantised to multiples of this (the oversampling factor)
    // meters
    std::array<std::atomic<float>, kMaxBands> bandGainDb{};     // current dynamic gain change per band (dB)
    std::array<std::atomic<float>, kMaxBands> bandLevelDb{};    // detection level per band (dBFS)
    std::atomic<float> outPeakDb{-120}, inPeakDb{-120};
private:
    template <typename T> void processT(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept;
    void configureFilters() noexcept;
    double fs = 48000; int nch = 2, laMax = 0;
    BandsParams pending, cur;
    bool first = true;
    // dynamic-phase filters: per band, per work channel, a pair of shelves (low edge +G, high edge -G)
    peq::EqBand shelfA[kMaxBands][2], shelfB[kMaxBands][2];
    BandDynamics dyn[kMaxBands][2];
    double gainNow[kMaxBands][2]{};
    std::vector<double> delayL, delayR; int dpos = 0, dlen = 1;
    std::vector<double> dryL, dryR; int drpos = 0, drlen = 1;
    std::array<double, peq::kSubBlock> bufL{}, bufR{}, dL{}, dR{};
    Svf2 soloHp[kMaxBands][2][2], soloLp[kMaxBands][2][2];
    double mixS = 1, outS = 1, bypassMix = 0;
    // per-sample band gains of the current sub-block (dB), used by the minimum / linear phase paths
    double gBuf[kMaxBands][2][peq::kSubBlock]{};
    // minimum phase: per band and work channel an LR split at each inner edge; act = crossfade in/out for structure changes
    LREdge mpLo[kMaxBands][2], mpHi[kMaxBands][2];
    double mpAct[kMaxBands]{}, mpLoF[kMaxBands]{}, mpHiF[kMaxBands]{}; int mpKey[kMaxBands]{};
    // linear phase
    LinPhaseBank lin;
    std::vector<double> gRing[kMaxBands][2]; int gRingPos = 0, gRingLen = 1;
    // processing-mode switch: short fade out / in
    PhaseMode activePhase = PhaseMode::Dynamic; double modeGate = 1;
    void processMinimum(int m, bool stereo) noexcept;
    void processLinear(int m, bool stereo) noexcept;
};

// Public engine: runs one of three cores at 1x / 2x / 4x the host rate behind linear-phase half-band resamplers
// (audio and side chain). Switching the factor fades out, swaps and fades in (10 ms each).
class BandsEngine {
public:
    static constexpr int kMaxCh = 2;
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const BandsParams& p) noexcept { pending = p; }
    void process(float* const* ch, int numCh, int n, const float* const* sc = nullptr, int scCh = 0) noexcept;
    void process(double* const* ch, int numCh, int n, const double* const* sc = nullptr, int scCh = 0) noexcept;
    int latencySamples() const noexcept { return latencyFor(pending); }
    int latencyFor(const BandsParams& p) const noexcept;
    void reset() noexcept;
    std::array<std::atomic<float>, kMaxBands> bandGainDb{}, bandLevelDb{};
    std::atomic<float> outPeakDb{-120}, inPeakDb{-120};
private:
    template <typename T> void processT(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept;
    template <typename T> void chunk(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept;
    double fs = 48000; int nch = 2, maxBlk = 512;
    BandsParams pending;
    BandsCore cores[3];
    peq::FirHalfband2x up1[2], dn1[2], up2[2], dn2[2], su1[2], su2[2];
    int osLat[3]{}; bool pad2 = false; double z2[2]{}, zs2[2]{};   // pad2: one 2x-rate sample so that the 4x latency is an integer
    int activeOs = 0; double gate = 1;
    std::vector<double> in[2], mid[2], os[2], sMid[2], sOs[2];
};

} // namespace bands