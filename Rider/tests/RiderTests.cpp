#include "dsp/RiderEngine.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>

using namespace rider;
namespace {
constexpr double kPi = std::numbers::pi;
constexpr double fs = 48000;
struct St { std::vector<double> L, R; };
struct Out { St y; std::vector<float> ride; };
Out run(const RiderParams& p, St in, const St* sc = nullptr, int block = 256) {
    RiderEngine e; e.prepare(fs, block, 2); e.setParams(p);
    Out o; const int n = int(in.L.size()); int read = 0;
    for (int s = 0; s < n; s += block) {
        const int m = std::min(block, n - s); double* ch[2] = {in.L.data() + s, in.R.data() + s};
        if (sc) { const double* q[2] = {sc->L.data() + s, sc->R.data() + s}; e.process(ch, 2, m, q, 2); } else e.process(ch, 2, m);
        for (const int w = e.histWrite.load(); read < w; ++read) o.ride.push_back(e.hist[size_t(read % RiderEngine::kHist)].ride);
    }
    o.y = in; return o;
}
// "vocal-like" test signal: band-limited noise (200 Hz-4 kHz harmonics) at a given K-weighted level per segment
std::vector<double> voice(int n, unsigned seed = 1) {
    std::mt19937 r(seed); std::normal_distribution<double> g(0, 1);
    std::vector<double> x(static_cast<size_t>(n)); double ph = 0, lp = 0, hp = 0;
    for (int i = 0; i < n; ++i) {
        ph += 2 * kPi * (180 + 20 * std::sin(i * 2e-5)) / fs;
        double v = 0; for (int h = 1; h <= 12; ++h) v += std::sin(h * ph) / h;
        lp += 0.3 * (g(r) - lp); hp = lp - hp * 0.0;
        x[size_t(i)] = v + 0.3 * lp;
    }
    return x;
}
double kLevel(const std::vector<double>& x, int a, int b) {   // K-weighted level (LUFS-like, mono counted on both channels)
    KWeight k; k.prepare(fs); double s = 0;
    for (int i = 0; i < b; ++i) { const double y = k.run(x[size_t(i)]); if (i >= a) s += y * y; }
    return -0.691 + 10 * std::log10(2 * s / (b - a));
}
std::vector<double> atLevel(std::vector<double> x, double db) {
    const double l = kLevel(x, int(x.size()) / 4, int(x.size())); const double g = std::pow(10.0, (db - l) / 20);
    for (auto& v : x) v *= g; return x;
}
} // namespace

TEST_CASE("R1/R2 rides a steady vocal to the target, within the range", "[target][range]") {
    const int n = int(fs * 8);
    for (double in : {-30.0, -24.0, -18.0, -12.0, -40.0}) {
        RiderParams p; p.targetDb = -21; p.rangeMinDb = -12; p.rangeMaxDb = 12;
        if (in < -38) p.vocalSensDb = 12;   // -40 is below the default detector (target - 18 dB)
        const auto x = atLevel(voice(n), in);
        const auto o = run(p, St{x, x});
        const double outL = kLevel(o.y.L, n - int(fs * 2), n);
        const double expect = std::clamp(-21.0, in - 12, in + 12);
        std::printf("input %.0f LUFS -> output %.2f (expected %.2f), ride %.2f dB\n", in, outL, expect, o.ride.back());
        CHECK(std::abs(outL - expect) < 0.5);
        CHECK(o.ride.back() <= 12.0 + 1e-6); CHECK(o.ride.back() >= -12.0 - 1e-6);
    }
}

TEST_CASE("R3 pauses and noise floor are not ridden up", "[detect]") {
    const int n = int(fs * 10), half = n / 2;
    auto x = atLevel(voice(n), -27);
    std::mt19937 r(4); std::normal_distribution<double> g(0, 1);
    for (int i = half; i < n; ++i) x[size_t(i)] = std::pow(10.0, -60.0 / 20) * g(r);   // vocal stops: -60 dB noise floor
    RiderParams p; p.targetDb = -21; p.rangeMinDb = -12; p.rangeMaxDb = 12;
    const auto o = run(p, St{x, x});
    const float atStop = o.ride[size_t(half / 480 - 10)], end = o.ride.back();
    std::printf("ride during vocal %.2f dB, 5 s into the noise floor %.2f dB\n", atStop, end);
    CHECK(std::abs(end - atStop) < 0.5);
}

