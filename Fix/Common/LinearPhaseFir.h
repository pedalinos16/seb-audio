#pragma once
#include <complex>
#include <functional>
#include <memory>
#include <vector>
#include "dsp/FFT.h"
#include "dsp/KernelWorker.h"   // peq::SlotExchange, peq::KernelWorker

namespace fix {
// Linear-phase FIR from a magnitude response, designed on a background thread (frequency sampling on 2L bins, IFFT,
// centred, Kaiser-windowed to L taps) and run as a uniformly partitioned FFT convolution (overlap-save).
// Latency = L/2 + P samples (exact). New kernels are crossfaded. Same kernel for every channel.
class LinearPhaseFir {
public:
    // magnitude(f) for f in Hz; called on the designer thread. Return false from `changed` if no redesign is needed.
    using MagnitudeFn = std::function<double(double)>;
    void prepare(double sampleRate, double seconds, int numChannels, double crossfadeSec = 0.03);
    void setDesigner(std::function<bool(MagnitudeFn&)> provider) { provide = std::move(provider); }   // before start()
    void start(int intervalMs = 50);
    void stop();
    int latency() const noexcept { return L / 2 + P; }
    bool ready() const noexcept { return cur >= 0; }
    void process(double* const* ch, int numCh, int n) noexcept;   // in place
    void reset() noexcept;
    // offline rendering (bounce, command line): no designer thread; the owner calls designNow() from its process call,
    // so the kernel follows the audio exactly however fast it is rendered. Not real-time safe (FFT, allocation).
    void setOffline(bool off) { if (off == offlineMode) return; offlineMode = off; if (off) stop(); else start(); }
    bool offline() const noexcept { return offlineMode; }
    bool designNow() { return design(); }
    ~LinearPhaseFir() { stop(); }
private:
    void processBlock(int nc) noexcept;
    void adopt() noexcept;
    bool design();
    double fs = 48000, beta = 2.0; bool offlineMode = false;
    int L = 32768, P = 1024, K = 32, nch = 2, fadeBlocks = 2;
    std::unique_ptr<peq::FFT> fftP, fftBig;
    std::vector<std::complex<double>> slot[peq::SlotExchange::kSlots];
    peq::SlotExchange ex;
    int cur = -1, from = -1, fadePos = 0;
    std::vector<std::complex<double>> fdl[2], accA[2], accB[2];
    std::vector<double> inBuf[2], prevIn[2], outBuf[2];
    int fdlPos = 0, ioPos = 0;
    std::vector<std::complex<double>> designBuf; std::vector<double> kernel;
    std::function<bool(MagnitudeFn&)> provide;
    peq::KernelWorker worker;
};
} // namespace fix
