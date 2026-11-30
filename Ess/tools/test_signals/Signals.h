#pragma once
// Synthetic test signals for Ess (also written to WAV by tools/test_signals/make_signals.py for listening).
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

namespace esssig {
constexpr double kPi = std::numbers::pi;

// Formant envelope (3 resonances, vowel /a/-like) times a -6 dB/oct source tilt.
inline double formantGain(double f) {
    auto res = [&](double fc, double bw, double g) { const double x = (f - fc) / (bw / 2); return g / std::sqrt(1 + x * x); };
    return (res(700, 130, 1.0) + res(1220, 170, 0.6) + res(2600, 250, 0.35) + 0.02) * (200.0 / std::max(f, 200.0));
}

// Voiced harmonic tone, f0 gliding between f0a..f0b; partial amplitudes from `gain(f)`.
template <typename G>
inline std::vector<double> voiced(double fs, int n, double f0a, double f0b, G gain, double peak) {
    std::vector<double> x(static_cast<size_t>(n), 0.0);
    double ph = 0;
    for (int i = 0; i < n; ++i) {
        const double t = double(i) / n;
        const double f0 = f0a + (f0b - f0a) * (0.5 - 0.5 * std::cos(2 * kPi * t));
        ph += 2 * kPi * f0 / fs;
        double v = 0;
        for (int h = 1; h * f0 < 0.45 * fs && h < 120; ++h) v += gain(h * f0) * std::sin(h * ph);
        x[size_t(i)] = v;
    }
    double m = 0; for (double v : x) m = std::max(m, std::abs(v));
    for (auto& v : x) v *= peak / m;
    return x;
}

inline std::vector<double> noiseBand(double fs, int n, double f1, double f2, double rms, unsigned seed) {
    // FFT-free: sum of many random-phase sines in [f1, f2] (exactly band-limited)
    std::mt19937 rng(seed); std::uniform_real_distribution<double> u(0, 2 * kPi);
    const int K = 400; std::vector<double> x(static_cast<size_t>(n), 0.0);
    for (int k = 0; k < K; ++k) {
        const double f = f1 + (f2 - f1) * (k + 0.5) / K, p = u(rng);
        for (int i = 0; i < n; ++i) x[size_t(i)] += std::sin(2 * kPi * f * i / fs + p);
    }
    double e = 0; for (double v : x) e += v * v;
    const double k = rms / std::sqrt(e / n); for (auto& v : x) v *= k;
    return x;
}

struct Segmented { std::vector<double> x; std::vector<int> isSib; }; // per-sample label: 1 sibilant, 0 voiced, -1 transition

// Alternating vowels (300 ms, f0 150..300 Hz) and 5-9 kHz noise bursts (150 ms), 10 ms raised-cosine edges.
inline Segmented vowelWithSibilants(double fs, int cycles = 6) {
    const int nv = int(0.3 * fs), ns = int(0.15 * fs), edge = int(0.01 * fs);
    Segmented s;
    for (int c = 0; c < cycles; ++c) {
        auto v = voiced(fs, nv, 150 + 25 * c, 220 + 15 * c, formantGain, 0.35);
        auto b = noiseBand(fs, ns, 5000, 9000, 0.08, unsigned(10 + c));
        auto app = [&](std::vector<double>& seg, int label) {
            for (int i = 0; i < int(seg.size()); ++i) {
                double w = 1;
                if (i < edge) w = 0.5 - 0.5 * std::cos(kPi * i / edge);
                if (i >= int(seg.size()) - edge) w = 0.5 - 0.5 * std::cos(kPi * (int(seg.size()) - 1 - i) / edge);
                s.x.push_back(seg[size_t(i)] * w);
                s.isSib.push_back(i < 2 * edge || i >= int(seg.size()) - 2 * edge ? -1 : label);
            }
        };
        app(v, 0); app(b, 1);
    }
    return s;
}

// Vowels alternating with S bursts (6-9 kHz, label 1) and SH bursts (2.5-4.5 kHz, label 2).
inline Segmented vowelWithSAndSH(double fs, int cycles = 4) {
    const int nv = int(0.25 * fs), ns = int(0.15 * fs), edge = int(0.01 * fs);
    Segmented s;
    auto app = [&](std::vector<double> seg, int label) {
        for (int i = 0; i < int(seg.size()); ++i) {
            double w = 1;
            if (i < edge) w = 0.5 - 0.5 * std::cos(kPi * i / edge);
            if (i >= int(seg.size()) - edge) w = 0.5 - 0.5 * std::cos(kPi * (int(seg.size()) - 1 - i) / edge);
            s.x.push_back(seg[size_t(i)] * w);
            s.isSib.push_back(i < 2 * edge || i >= int(seg.size()) - 2 * edge ? -1 : label);
        }
    };
    for (int c = 0; c < cycles; ++c) {
        app(voiced(fs, nv, 160 + 20 * c, 210 + 10 * c, formantGain, 0.35), 0);
        app(noiseBand(fs, ns, 6000, 9000, 0.08, unsigned(30 + c)), 1);
        app(voiced(fs, nv, 170 + 15 * c, 200 + 10 * c, formantGain, 0.35), 0);
        app(noiseBand(fs, ns, 2500, 4500, 0.08, unsigned(50 + c)), 2);
    }
    return s;
}

// Bright voiced tone: f0 200 Hz with strong partials at 6-8 kHz, no noise.
inline std::vector<double> brightVoiced(double fs, int n) {
    auto g = [](double f) { return (f >= 6000 && f <= 8000) ? 1.0 : 0.25 * (200.0 / f); };
    return voiced(fs, n, 190, 210, g, 0.5);
}
} // namespace esssig
