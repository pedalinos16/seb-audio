#pragma once
// Shared synthetic material and metrics for the Fix module tests (header-only, no JUCE).
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <random>
#include <vector>
#include "dsp/FFT.h"

namespace fixtest {
inline constexpr double kPi = std::numbers::pi;
using Vec = std::vector<double>;

inline Vec music(double fs, double sec, unsigned seed = 1) {   // chords with bass, slow swell, a little noise
    std::mt19937 rng(seed); std::uniform_real_distribution<double> U(-1, 1);
    const int n = int(sec * fs); Vec x(static_cast<size_t>(n));
    const double notes[] = { 110.0, 164.8, 220.0, 277.2, 329.6, 440.0, 659.3, 880.0, 1318.5 };
    for (int i = 0; i < n; ++i) {
        const double t = i / fs; double v = 0;
        for (int k = 0; k < 9; ++k) v += (0.12 / (1 + 0.3 * k)) * std::sin(2 * kPi * notes[k] * t * (1 + 0.002 * std::sin(2 * kPi * 0.3 * t)) + k);
        x[size_t(i)] = v * (0.6 + 0.4 * std::sin(2 * kPi * 0.25 * t)) + 0.004 * U(rng);
    }
    return x;
}
inline Vec voice(double fs, double sec, unsigned seed = 2) {   // formant voice with syllables and breathy noise
    std::mt19937 rng(seed); std::uniform_real_distribution<double> U(-1, 1);
    const int n = int(sec * fs); Vec x(static_cast<size_t>(n)); double ph = 0, y1[4] {}, y2[4] {};
    const double F[4] = { 650, 1100, 2700, 3500 }, G[4] = { 1, 0.5, 0.25, 0.1 };
    for (int i = 0; i < n; ++i) {
        const double t = i / fs, f0 = 170 * (1 + 0.06 * std::sin(2 * kPi * 0.7 * t));
        ph += 2 * kPi * f0 / fs; const double src = 0.3 * std::tanh(4 * std::sin(ph));
        double v = 0;
        for (int k = 0; k < 4; ++k) { const double r = 0.97, c = 2 * r * std::cos(2 * kPi * F[k] / fs); const double y = src + c * y1[k] - r * r * y2[k]; y2[k] = y1[k]; y1[k] = y; v += G[k] * y; }
        const double env = std::pow(std::max(0.0, std::sin(2 * kPi * 2.0 * t)), 0.6);
        x[size_t(i)] = 0.03 * v * env + 0.001 * U(rng);
    }
    return x;
}
inline double energy(const Vec& x, size_t a = 0, size_t b = 0) { if (!b) b = x.size(); double e = 0; for (size_t i = a; i < b; ++i) e += x[i] * x[i]; return e; }
inline double siSdr(const Vec& est, const Vec& ref, size_t a, size_t b) {
    double dot = 0, rr = 0; for (size_t i = a; i < b; ++i) { dot += est[i] * ref[i]; rr += ref[i] * ref[i]; }
    const double s = dot / (rr + 1e-30); double num = 0, den = 0;
    for (size_t i = a; i < b; ++i) { const double t = s * ref[i]; num += t * t; den += (est[i] - t) * (est[i] - t); }
    return 10 * std::log10((num + 1e-30) / (den + 1e-30));
}
// Welch power spectrum (Hann, 50 % overlap), bins of fs / N
inline Vec welch(const Vec& x, size_t a, size_t b, int order) {
    const int N = 1 << order; peq::FFT fft(order); std::vector<std::complex<double>> buf(static_cast<size_t>(N)); Vec p(static_cast<size_t>(N / 2 + 1), 0.0); int frames = 0;
    for (size_t s = a; s + size_t(N) <= b; s += size_t(N / 2), ++frames) {
        for (int i = 0; i < N; ++i) buf[size_t(i)] = x[s + size_t(i)] * (0.5 - 0.5 * std::cos(2 * kPi * (i + 0.5) / N));
        fft.forward(buf.data());
        for (int k = 0; k <= N / 2; ++k) p[size_t(k)] += std::norm(buf[size_t(k)]);
    }
    for (auto& v : p) v /= std::max(1, frames);
    return p;
}
} // namespace fixtest