TEST_CASE("R4 Fast reacts faster than Slow", "[speed]") {
    const int n = int(fs * 6), step = int(fs * 3);
    auto x = voice(n); const auto lo = atLevel(x, -27); const auto hi = atLevel(x, -15);
    std::vector<double> y(static_cast<size_t>(n)); for (int i = 0; i < n; ++i) y[size_t(i)] = i < step ? lo[size_t(i)] : hi[size_t(i)];
    double t63[2];
    for (int f = 0; f < 2; ++f) {
        RiderParams p; p.fast = f == 1; p.rangeMinDb = -12; p.rangeMaxDb = 12;
        const auto o = run(p, St{y, y});
        const double g0 = o.ride[size_t(step / 480 - 2)], g1 = o.ride.back();
        t63[f] = -1; for (size_t k = size_t(step / 480); k < o.ride.size(); ++k) if (o.ride[k] <= g0 + 0.632 * (g1 - g0)) { t63[f] = double(k - size_t(step / 480)) * 10; break; }
        std::printf("%s: ride %.2f -> %.2f dB, 63 %% after %.0f ms\n", f ? "Fast" : "Slow", g0, g1, t63[f]);
    }
    CHECK(t63[1] > 0); CHECK(t63[0] > 2 * t63[1]);
}

TEST_CASE("R5 music side chain shifts the target", "[music]") {
    const int n = int(fs * 30), step = int(fs * 20);
    const auto v = atLevel(voice(n), -24);
    std::mt19937 r(7); std::normal_distribution<double> g(0, 1);
    std::vector<double> m(static_cast<size_t>(n)); for (int i = 0; i < n; ++i) m[size_t(i)] = (i < step ? 0.05 : 0.1) * g(r);   // music +6 dB at 20 s
    for (double sens : {-12.0, 0.0, 12.0}) {
        RiderParams p; p.targetDb = -21; p.musicSensDb = sens; p.rangeMinDb = -12; p.rangeMaxDb = 12;
        St sc{m, m};
        const auto o = run(p, St{v, v}, &sc);
        const double before = kLevel(o.y.L, step - int(fs * 3), step), after = kLevel(o.y.L, step + int(fs * 3), step + int(fs * 5));
        std::printf("music sens %+.0f: vocal before %.2f, 3-5 s after music +6 dB %.2f (shift %.2f, expected %.2f)\n", sens, before, after, after - before, 6.0 * (sens + 12) / 24);
        const double want = 6.0 * (sens + 12) / 24;   // the song average (30 s) slowly follows, so a bit less is expected
        if (want < 0.1) CHECK(std::abs(after - before) < 0.3);
        else { CHECK(after - before >= 0.65 * want); CHECK(after - before <= 1.05 * want); }
        CHECK(std::abs(before + 21.0) < 0.3);
    }
}

TEST_CASE("R6 Read mode follows the fader; touch overrides", "[automation]") {
    const int n = int(fs * 2); const auto x = atLevel(voice(n), -30);
    RiderParams p; p.mode = AutoMode::Read; p.faderDb = -4.5;
    const auto o = run(p, St{x, x});
    double m = 0; for (int i = 0; i < n; ++i) m = std::max(m, std::abs(o.y.L[size_t(i)] - x[size_t(i)] * std::pow(10.0, -4.5 / 20)));
    RiderParams t; t.touch = true; t.faderDb = 3; const auto o2 = run(t, St{x, x});
    std::printf("read mode -4.5 dB: max deviation %.2e; touch: ride %.2f dB\n", m, o2.ride.back());
    CHECK(m < 1e-9); CHECK(std::abs(o2.ride.back() - 3.0) < 1e-6);
}

TEST_CASE("R7 smooth, transparent, latency", "[smooth][latency]") {
    const int n = int(fs * 6);
    auto x = voice(n); const auto a = atLevel(x, -36), b = atLevel(x, -10);
    std::vector<double> y(static_cast<size_t>(n)); for (int i = 0; i < n; ++i) y[size_t(i)] = ((i / int(fs)) % 2 ? b : a)[size_t(i)];   // 26 dB jumps every second
    RiderParams p; p.fast = true; p.rangeMinDb = -24; p.rangeMaxDb = 24;
    const auto o = run(p, St{y, y});
    double maxRate = 0; for (size_t k = 1; k < o.ride.size(); ++k) maxRate = std::max(maxRate, double(std::abs(o.ride[k] - o.ride[k - 1])) * 100.0);
    std::printf("max ride speed %.1f dB/s (limit %.0f)\n", maxRate, kSpeeds[1].maxRateDbPerS);
    CHECK(maxRate <= kSpeeds[1].maxRateDbPerS + 1);
    for (double la : {0.0, 20.0}) {
        RiderParams q; q.mode = AutoMode::Read; q.faderDb = 0; q.lookaheadMs = la;
        RiderEngine e; e.prepare(fs, 256, 2); const int lat = e.latencyFor(q);
        std::vector<double> imp(static_cast<size_t>(4000), 0.0); imp[1000] = 0.5;
        const auto r = run(q, St{imp, imp});
        int pk = 0; for (int i = 0; i < 4000; ++i) if (std::abs(r.y.L[size_t(i)]) > std::abs(r.y.L[size_t(pk)])) pk = i;
        std::printf("lookahead %.0f ms: latency %d, impulse at +%d, value %.6f\n", la, lat, pk - 1000, r.y.L[size_t(pk)]);
        CHECK(pk - 1000 == lat); CHECK(r.y.L[size_t(pk)] == 0.5);
    }
}
