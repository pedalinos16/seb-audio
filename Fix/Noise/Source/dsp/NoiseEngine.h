#pragma once
#include <array>
#include <atomic>
#include <complex>
#include <memory>
#include <vector>
#include "dsp/FFT.h"

// Fix Noise: stationary broadband and tonal noise reduction in the short-time spectrum.
//  noise profile: learned (average periodogram while LEARN is on) or adaptive (minimum statistics), split into a smooth
//                 "noisy" envelope and tonal peaks (hum, whine) with their own reduction
//  gain:          decision-directed a-priori SNR + log-spectral-amplitude (LSA) estimator, threshold (noise over-estimate),
//                 floor = reduction (+ the drawable curve), artifact control = DD weighting, a-priori SNR floor, smoothing
//                 across frequency and a limited fall per frame (musical noise)
//  latency:       one FFT frame, reported exactly. Hann analysis / synthesis, 75 % overlap.
namespace fixnoise {
enum class Mode { Adaptive = 0, Learned = 1 };
struct Params {
    Mode mode = Mode::Adaptive;
    bool learn = false;            // while true: (re)learn the profile from the input
    double reductionDb = 12.0;     // noisy part: gain floor 0..40 dB
    double tonalReductionDb = 20.0;   // tonal components (hum, whine) can go deeper without artifacts
    double thresholdDb = 0.0;      // -10..+10: noise estimate scaled by this
    double artifactControl = 50.0; // 0..100 %
    std::array<double, 8> curveDb {};   // extra reduction per point (-12..+12 dB)
    bool link = true, deltaOnly = false, bypass = false;
};

class NoiseEngine {
public:
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const Params& p) noexcept { pending = p; }
    void reset() noexcept;
    int latencySamples() const noexcept { return N; }
    int fftSize() const noexcept { return N; }
    void process(double* const* io, int numCh, int n) noexcept { processT(io, numCh, n); }
    void process(float* const* io, int numCh, int n) noexcept { processT(io, numCh, n); }
    // learned profile (bins 0..N/2) for state recall: get on any thread after learning; set from the message thread
    std::vector<float> learnedProfile() const;
    void setLearnedProfile(const std::vector<float>& profile);
    bool hasProfile() const noexcept { return profileValid.load(); }
    void setAnalysisChannels(int n) noexcept { analysisCh = n; }   // evaluation: gains from the first n channels, applied to all
    // display (audio thread writes per frame, GUI reads): input, output, noise estimate in dB per display band
    static constexpr int kDisplayBands = 160;
    std::array<std::atomic<float>, kDisplayBands> dispIn {}, dispOut {}, dispNoise {};
    double displayFreq(int band) const noexcept;   // centre frequency of a display band
private:
    template <typename T> void processT(T* const* io, int numCh, int n) noexcept;
    void frame() noexcept;
    double curveAt(double hz) const noexcept;
    double fs = 48000; int nch = 2, N = 2048, R = 512, K = 1025;
    Params cur, pending;
    std::unique_ptr<peq::FFT> fft;
    std::vector<double> win;
    std::array<std::vector<double>, 2> inBuf, outAcc, dry;   // last N inputs, overlap-add accumulator, delayed dry (delta / bypass)
    std::array<std::vector<std::complex<double>>, 2> spec;
    std::vector<double> P, Psm, lambda, prof, env, Gprev, Pprev, G, Gs, tmpSort, learnAcc, staged;
    std::vector<std::vector<double>> subMin; std::vector<double> curMin; int subFrames = 8, subCount = 0, subIdx = 0, framesSeen = 0;
    std::vector<char> tonalMask; std::vector<double> xiLocal, pPres, lamAvg;
    long learnFrames = 0; bool wasLearning = false;
    std::atomic<bool> profileValid { false }, stagedPending { false };
    int fill = 0, outPos = 0, dryPos = 0, nActive = 1, analysisCh = 2;
};
} // namespace fixnoise
