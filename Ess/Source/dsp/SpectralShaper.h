#pragma once
#include "dsp/FFT.h"
#include <complex>
#include <memory>
#include <vector>

namespace ess {
// Spectral de-essing: STFT (sqrt-Hann, 75 % overlap) that applies the broadband reduction R (dB) only to the bins
// inside the detection band, weighted by the 1/3-octave-smoothed energy of each bin (r_k = R * E_k / E_max).
// Exact reconstruction when R = 0. Latency = N.
class SpectralShaper {
public:
    void prepare(double sampleRate);
    void reset() noexcept;
    int latency() const noexcept { return N; }
    double process(double x, double reductionDb, double hpHz, double lpHz) noexcept;
private:
    void frame(double hp, double lp) noexcept;
    double fs = 48000; int N = 512, H = 128, pos = 0, hop = 0;
    std::vector<double> in, rRing, outAcc, win, pw, sm;
    std::vector<std::complex<double>> X;
    std::unique_ptr<peq::FFT> fft;
    int outPos = 0;
};
} // namespace ess
