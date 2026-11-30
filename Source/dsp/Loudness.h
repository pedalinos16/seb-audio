#pragma once
#include "Oversampler.h"
#include <array>
#include <atomic>
#include <vector>

namespace peq {
// Loudness meter per ITU-R BS.1770-4 / EBU R128 (Tech 3341, 3342) / ATSC A/85.
// K-weighting (pre-filter shelf + RLB high-pass, designed for any sample rate), 100 ms sub-blocks; momentary = 400 ms,
// short-term = 3 s, integrated = gated (absolute -70 LUFS, relative -10 LU) over 400 ms blocks with 75 % overlap,
// loudness range = P95 - P10 of the short-term values (absolute -70, relative -20 LU gate), true peak = max of 4x
// interpolated samples. Integrated / LRA use fixed histograms (0.01 LU bins): real-time safe, no allocation after prepare().
class LoudnessMeter {
public:
    void prepare(double sampleRate, int numChannels);
    void reset() noexcept;                 // also clears integrated / LRA / true peak
    void process(const double* const* ch, int numCh, int n) noexcept;
    template <typename T> void processAny(const T* const* ch, int numCh, int n) noexcept;
    // results (thread-safe reads)
    std::atomic<double> momentary{-200}, shortTerm{-200}, integrated{-200}, range{0}, truePeakDb{-200}, maxMomentary{-200}, maxShortTerm{-200};
    // offline helpers
    double integratedNow() const noexcept;
    double rangeNow() const noexcept;
private:
    struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double run(double x) noexcept { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
    static constexpr int kBins = 8000;     // -70 .. +10 LUFS in 0.01 LU
    static constexpr double kBinLo = -70.0, kBinW = 0.01;
    void endSubBlock() noexcept;
    double fs = 48000; int nch = 2, subLen = 4800, subPos = 0;
    Biquad pre[2], rlb[2];
    TruePeak4x tp[2];
    double acc = 0;                        // energy sum of the running 100 ms sub-block (channel weights 1)
    std::array<double, 30> sub{}; int subCount = 0, subIdx = 0;
    std::vector<double> mHistE, sHistE;    // energy sums per loudness bin (momentary blocks / short-term values)
    std::vector<unsigned> mHistN, sHistN;
    double tpMax = 0;
};
} // namespace peq
