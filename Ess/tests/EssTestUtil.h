#pragma once
#include "dsp/EssTuning.h"
#include "dsp/EssEngine.h"
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

namespace esstest {
using namespace ess;
constexpr double kPi = std::numbers::pi;

struct Stereo { std::vector<double> L, R; };
// calibrated gain law (EssTuning.h) for a steady tone `overDb` above the threshold (knee ignored: > 1 dB over)
// overshoot of a steady tone at `levelDb` over the user threshold `thrDb`, through the calibrated threshold law
inline double overDb(double levelDb, double thrDb) { return levelDb - effectiveThresholdDb(thrDb); }
inline double lawDb(double overDb, double rangeDb) {
    if (overDb <= 0) return 0.0;
    return std::min(rangeDb, rangeDb * kTune.rangeScale * (1.0 - std::exp(-overDb / kTune.satDb)));
}

inline Stereo run(double fs, const EssParams& p, Stereo in, int block = 256, const Stereo* sc = nullptr) {
    EssEngine e; e.prepare(fs, block, 2); e.setParams(p);
    const int n = int(in.L.size());
    for (int s = 0; s < n; s += block) {
        const int m = std::min(block, n - s);
        double* ch[2] = {in.L.data() + s, in.R.data() + s};
        if (sc) { const double* scp[2] = {sc->L.data() + s, sc->R.data() + s}; e.process(ch, 2, m, scp, 2); }
        else e.process(ch, 2, m);
    }
    return in;
}

inline std::vector<double> sine(double fs, double f, double amp, int n) {
    std::vector<double> x(static_cast<size_t>(n)); for (int i = 0; i < n; ++i) x[size_t(i)] = amp * std::sin(2 * kPi * f * i / fs); return x;
}

// band-limited noise (sum of random-phase sines would be slow; use filtered white noise via 4th-order band-pass)
inline std::vector<double> bandNoise(double fs, double f1, double f2, double rmsAmp, int n, unsigned seed = 1) {
    std::mt19937 rng(seed); std::normal_distribution<double> g(0.0, 1.0);
    Svf h1, h2, l1, l2; h1.set(f1, 0.5412, fs); h2.set(f1, 1.3066, fs); l1.set(f2, 0.5412, fs); l2.set(f2, 1.3066, fs);
    std::vector<double> x(static_cast<size_t>(n)); double e = 0;
    for (int i = 0; i < n; ++i) { double v = g(rng); v = l2.lp(l1.lp(h2.hp(h1.hp(v)))); x[size_t(i)] = v; e += v * v; }
    const double k = rmsAmp / std::sqrt(e / n + 1e-30); for (auto& v : x) v *= k; return x;
}

inline double rmsDb(const std::vector<double>& x, int a, int b) {
    double e = 0; for (int i = a; i < b; ++i) e += x[size_t(i)] * x[size_t(i)];
    return 10 * std::log10(e / std::max(1, b - a) + 1e-30);
}
inline double maxAbsDiffDb(const std::vector<double>& a, const std::vector<double>& b, int from = 0) {
    double m = 0, ref = 0;
    for (size_t i = size_t(from); i < a.size(); ++i) { m = std::max(m, std::abs(a[i] - b[i])); ref = std::max(ref, std::abs(b[i])); }
    return 20 * std::log10(m / (ref + 1e-30) + 1e-30);
}
inline std::vector<double> delayed(const std::vector<double>& x, int d) {
    std::vector<double> y(x.size(), 0.0); for (size_t i = size_t(d); i < x.size(); ++i) y[i] = x[i - size_t(d)]; return y;
}
} // namespace esstest
