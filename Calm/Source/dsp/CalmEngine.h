#pragma once
#include "CalmParams.h"
#include "dsp/FFT.h"
#include "../../../Ess/Source/dsp/SpscRing.h"
#include <atomic>
#include <complex>
#include <memory>
#include <vector>

namespace calm {

// Resonance suppressor. STFT analysis (double precision, sqrt-Hann, 87.5 % overlap or more); the per-bin reduction is
// applied either as a minimum-phase FIR (default; lookahead N/2 or 0 in low-latency mode) or by STFT resynthesis
// (linear phase, latency N). Real-time safe after prepare().
class CalmEngine {
public:
    static constexpr int kMaxCh = 2;
    static int fftSizeFor(double fs, int resolution);
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const CalmParams& p) noexcept { pending = p; }
    void process(float* const* ch, int numCh, int n, const float* const* sc = nullptr, int scCh = 0) noexcept;
    void process(double* const* ch, int numCh, int n, const double* const* sc = nullptr, int scCh = 0) noexcept;
    static int latencyFor(const CalmParams& p, double fs) noexcept {
        if (p.lowLatency) return 0;
        const int n = fftSizeFor(fs, p.resolution);
        return p.phase == Phase::Linear ? n : n / 2;   // minimum phase: lookahead of half a frame
    }
    int latencySamples() const noexcept { return latencyFor(pending, fs); }
    int minPhaseTaps() const noexcept { return M; }
    void reset() noexcept;

    // GUI data
    ess::SpscRing<SpectrumFrame, 8> display;
    std::atomic<float> meterMaxReductionDb{0}, meterPitchHz{0}, meterAutoGainDb{0};
    // assistant meters (smoothed ~300 ms): harshness = mean excess 2-8 kHz (dB), energy-weighted mean reduction (dB),
    // frequency of the strongest reduction, mean reduction below 300 Hz, voicedness of the source
    std::atomic<float> meterHarshDb{0}, meterAvgRedDb{0}, meterMaxRedHz{0}, meterLowRedDb{0}, meterVoiced{0};
    double sampleRate() const noexcept { return fs; }
    // test hook: last per-bin reduction (dB, positive) for channel c
    const std::vector<double>& lastReduction(int c) const noexcept { return grSmooth[c]; }
    int fftSize() const noexcept { return N; }

private:
    template <typename T> void processT(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept;
    void configure(int resolution, int quality) noexcept;
    void processFrame(bool stereo, bool useSc) noexcept;
    void updateWeights() noexcept;
    void updateEnvelopeWindows() noexcept;
public:
    static double depthCurveDb(const CalmParams& p, double f);   // also used by the GUI
private:
    double fs = 48000;
    int nch = 2, N = 2048, H = 256, maxN = 8192, res = -1, qual = -1, preDelay = 0;
    Phase phaseCfg = Phase::Minimum; bool lowLatCfg = false;
    std::vector<double> detailEff, marginDb;
    CalmParams pending, cur;
    bool first = true, weightsDirty = true;
    double lastDetail = -1;
    std::vector<std::unique_ptr<peq::FFT>> ffts;    // by order
    const peq::FFT* fft = nullptr;
    std::vector<double> win;                          // sqrt-Hann (periodic)
    std::vector<double> inRing[kMaxCh], scRing[kMaxCh], outAcc[kMaxCh], dryRing[kMaxCh];
    int inPos = 0, outPos = 0, hopCount = 0, dryPos = 0;
    std::vector<std::complex<double>> X[kMaxCh], D[kMaxCh];
    std::vector<double> pSmooth[kMaxCh];
    double detRise = 0.5, detFall = 0.1;
    std::vector<double> pDb[kMaxCh], envDb, excess, weightDb, grTarget, grSmooth[kMaxCh], prefix, tauA, tauR, tmp;
    std::vector<int> envLo, envHi;
    double lbG = 0.1, lbK = 1.4, lbI1[2]{}, lbI2[2]{};
    double mixS = 1, trimS = 1, outS = 1, bypassMix = 0, agDry = 1e-9, agWet = 1e-9, agGain = 1;
    int displayCounter = 0;
    std::vector<int> dispBin0, dispBin1;
    // zero-latency path: minimum-phase FIR per work channel, crossfaded each hop
    void designMinPhase(int c) noexcept;
    int M = 512;
    std::vector<double> kern[kMaxCh][2]; int kCur = 0; int fadePos = 0;
    std::vector<double> hist[kMaxCh]; int histPos = 0;
    std::vector<std::complex<double>> cep;
    // harmonic protect: pitch estimate + long-term (stationary) excess per bin
    void estimatePitch(int wc, bool useSc) noexcept;
    double acBufPower(int k, int wc, bool useSc) const noexcept;
    std::vector<std::complex<double>> acBuf; std::vector<double> winAc, persist, harmMask;
    double f0 = 0, voiced = 0, mHarsh = 0, mAvg = 0, mLow = 0;
    std::vector<double> staticDb, learnAcc, avgRed;
    int learnFramesLeft = 0, learnFramesTotal = 0, snapCounter = 0;
    std::vector<float> learnSnap, freezeSnap;
public:
    // Learn: accumulate the mean excess for `seconds` (GUI thread requests, audio thread runs, GUI reads the result)
    void requestLearn(double seconds) noexcept { learnRequestFrames.store(int(seconds * fs / H)); }
    std::atomic<int> learnRequestFrames{0}, learnProgressPct{0}, learnReadyCount{0};
    const std::vector<float>& learnResult() const noexcept { return learnSnap; }   // valid after learnReadyCount changed
    // Freeze source: long-term (~5 s) average reduction per bin, republished twice per second
    std::atomic<int> freezeSnapVersion{0};
    const std::vector<float>& freezeSource() const noexcept { return freezeSnap; }
    int bins() const noexcept { return N / 2; }
private:
public:
    double pitchHz() const noexcept { return voiced > 0.3 ? f0 : 0.0; }
    double voicedness() const noexcept { return voiced; }
private:
    bool zl = false;
};
} // namespace calm
