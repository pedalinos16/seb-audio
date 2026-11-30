#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdio>
#include "CrackleEngine.h"
#include "TestSignals.h"
using namespace fixcrackle;
using namespace fixtest;

namespace {
constexpr double fs = 48000;
// ~rate events / s, 1-8 samples each, peak level lo..lo+20 dBFS; returns the crackle alone in d
Vec crackle(const Vec& clean, double rate, double lo, Vec& d, unsigned seed) {
    std::mt19937 rng(seed); std::uniform_real_distribution<double> U(0, 1);
    Vec x(clean); d.assign(x.size(), 0.0);
    for (size_t pos = 2400; pos + 20 < x.size(); pos += size_t(fs / rate * (0.3 + 1.4 * U(rng)))) {
        const int len = 1 + int(U(rng) * 7); const double amp = std::pow(10.0, (lo + 20 * U(rng)) / 20) * (U(rng) < 0.5 ? -1 : 1);
        for (int i = 0; i < len; ++i) { const double v = amp * std::exp(-2.0 * i / len) * (i == 0 ? 1 : (2 * U(rng) - 1)); x[pos + size_t(i)] += v; d[pos + size_t(i)] += v; }
    }
    return x;
}
Vec run(CrackleEngine& e, const Vec& x) {   // latency-compensated
    const size_t L = size_t(e.latencySamples()); Vec buf(x); buf.resize(x.size() + L, 0.0);
    for (size_t s = 0; s < buf.size(); s += 512) { double* ch[1] = { buf.data() + s }; e.process(ch, 1, int(std::min<size_t>(512, buf.size() - s))); }
    return Vec(buf.begin() + long(L), buf.begin() + long(L + x.size()));
}
}

TEST_CASE("K1: dense crackle removed (SI-SDR >= +10 dB), crackle-only output holds < 1 % of the clean signal", "[crackle]") {
    const auto clean = music(fs, 8);
    for (double lo : { -40.0, -32.0 }) {
        Vec d; const auto x = crackle(clean, 300, lo, d, 5);
        CrackleEngine e; e.prepare(fs, 512, 1); e.setParams(Params {}); e.reset();
        const auto y = run(e, x); const size_t a = 4800, b = x.size() - 4800;
        double extra = 0;   // removed away from the crackle events (+-4 samples): that can only be signal
        for (size_t i = a; i < b; ++i) { bool near = false; for (size_t j = i - 4; j <= i + 4; ++j) near |= d[j] != 0; if (!near) extra += (x[i] - y[i]) * (x[i] - y[i]); }
        const double s0 = siSdr(x, clean, a, b), s1 = siSdr(y, clean, a, b), share = extra / energy(clean, a, b);
        std::printf("K1 crackle %.0f..%.0f dBFS, 300 / s: %d repairs, SI-SDR %.1f -> %.1f dB (+%.1f), removed away from the crackle %.3f %% of the clean energy\n",
                    lo, lo + 20, e.totalRepairs(), s0, s1, s1 - s0, 100 * share);
        CHECK(s1 - s0 >= 10.0); CHECK(share < 0.01);
    }
}

TEST_CASE("K1: clean music and speech pass untouched", "[crackle]") {
    for (int k = 0; k < 2; ++k) {
        auto clean = k == 0 ? music(fs, 6) : voice(fs, 6); if (k == 1) { double pk = 1e-12; for (auto v : clean) pk = std::max(pk, std::abs(v)); for (auto& v : clean) v *= 0.5 / pk; }
        CrackleEngine e; e.prepare(fs, 512, 1); e.setParams(Params {}); e.reset();
        const auto y = run(e, clean); double diff = 0; for (size_t i = 0; i < y.size(); ++i) diff += (y[i] - clean[i]) * (y[i] - clean[i]);
        std::printf("clean %s: %d repairs, change %.1f dB below the signal\n", k == 0 ? "music" : "speech", e.totalRepairs(), 10 * std::log10(energy(clean) / (diff + 1e-30)));
        CHECK(10 * std::log10(energy(clean) / (diff + 1e-30)) > 40.0);
    }
}

TEST_CASE("K2: quality, constant latency, crackle only, bypass, CPU", "[crackle]") {
    const auto clean = music(fs, 6); Vec d; const auto x = crackle(clean, 300, -32, d, 9);
    double gain[3] {}; int lat[3] {};
    for (int q = 0; q < 3; ++q) {
        CrackleEngine e; e.prepare(fs, 512, 1); Params p; p.quality = Quality(q); e.setParams(p); e.reset(); lat[q] = e.latencySamples();
        const auto y = run(e, x); gain[q] = siSdr(y, clean, 4800, x.size() - 4800) - siSdr(x, clean, 4800, x.size() - 4800);
    }
    std::printf("K2 quality low / medium / high: +%.1f / +%.1f / +%.1f dB, latency %d samples (%.0f ms) in all\n", gain[0], gain[1], gain[2], lat[0], 1000.0 * lat[0] / fs);
    CHECK(gain[1] > gain[0]); CHECK(gain[2] >= gain[1] - 0.5); CHECK(lat[0] == lat[1]); CHECK(lat[1] == lat[2]);
    CrackleEngine e; e.prepare(fs, 512, 2);
    Params p; p.deltaOnly = true; e.setParams(p); e.reset(); const auto dl = run(e, x);
    p.deltaOnly = false; e.setParams(p); e.reset(); const auto y = run(e, x);
    double err = 0; for (size_t i = 0; i < x.size(); ++i) err += std::pow(dl[i] + y[i] - x[i], 2); CHECK(err < 1e-20);
    p.bypass = true; e.setParams(p); e.reset(); const auto bp = run(e, x); double be = 0; for (size_t i = 0; i < x.size(); ++i) be = std::max(be, std::abs(bp[i] - x[i])); CHECK(be == 0.0);
    CrackleEngine c; c.prepare(fs, 512, 2); Params h; h.quality = Quality::High; c.setParams(h); c.reset(); Vec A(x), B(x);
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t k = 0; k + 512 <= A.size(); k += 512) { double* ch[2] = { A.data() + k, B.data() + k }; c.process(ch, 2, 512); }
    const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 6.0;
    std::printf("K2: CPU stereo, high quality %.1f %% of one core\n", 100 * cpu); CHECK(cpu < 0.25);
}
