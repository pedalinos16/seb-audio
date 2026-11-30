#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

// Fix Clip: restores clipped peaks by constrained least-squares AR interpolation (Janssen et al. style LSAR with the
// consistency constraint of declipping): the clipped samples of a frame are estimated jointly from the AR model of the
// frame, every estimate must lie at or beyond the clip level with the sign of the clipped value (active set: violators
// are pinned to the clip level and the rest re-solved), and model and estimates are refined over `quality` iterations.
// Unclipped samples pass bit-exactly (before the output gain).
namespace fixclip {
struct Params {
    bool autoThreshold = true;
    double thresholdDb = -1.0;     // manual clip level (dBFS) when auto is off
    int quality = 3;               // iterations 1..8
    double outputGainDb = -3.0;    // -24..0
    bool autoGain = true;          // lower the output gain further when restored peaks would exceed 0 dBFS
    bool deltaOnly = false, bypass = false;
};

class ClipEngine {
public:
    static constexpr int kMaxCh = 2;
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const Params& np) noexcept { pending = np; }
    void reset() noexcept;
    int latencySamples() const noexcept { return delay; }
    void process(double* const* io, int numCh, int n) noexcept { processT(io, numCh, n); }
    void process(float* const* io, int numCh, int n) noexcept { processT(io, numCh, n); }
    // meters / statistics (audio thread writes, GUI reads)
    std::atomic<float> clipLevelDb { 0 }, clippedPercent { 0 }, gainDb { 0 }, restoredPeakDb { -120 }, inPeakDb { -120 }, outPeakDb { -120 };
    std::atomic<int> clippedSamples { 0 };
    std::vector<int64_t>* clippedLog = nullptr;   // tests: input indices that were treated as clipped
    // level histogram of the input (|x| in 0.25 dB bins from -48 dBFS to 0 dBFS; the GUI reads and decays it)
    static constexpr int kHistBins = 192;
    std::array<std::atomic<int>, kHistBins> histogram {};
private:
    template <typename T> void processT(T* const* io, int numCh, int n) noexcept;
    void frame(int64_t s) noexcept;
    bool solve(int c, int64_t F0, int nF, const std::vector<int>& unk, double theta) noexcept;
    double& at(int c, int64_t i) noexcept { return ring[c][size_t(i & mask)]; }
    double& atOrig(int c, int64_t i) noexcept { return orig[c][size_t(i & mask)]; }
    double fs = 48000; int nch = 2, p = 32, H = 1024, C = 1024, delay = 2048;
    Params cur, pending;
    std::vector<double> ring[kMaxCh], orig[kMaxCh];
    std::vector<uint8_t> clipFlag[kMaxCh];   // per ring position: sample is clipped (sign in bit 1)
    int64_t mask = 0, written = 0, nextFrame = 0;
    // auto threshold: running peak over the last window (block maxima)
    std::vector<double> peakBlocks; int peakPos = 0, peakBlockLen = 480, peakCount = 0; double blockMax = 0, theta = 1.0;
    // scratch
    std::vector<double> win, xs, r, a, tmp, band, rhs, est;
    std::vector<int> unk, keep, freeU, nextU;
    double gain = 1.0, gainTarget = 1.0, gainCoef = 0.001, restoredPeak = 0;
    int64_t clipCount = 0, statStart = 0, statClipped = 0;
};
} // namespace fixclip
