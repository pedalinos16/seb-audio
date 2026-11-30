#pragma once
#include "FFT.h"
#include "KernelWorker.h"
#include "StereoResponse.h"
#include <memory>
#include <vector>

namespace peq {

// Linear Phase: symmetric FIR built from the summed analog magnitude responses (2x2 for L/R/M/S
// placement, each band's |H| used as a real zero-phase response), frequency sampling on a grid of
// 2L bins, IFFT, centred and Kaiser-windowed to L taps. Run as a uniformly partitioned FFT
// convolution (overlap-save, partition P). Latency = L/2 + P samples (exact).
class LinearPhaseEngine {
public:
    static constexpr int kNumRes = 5; // Low, Medium, High, Very High, Max
    static int tapsFor(double fs, int res);
    void prepare(double baseRate);          // allocates for the largest resolution
    void configure(int res) noexcept;       // RT-safe; resets the convolution
    int resolution() const noexcept { return res; }
    int latency() const noexcept { return L / 2 + P; }
    int taps() const noexcept { return L; }
    bool ready() const noexcept { return cur >= 0; }
    bool hasDesignedKernel() const noexcept { return cur >= 0 && cur != kIdentity; }
    bool design(const EqSnapshot& s);       // background thread
    void process(double* Lch, double* Rch, int n, bool stereo) noexcept;
    void reset() noexcept;
    // Kaiser window beta for the kernel; < 0 = automatic (1.0 for Low..High, 0 = rectangular for Very High/Max,
    // which keeps the long low-frequency tails intact; measured best compromise, see README)
    double kaiserBeta = -1.0;

private:
    struct Slot { std::vector<cplx> H[4]; bool diagonal = true; int config = -1; };
    void processBlock(bool stereo) noexcept;
    void adopt() noexcept;
    double fs = 48000;
    int res = 2, L = 8192, P = 256, K = 32, config = 0;
    std::atomic<int> configAtomic{0}, lAtomic{8192}, pAtomic{256};
    static constexpr int kIdentity = SlotExchange::kSlots; // extra slot: pure delay of L/2
    Slot slots[SlotExchange::kSlots + 1];
    SlotExchange ex;
    int cur = -1, from = -1, fadePos = 0, fadeBlocks = 8;
    // audio-thread state
    std::vector<cplx> fdl[2];            // K partitions x (2P) per channel (ring)
    int fdlPos = 0;
    std::vector<double> inBuf[2], prevIn[2], outBuf[2];
    int ioPos = 0;
    std::vector<cplx> tmpX, accA[2], accB[2];
    std::vector<std::unique_ptr<FFT>> ffts; // index by log2(2P)
    const FFT* fftP = nullptr;
    // designer-only
    std::vector<double> kernel;
    int maxL = 0, maxP = 0;
};
} // namespace peq
