#pragma once
#include "dsp/FFT.h"
#include <array>
#include <complex>
#include <memory>
#include <vector>

namespace bands {

// Bank of complementary linear-phase low-pass filters ("edges"), run as uniformly partitioned overlap-save FFT
// convolutions on a shared input. Left/right are packed as one complex signal (kernels are real), so one complex
// convolution filters both channels. Each edge kernel is the zero-phase magnitude M(f) = 1 / (1 + (f/fc)^(slope/6))
// (-6 dB at fc, `slope` dB/oct on both sides: LP + HP = 1 exactly), sampled, centred and Blackman-windowed.
// Differences of edge outputs give band regions that telescope exactly back to the delayed input.
// Latency = L + P samples. Kernel changes are designed on the audio thread (at most one per block) and crossfaded
// over one block.
class LinPhaseBank {
public:
    static constexpr int kMaxEdges = 12;
    void prepare(double fs);
    int latency() const noexcept { return L + P; }
    void reset() noexcept;
    // wanted edge (fc <= 0 disables). Cheap; the design happens inside tick() at block boundaries.
    void setEdge(int i, double fc, int slope) noexcept;
    bool edgeReady(int i) const noexcept { return edges[size_t(i)].cur >= 0; }
    // push one stereo sample; per-edge outputs (aligned with the delayed input) and the delayed input itself
    void tick(double l, double r, std::array<std::complex<double>, kMaxEdges>& y, std::complex<double>& dry) noexcept;
    static double magnitude(double f, double fc, int slope) noexcept { return 1.0 / (1.0 + std::pow(f / fc, slope / 6.0)); }
private:
    using cplx = std::complex<double>;
    struct Edge {
        double fc = 0, slope = 24, wantFc = 0; int wantSlope = 24;
        std::vector<cplx> H[2]; int cur = -1;   // kernel buffers (double-buffered), cur = active, -1 = none
        int fadeFrom = -1;                       // previous buffer during a one-block crossfade
        std::vector<cplx> out;                   // P output samples (complex: re = L, im = R)
    };
    void design(Edge& e, int buf) noexcept;
    void block() noexcept;
    double fs = 48000; int L = 2048, P = 512, K = 8, F = 8192;
    std::unique_ptr<peq::FFT> fft2P, fftF;
    std::vector<cplx> fdl; int fdlHead = 0;     // K spectra of 2P
    std::vector<cplx> inBuf, prevIn, dryRing, work, acc, acc2, designBuf;
    std::vector<double> window;
    int pos = 0, dryPos = 0;
    std::array<Edge, kMaxEdges> edges;
};
} // namespace bands
