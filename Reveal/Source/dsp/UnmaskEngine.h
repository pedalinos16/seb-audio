#pragma once
// Reveal - unmasking processor (Phase C). Pure C++ (maskcore + PEQ's analog-matched dynamic band filters), no JUCE.
//
// The decision runs deterministically in the audio thread: the main input and the side chain are analysed with the
// maskcore model (decision variant: 5-ms hop, longest window 32 ms, no backward masking -> 16 ms analysis delay) and
// the target's per-band loudness loss (dB-equivalent, from partial loudness) drives the gain per ERB channel:
//   Cut Masker: masker gain = -min(Max Cut,  Amount x (loss - threshold))   where and when the target is masked
//   Lift Target: target gain = +min(Max Lift, Amount x (loss - threshold))
// The channel gains are smoothed (1 Cam, attack / release) and applied by
//   Low Latency: 26 dynamic bells (PEQ EqBand, minimum phase, 0 samples latency), band gains fitted by least squares
//   Linear Phase: STFT (sqrt-Hann, N ~ 43 ms, 87.5 % overlap), per-bin gains, latency = N (reported exactly).
#include "maskcore/MaskEngine.h"
#include "maskcore/Fft.h"
#include "dsp/EqBand.h"
#include <array>
#include <atomic>
#include <vector>

namespace reveal {

enum class UnmaskMode { CutMasker = 0, LiftTarget = 1 };
enum class ApplyTo { Stereo = 0, Mid = 1, Side = 2 };
enum class Engine { LowLatency = 0, LinearPhase = 1 };
enum class Listen { Off = 0, TargetMasked = 1, MaskerMasking = 2 };

struct UnmaskParams {
    UnmaskMode mode = UnmaskMode::CutMasker;
    double amount = 0.5;        // 0..1  (1 = 1 dB of gain change per dB of loudness loss above the threshold)
    double sensitivity = 0.5;   // 0..1  (threshold = (1 - sensitivity) x 12 dB of loudness loss)
    double attackMs = 20.0, releaseMs = 200.0;
    double maxCutDb = 9.0, maxLiftDb = 4.0;
    double freqLo = 100.0, freqHi = 12000.0;
    ApplyTo apply = ApplyTo::Stereo;
    Engine engine = Engine::LowLatency;
    double mix = 1.0, outDb = 0.0;
    bool delta = false, bypass = false;
    Listen listen = Listen::Off;
    double fullScaleDbSpl = 90.0;
    bool headphones = false;    // listening profile: diffuse-field outer ear
    bool levelModel = false;    // calibration-free Level model
    double thresholdDb() const noexcept { return (1.0 - sensitivity) * 12.0; }
};

class UnmaskEngine {
public:
    static constexpr int kBands = 26;
    void prepare(double sampleRate, int maxBlock);
    void setParams(const UnmaskParams& p) noexcept { pending = p; }
    // io: main input (processed in place), sc: side chain (may be null)
    void process(float* const* io, int numCh, int n, const float* const* sc, int scCh) noexcept;
    int latencySamples() const noexcept { return latencyFor(pending.engine); }
    int latencyFor(Engine e) const noexcept { return e == Engine::LinearPhase ? N : 0; }
    void reset() noexcept;
    int channels() const noexcept { return nch; }
    double channelHz(int i) const noexcept { return eval.bank().fc(i); }

    // meters (audio thread writes, GUI reads): current gain change per ERB channel (dB, - = cut, + = lift),
    // target loss per channel (dB) and the target's total loudness loss (%)
    std::array<std::atomic<float>, maskcore::kFrameChannels> gainDb{}, lossDb{};
    std::atomic<float> lossPercent { 0 }, maxGainDb { 0 };
    // test hooks
    const std::vector<double>& channelGains() const noexcept { return gSmooth; }
    const maskcore::EvalFrame& lastEval() const noexcept { return ef; }
    double bandGain(int b) const noexcept { return bandNow[size_t(b)]; }
    double bandFreq(int b) const noexcept { return bandHz[size_t(b)]; }
private:
    void decide() noexcept;                                // new analysis frame -> channel gains -> band gains
    void processLowLatency(double* a, double* b, int m, bool stereo, peq::EqBand* bank, const double* gains) noexcept;
    void processLinear(double* a, double* b, int m) noexcept;
    void stftFrame() noexcept;
    double fs = 48000;
    UnmaskParams pending, cur;
    maskcore::MaskTuning dt;
    maskcore::ExcitationAnalyzer anaMain, anaSc;
    maskcore::MaskingEvaluator eval;
    maskcore::EvalFrame ef;
    std::vector<maskcore::AnalysisFrame> fMain, fSc;
    int nch = 0, hopMs = 5;
    // channel gains
    std::vector<double> gTarget, gSmooth, camOf;
    double aAtk = 0.1, aRel = 0.01;
    // low latency: bells
    std::array<double, kBands> bandHz{}, bandQ{}, bandTarget{}, bandNow{}, listenTarget{}, listenNow{};
    std::vector<double> fit;                               // kBands x nch least-squares fit matrix
    peq::EqBand bells[kBands], listenBells[kBands];
    // per bank (bells, listenBells) and band: samples the band has been exactly at 0 dB; after ~50 ms it is reset and skipped,
    // so a band that does nothing is an exact identity (no filter-state residue, whatever the compiler / maths library)
    int flatSamples[2][kBands] {};
    double aBand = 0.1;
    // linear phase: STFT
    int N = 2048, H = 256, inPos = 0, hopCount = 0;
    int64_t tAbs = 0;
    std::unique_ptr<maskcore::Fft> fft;
    std::vector<double> win, inA, inB, outA, outB, re, im, re2, im2, binGain;
    std::vector<int> binCh; std::vector<double> binFrac;
    int outPos = 0;
    // dry delay (aligns dry / delta / bypass with the linear-phase path)
    std::vector<double> dryL, dryR, scDL, scDR; int dPos = 0;
    // smoothed scalars
    double mixS = 1, outS = 1, bypassS = 0, deltaS = 0;
    bool first = true;
    Engine activeEngine = Engine::LowLatency;
    std::vector<double> bufA, bufB, mono, monoSc, sA, sB;
};

} // namespace reveal
