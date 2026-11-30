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
// Plosive pop: a short burst of air pressure - fast rise, exponential decay, energy almost all below ~100 Hz.
// Returns the burst (unit peak) of the given length.
inline Vec plosive(double fs, double ms, unsigned seed) {
    std::mt19937 rng(seed); std::uniform_real_distribution<double> U(0, 1), N(-1, 1);
    const int n = std::max(8, int(ms * 1e-3 * fs)); Vec x(static_cast<size_t>(n));
    const double f0 = 25 + 45 * U(rng), rise = 0.002 + 0.004 * U(rng), tau = 0.25 * ms * 1e-3; double lp = 0, lp2 = 0;
    const double a = 1 - std::exp(-2 * kPi * 120 / fs);
    for (int i = 0; i < n; ++i) {
        const double t = i / fs, w = (1 - std::exp(-t / rise)) * std::exp(-t / tau) * (0.5 - 0.5 * std::cos(2 * kPi * (i + 0.5) / n * 0.5 + kPi));
        lp += a * (N(rng) - lp); lp2 += a * (lp - lp2);
        x[size_t(i)] = w * (std::sin(2 * kPi * f0 * t) + 2.0 * lp2);
    }
    double pk = 1e-12; for (auto v : x) pk = std::max(pk, std::abs(v));
    for (auto& v : x) v /= pk;
    return x;
}
// Breath: noise shaped like an in/out breath (band 300 Hz-5 kHz with a soft resonance near 1.5 kHz), smooth envelope.
// Unit RMS.
inline Vec breath(double fs, double ms, unsigned seed) {
    std::mt19937 rng(seed); std::uniform_real_distribution<double> N(-1, 1);
    const int n = std::max(16, int(ms * 1e-3 * fs)); Vec x(static_cast<size_t>(n));
    const double w0 = std::tan(kPi * 1500 / fs), k = 1 / 0.9; double s1 = 0, s2 = 0, hp = 0, lp = 0;
    const double a1 = 1 / (1 + w0 * (w0 + k)), a2 = w0 * a1, a3 = w0 * a2, aHp = std::exp(-2 * kPi * 300 / fs), aLp = 1 - std::exp(-2 * kPi * 5000 / fs);
    double prev = 0;
    for (int i = 0; i < n; ++i) {
        const double v = N(rng); hp = aHp * (hp + v - prev); prev = v; lp += aLp * (hp - lp);
        const double v3 = lp - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
        const double env = std::pow(std::sin(kPi * (i + 0.5) / n), 0.7);
        x[size_t(i)] = env * (0.6 * lp + 0.8 * k * v1);
    }
    double e = 0; for (auto q : x) e += q * q; const double r = std::sqrt(e / n) + 1e-12; for (auto& q : x) q /= r;
    return x;
}
// Sibilant: noise band 4.5-10 kHz with a fast attack, unit RMS.
inline Vec sibilant(double fs, double ms, unsigned seed) {
    std::mt19937 rng(seed); std::uniform_real_distribution<double> N(-1, 1);
    const int n = std::max(16, int(ms * 1e-3 * fs)); Vec x(static_cast<size_t>(n));
    const double aHp = std::exp(-2 * kPi * 4500 / fs), aLp = 1 - std::exp(-2 * kPi * 10000 / fs); double hp = 0, hp2 = 0, lp = 0, p1 = 0, p2 = 0;
    for (int i = 0; i < n; ++i) {
        const double v = N(rng); hp = aHp * (hp + v - p1); p1 = v; hp2 = aHp * (hp2 + hp - p2); p2 = hp; lp += aLp * (hp2 - lp);
        x[size_t(i)] = lp * std::min(1.0, std::min(i / (0.01 * fs), (n - i) / (0.02 * fs)));
    }
    double e = 0; for (auto q : x) e += q * q; const double r = std::sqrt(e / n) + 1e-12; for (auto& q : x) q /= r;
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
