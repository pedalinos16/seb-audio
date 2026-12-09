#pragma once
#include "dsp/CalmEngine.h"
#include "dsp/FFT.h"
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

namespace calmtest {
using namespace calm;
constexpr double kPi = std::numbers::pi;
struct St { std::vector<double> L, R; };
// most tests use the linear-phase STFT path (latency = FFT size); the minimum-phase default has its own tests
// tests use a strong setting (Depth 10): the calibrated depth law (Depth^2.19) gives ~2 dB on a strong resonance at Depth 5
inline CalmParams lin() { auto p = defaultParams(); p.phase = Phase::Linear; p.depth = 10; return p; }

inline St run(double fs, const CalmParams& p, St in, int block = 256, const St* sc = nullptr) {
    CalmEngine e; e.prepare(fs, block, 2); e.setParams(p);
    const int n = int(in.L.size());
    for (int s = 0; s < n; s += block) {
        const int m = std::min(block, n - s);
        double* ch[2] = {in.L.data() + s, in.R.data() + s};
        if (sc) { const double* q[2] = {sc->L.data() + s, sc->R.data() + s}; e.process(ch, 2, m, q, 2); } else e.process(ch, 2, m);
    }
    return in;
}

// pink noise via spectral shaping of white noise (1/sqrt(f) amplitude), normalised to rms
inline std::vector<double> pink(int n, double rms, unsigned seed = 3) {
    int N = 1; int order = 0; while (N < n) { N <<= 1; ++order; }
    std::mt19937 rng(seed); std::normal_distribution<double> g(0, 1);
    std::vector<std::complex<double>> X(static_cast<size_t>(N));
    for (auto& v : X) v = g(rng);
    peq::FFT f(order); f.forward(X.data());
    for (int k = 1; k < N; ++k) { const int kk = k <= N / 2 ? k : N - k; X[size_t(k)] /= std::sqrt(double(kk)); }
    X[0] = 0; f.inverse(X.data());
    std::vector<double> x(static_cast<size_t>(n)); double e = 0;
    for (int i = 0; i < n; ++i) { x[size_t(i)] = X[size_t(i)].real(); e += x[size_t(i)] * x[size_t(i)]; }
    const double k = rms / std::sqrt(e / n); for (auto& v : x) v *= k; return x;
}

inline std::vector<double> sine(double fs, double f, double a, int n) {
    std::vector<double> x(static_cast<size_t>(n)); for (int i = 0; i < n; ++i) x[size_t(i)] = a * std::sin(2 * kPi * f * i / fs); return x;
}
inline std::vector<double> add(std::vector<double> a, const std::vector<double>& b) { for (size_t i = 0; i < a.size(); ++i) a[i] += b[i]; return a; }

// 1/3-octave band levels (dB) of x[from..to) via an averaged periodogram
inline std::vector<double> thirdOctaves(const std::vector<double>& x, int from, int to, double fs, std::vector<double>* centres = nullptr) {
    const int N = 8192, order = 13; peq::FFT f(order);
    std::vector<double> P(N / 2 + 1, 0.0); int frames = 0;
    std::vector<std::complex<double>> b(N);
    for (int s = from; s + N <= to; s += N / 2) {
        for (int i = 0; i < N; ++i) b[size_t(i)] = x[size_t(s + i)] * (0.5 - 0.5 * std::cos(2 * kPi * i / N));
        f.forward(b.data()); for (int k = 0; k <= N / 2; ++k) P[size_t(k)] += std::norm(b[size_t(k)]); ++frames;
    }
    std::vector<double> out;
    for (double fc = 50; fc < 16000; fc *= std::pow(2.0, 1.0 / 3)) {
        const int k0 = int(fc * std::pow(2.0, -1.0 / 6) * N / fs), k1 = int(fc * std::pow(2.0, 1.0 / 6) * N / fs);
        double e = 0; for (int k = k0; k <= k1; ++k) e += P[size_t(k)];
        out.push_back(10 * std::log10(e / frames + 1e-30)); if (centres) centres->push_back(fc);
    }
    return out;
}
inline double maxAbsDiffDb(const std::vector<double>& a, const std::vector<double>& ref, int from, int to) {
    double m = 0, r = 0; for (int i = from; i < to; ++i) { m = std::max(m, std::abs(a[size_t(i)] - ref[size_t(i)])); r = std::max(r, std::abs(ref[size_t(i)])); }
    return 20 * std::log10(m / (r + 1e-30) + 1e-30);
}
inline double rmsDb(const std::vector<double>& x, int a, int b) { double e = 0; for (int i = a; i < b; ++i) e += x[size_t(i)] * x[size_t(i)]; return 10 * std::log10(e / std::max(1, b - a) + 1e-30); }
inline std::vector<double> delayed(const std::vector<double>& x, int d) { std::vector<double> y(x.size(), 0.0); for (size_t i = size_t(d); i < x.size(); ++i) y[i] = x[i - size_t(d)]; return y; }
inline double toneDb(const std::vector<double>& y, double f, double fs, int from, int to) {
    double s = 0, c = 0; for (int i = from; i < to; ++i) { s += y[size_t(i)] * std::sin(2 * kPi * f * i / fs); c += y[size_t(i)] * std::cos(2 * kPi * f * i / fs); }
    return 20 * std::log10(2 * std::sqrt(s * s + c * c) / (to - from) + 1e-30);
}
} // namespace calmtest
