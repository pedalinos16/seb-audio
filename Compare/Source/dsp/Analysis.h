#pragma once
#include "dsp/FFT.h"
#include <array>
#include <complex>
#include <memory>
#include <vector>

namespace compare {
// Analysis analysis. Frames are 100 ms long.
inline constexpr int kLineBands = 61;     // 1/6 octave, 20 Hz ... 20 kHz (level line, width)
inline constexpr int kPunchBands = 10;    // octaves 31.5 Hz ... 16 kHz (punch)
double lineBandFreq(int b);               // centre frequency
double punchBandFreq(int b);

struct AnalysisFrame {
    std::array<float, kLineBands> mid{}, side{};      // band energies of M = (L+R)/2 and S = (L-R)/2
    std::array<float, kPunchBands> crest{}, rms{};    // per octave band: envelope crest over the last 400 ms (max sub-block power / mean power, dB) and block RMS
};

// Streaming analyser: push stereo audio, collect frames.
class Analyzer {
public:
    void prepare(double sampleRate);
    void push(const float* L, const float* R, int n, std::vector<AnalysisFrame>& out);
    void reset();
private:
    double fs = 48000; int N = 4096, hop = 2048, blockLen = 4800;
    std::unique_ptr<peq::FFT> fft;
    std::vector<float> ringL, ringR, window; int ringPos = 0, sinceHop = 0;
    std::vector<int> binBand;                      // FFT bin -> line band (-1 = outside)
    std::vector<std::complex<double>> work;
    AnalysisFrame acc; int accFrames = 0, blockPos = 0;
    // punch filter bank (two TPT band-pass sections per octave), per-block peak / energy
    struct Bp { double g = 0, k = 1, s1[2]{}, s2[2]{}; };
    std::array<Bp, kPunchBands> bp; std::array<double, kPunchBands> pk{}, en{}, subEn{};
    std::array<int, kPunchBands> subLen{}, subPos{};
    std::array<std::array<double, 4>, kPunchBands> histPk{}, histEn{}; int histPos = 0;   // last 4 blocks (400 ms window)
    void stft();
};

struct Summary {
    std::array<double, kLineBands> rel{};      // band level relative to the total (dB)
    std::array<double, kLineBands> width{};    // side / (mid + side) energy, 0 = mono
    std::array<double, kPunchBands> crest{};   // mean crest (dB)
    std::array<bool, kPunchBands> crestValid{};
    int frames = 0;
};
Summary summarize(const AnalysisFrame* f, int n);
// accumulator for "integrated" mode (sums since reset)
struct SummaryAccum {
    std::array<double, kLineBands> mid{}, side{}; std::array<double, kPunchBands> crestSum{}, crestCount{}, rmsMax{}; int frames = 0;
    void add(const AnalysisFrame& f);
    Summary get() const;
};
// Level line ("EQ match": what to boost / cut on the original), smoothed over 1/3 octave; the inverse is "EQ difference".
std::array<double, kLineBands> levelLine(const Summary& original, const Summary& reference);
// Punch: original crest minus reference crest per band (positive = original punchier / less compressed)
std::array<double, kPunchBands> punchDiff(const Summary& original, const Summary& reference);
}
