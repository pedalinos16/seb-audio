#pragma once
// Reveal / maskcore - streaming analysis (samples -> excitation frames) and masking evaluation (target vs. maskers).
// Pure C++, no JUCE. All buffers are allocated in prepare(); process()/push() are allocation- and lock-free.
#include "Auditory.h"
#include "Fft.h"
#include <complex>
#include <cstdint>
#include <memory>
#include <vector>

namespace maskcore {

constexpr int kFrameChannels = 96;   // channel capacity of a broadcast frame (default grid: 83)

// Per-frame analysis result of one audio channel: what a Track instance broadcasts (no audio).
struct AnalysisFrame {
    int64_t pos = 0;                 // sample position of the frame centre (analyzer input stream)
    int32_t nch = 0;
    float levelDb = -100;            // free-field SPL of the frame (all components)
    float E[kFrameChannels]{};       // excitation at the cochlea, linear power (0 dB = 1)
    float tonality[kFrameChannels]{};// 0 = noise-like, 1 = tonal (excitation weighted, smoothed)
};

class ExcitationAnalyzer {
public:
    void prepare(double sampleRate, const MaskTuning& t);
    void reset() noexcept;
    // Push n samples; writes finished frames to out (at most maxOut) and returns their count.
    int process(const float* x, int n, AnalysisFrame* out, int maxOut) noexcept;
    int hopSamples() const noexcept { return H; }
    // level calibration "a full-scale sine = X dB SPL" (analysis thread; takes effect with the next frame)
    void setFullScaleDbSpl(double db) noexcept { calib = dbToPow(db + 10.0 * std::log10(2.0)); }
    // listening profile: diffuse-field outer ear (headphones) instead of free field (monitors)
    void setDiffuseField(bool d) noexcept { diffuse = d; }
    // Level model: level-independent excitation (see ExcitationBank::setLevelIndependent)
    void setLevelModel(bool l) noexcept { exc.setLevelIndependent(l); }
    // frames describe the time at their centre; a frame is emitted this many samples after its centre
    int centreDelaySamples() const noexcept { return halfMax; }
    const ExcitationBank& bank() const noexcept { return exc; }
    double sampleRate() const noexcept { return fs; }
    // components of the last frame (test / Bark-mode access)
    const std::vector<Component>& lastComponents() const noexcept { return comps; }
private:
    struct Res {
        int L = 0, N = 0, k0 = 0, k1 = 0, D = 1, histPos = 0, histCount = 0, every = 1, phase = 0;
        double norm = 1, lo = 0, hi = 1e9;   // components belong to this resolution if lo <= reassigned f < hi
        std::unique_ptr<Fft> fft;
        std::vector<double> w, dw, bre, bim;
        std::vector<std::complex<double>> hist;   // hist: (D + 1) x (k1 - k0)
        std::vector<Component> comps;             // components of the last update (long windows are updated every
                                                  // `every` hops: at least 75 % window overlap)
        double level = 0;
    };
    void analyse(int64_t centre, AnalysisFrame& f) noexcept;
    void updateResolution(Res& R, int64_t centre) noexcept;
    MaskTuning tune;
    ExcitationBank exc;
    double fs = 48000, calib = 1, tonA = 0.1;
    bool diffuse = false;
    int H = 120, halfMax = 0, ringMask = 0;
    int64_t total = 0, nextCentre = 0;
    std::vector<float> ring;
    std::vector<Res> res;
    std::vector<Component> comps;
    std::vector<double> E, ton, tonS;
};

// Masking metrics of one target channel at one frame time.
struct EvalFrame {
    int64_t pos = 0;
    int32_t nch = 0;
    float targetDb[kFrameChannels]{};    // target excitation (dB)
    float maskerDb[kFrameChannels]{};    // combined masker excitation, simultaneous (dB)
    float thresholdDb[kFrameChannels]{}; // masked threshold incl. temporal masking and absolute threshold (dB)
    float marginDb[kFrameChannels]{};    // audibility margin: target excitation above masked threshold (dB)
    float nAlone[kFrameChannels]{};      // short-term specific loudness of the target alone (sone/Cam, monaural)
    float nPartial[kFrameChannels]{};    // short-term partial specific loudness (sone/Cam, monaural)
    float lossDb[kFrameChannels]{};      // loudness loss per band, dB-equivalent (0..60)
    float maskerTonality[kFrameChannels]{};
    float loudAlone = 0, loudPartial = 0;        // instantaneous loudness (sone)
    float stlAlone = 0, stlPartial = 0;          // short-term loudness (sone)
    float ltlAlone = 0, ltlPartial = 0;          // long-term loudness (sone)
    float phonAlone = 0, phonPartial = 0;        // loudness level of the short-term loudness (phon)
    float lossPercent = 0, lossPhon = 0;         // total loudness loss (short-term)
};

class MaskingEvaluator {
public:
    // earFactor: 2 for a channel heard by both ears (mono / diotic), 1 when L and R are evaluated as two ears
    void prepare(const MaskTuning& t, double sampleRate, int hopSamples, double earFactor = 2.0);
    void reset() noexcept;
    void setEarFactor(double earFactor) noexcept { ear = earFactor; detOffset = earFactor > 1.5 ? tune.dioticDetectionDb : 0.0; }
    // Level model (calibration-free): masking from the target-to-masker excitation ratio per band with a fixed offset,
    // no absolute threshold, no temporal masking; loudness loss from the audible fraction (see psychoacoustic_model.md)
    void setLevelModel(bool l) noexcept { levelModel = l; }
    bool levelModelOn() const noexcept { return levelModel; }
    // Push the target frame and the masker frames of the same time (nm may be 0). Returns true when `out` holds the
    // evaluation of the frame lookaheadFrames() earlier (backward masking needs the future of the masker).
    bool push(const AnalysisFrame& target, const AnalysisFrame* const* maskers, int nm, EvalFrame& out) noexcept;
    int lookaheadFrames() const noexcept { return B; }
    const ExcitationBank& bank() const noexcept { return exc; }
    const PhonTable& phon() const noexcept { return phonTab; }
private:
    MaskTuning tune;
    ExcitationBank exc;
    PhonTable phonTab;
    int nch = 0, B = 0, F = 0, histLen = 0, histPos = 0, count = 0;
    bool levelModel = false;
    double hopMs = 2.5, ear = 2, detOffset = 0, aStA = 0, aStR = 0, aLtA = 0, aLtR = 0;
    std::vector<float> mHist, tHist, mTonHist;    // histLen x nch rings
    std::vector<int64_t> posHist;
    std::vector<double> fwdW, bwdW;               // a (b - log10 dt) per lag
    std::vector<double> nTs, nPs;                 // smoothed specific loudness
    double stlT = 0, stlP = 0, ltlT = 0, ltlP = 0;
};

} // namespace maskcore
