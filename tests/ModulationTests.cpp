#include "TestUtil.h"
#include <catch2/catch_test_macros.hpp>
#include <random>

using namespace peqtest;

TEST_CASE("Audio-rate modulation stays finite and bounded", "[mod]") {
    for (double fs : {44100.0, 96000.0}) {
        EqEngine e; e.prepare(fs, 256, 2);
        std::mt19937 rng(1); std::uniform_real_distribution<double> u(-1, 1);
        std::vector<double> L(256), R(256); double* ch[2] = {L.data(), R.data()};
        double peak = 0; long t = 0;
        for (int blk = 0; blk < 2000; ++blk) {
            for (int i = 0; i < kMaxBands; ++i) {
                BandParams p; p.type = BandType(i % 8); p.slopeDbPerOct = 12 + 12 * (i % 3);
                const double ph = 2 * std::numbers::pi * (t / fs) * (3.0 + i);
                p.freq = 20.0 * std::pow(1000.0, 0.5 + 0.5 * std::sin(ph));
                p.gainDb = 18.0 * std::sin(1.7 * ph); p.q = std::exp(2.0 * std::sin(0.7 * ph));
                p.enabled = i < 8; e.setBand(i, p);
            }
            for (int j = 0; j < 256; ++j) { L[j] = 0.1 * u(rng); R[j] = 0.1 * u(rng); }
            e.process(ch, 2, 256); t += 256;
            for (int j = 0; j < 256; ++j) {
                REQUIRE(std::isfinite(L[j])); REQUIRE(std::isfinite(R[j]));
                peak = std::max({peak, std::abs(L[j]), std::abs(R[j])});
            }
        }
        // 8 bands up to +18 dB each on -20 dBFS noise: bounded, no blow-up
        CHECK(peak < 1e4);
    }
}

TEST_CASE("Gain step does not click (smoothed)", "[mod]") {
    const double fs = 48000; EqEngine e; e.prepare(fs, 64, 1);
    BandParams p; p.type = BandType::Bell; p.freq = 1000; p.q = 1; p.gainDb = 0; e.setBand(0, p);
    std::vector<double> x(48000); double ph = 0; for (auto& v : x) { v = 0.5 * std::sin(ph); ph += 2 * std::numbers::pi * 1000 / fs; }
    for (int s = 0; s < 48000; s += 64) {
        if (s == 24000) { p.gainDb = 24; e.setBand(0, p); }
        double* c[1] = {x.data() + s}; e.process(c, 1, 64);
    }
    // second difference spike measure: click would create large 2nd-order differences
    double maxD2 = 0; for (int i = 2000; i < 47998; ++i) maxD2 = std::max(maxD2, std::abs(x[i + 1] - 2 * x[i] + x[i - 1]));
    const double sineD2 = 0.5 * std::pow(10.0, 24 / 20.0) * std::pow(2 * std::numbers::pi * 1000 / fs, 2);
    CHECK(maxD2 < 1.5 * sineD2);
}
