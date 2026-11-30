#pragma once
#include "FirHalfband.h"
#include <vector>

namespace peq {
// Linear-phase oversampler for one channel: cascade of up to 5 half-band stages (2x ... 32x).
// latencyOs(): up+down delay in samples of the oversampled rate (sum over stages); callers pad to a multiple of the factor
// so the latency at the base rate is an integer.
class Oversampler {
public:
    static constexpr int kMaxLog2 = 5;
    void setup(double baseRate, int maxBlock, double passbandHz = -1.0);   // allocates
    void setFactorLog2(int k) noexcept { log2 = k < 0 ? 0 : (k > kMaxLog2 ? kMaxLog2 : k); reset(); }
    int factorLog2() const noexcept { return log2; }
    int factor() const noexcept { return 1 << log2; }
    void reset() noexcept;
    void up(const double* in, double* out, int n) noexcept;     // out: n * factor
    void down(const double* in, double* out, int n) noexcept;   // in: n * factor
    int latencyOs() const noexcept;                              // round-trip delay at the oversampled rate
private:
    FirHalfband2x u[kMaxLog2], d[kMaxLog2];
    std::vector<double> buf[2];
    int log2 = 0, maxBlk = 512;
};

// 4x polyphase interpolator for true-peak detection (ITU-R BS.1770-4 Annex 2 style; Kaiser-windowed sinc, 48 taps per
// phase). push() returns the largest absolute value among the 4 interpolated points between the delayed samples.
class TruePeak4x {
public:
    static constexpr int kTaps = 48;                 // per phase (4x longer than the BS.1770 reference filter: accurate to ~22 kHz)
    static constexpr int kDelay = kTaps / 2;         // samples of delay of the returned estimate
    TruePeak4x();
    void reset() noexcept { for (auto& v : hist) v = 0; pos = 0; }
    double push(double x) noexcept;
private:
    double h[4][kTaps];
    double hist[2 * kTaps]{};
    int pos = 0;
};
} // namespace peq
