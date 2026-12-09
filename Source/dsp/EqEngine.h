#pragma once
#include "EqBand.h"
#include "Dynamics.h"
#include "Halfband.h"
#include "FirHalfband.h"
#include "KernelWorker.h"
#include "LinearPhase.h"
#include "NaturalPhase.h"
#include <atomic>
#include <array>
#include <vector>

namespace peq {

inline constexpr int kMaxBands = 24;
enum class PhaseMode { ZeroLatency = 0, Natural = 1, Linear = 2 };

// Whole EQ: oversampling to >= 176.4 kHz, 24 bands, output gain, bypass. Double precision.
// Real-time safe after prepare(): no allocation, no locks.
class EqEngine {
public:
    ~EqEngine() { worker.stop(); }
    // Audio thread (or before prepare). Changing mode/resolution resets the filters and changes latency().
    void setPhaseMode(PhaseMode m, int linearResolution) noexcept;
    PhaseMode phaseMode() const noexcept { return mode; }
    int latencySamples() const noexcept;
    // For tests/tools: block until the background designer has produced a kernel for the current settings.
    bool waitForKernel(int timeoutMs = 5000);
    uint32_t kernelCount() const noexcept { return kernelsDesigned.load(); }
    // Offline rendering (bounce): the audio thread waits for the first kernel of a phase mode instead of passing the
    // signal through unprocessed until the background designer has finished.
    void setOffline(bool b) noexcept { offline = b; }
    void setLinearKaiserBeta(double b) noexcept { linear.kaiserBeta = b; } // tuning/tests
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void reset();
    void setBand(int i, const BandParams& p) noexcept { bands[size_t(i)].setTarget(p); }
    void setOutputGainDb(double db) noexcept { outTarget = std::pow(10.0, db / 20.0); }
    void setBypass(bool b) noexcept { bypassTarget = b ? 1.0 : 0.0; }
    // in-place, non-interleaved. sc: optional external sidechain (1 or 2 channels)
    void process(float* const* ch, int numCh, int n, const float* const* sc = nullptr, int scCh = 0) noexcept;
    void process(double* const* ch, int numCh, int n, const double* const* sc = nullptr, int scCh = 0) noexcept;
    // live dynamic gain offset per band (dB) for the GUI
    float dynamicOffsetDb(int band) const noexcept { return dynDb[size_t(band)].load(std::memory_order_relaxed); }
    int oversampling() const noexcept { return os; }
    double internalRate() const noexcept { return fs * os; }

private:
    template <typename T> void processImpl(T* const* ch, int numCh, int n, const T* const* sc, int scCh) noexcept;
    void runDetectors(int m, bool stereo, bool haveSc) noexcept;
    void applyMode() noexcept;
    void publishSnapshot(bool stereo) noexcept;
    void designerJob();
    PhaseMode mode = PhaseMode::ZeroLatency, pendingMode = PhaseMode::ZeroLatency;
    int lpRes = 2, pendingRes = 2;
    std::atomic<int> modeAtomic{0};
    FirHalfband2x fu1[2], fu2[2], fd1[2], fd2[2];
    double firResamplerLatency = 0;
    NaturalPhaseCorrector natural;
    LinearPhaseEngine linear;
    SnapshotExchange snapX;
    EqSnapshot lastSnap{}; bool snapValid = false;
    uint32_t designedVersion = 0xffffffffu; int designedMode = -1;
    std::atomic<uint32_t> kernelsDesigned{0};
    std::atomic<int> kernelMode{-1}; // phase mode of the last designed kernel (-1: none since the last reconfiguration)
    bool offline = false;
    std::vector<double> dryDelay[2]; int dryPos = 0, maxDelay = 1;
    bool firstBlock = true;
    void processSub(double* L, double* R, int n, bool stereo) noexcept;
    double fs = 48000.0;
    int os = 4, nch = 2;
    std::array<EqBand, kMaxBands> bands;
    Halfband2x up1[2], up2[2], dn1[2], dn2[2];
    std::array<double, kMaxInternalBlock> iL{}, iR{}, mid{};
    std::array<double, kSubBlock> bL{}, bR{}, dryL{}, dryR{}, dM{}, dS{}, scL{}, scR{}, scM{}, scS{};
    std::array<BandDetector, kMaxBands> detectors;
    std::array<std::atomic<float>, kMaxBands> dynDb{};
    double outGain = 1.0, outTarget = 1.0, outCoef = 0.0;
    double bypassMix = 0.0, bypassTarget = 0.0, bypassStep = 0.0;
    KernelWorker worker; // declared last: stopped/destroyed first
};

} // namespace peq
