#include "TestUtil.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdio>

using namespace peqtest;

static BandParams band(BandType t, double f, double g, double q, int slope = 12) {
    BandParams p; p.type = t; p.freq = f; p.gainDb = g; p.q = q; p.slopeDbPerOct = slope; return p;
}

TEST_CASE("Acceptance: +12 dB bell @ 15 kHz Q=1, 44.1 kHz", "[match]") {
    double wf = 0; const double e = maxMagErrorDb(44100, {band(BandType::Bell, 15000, 12, 1)}, &wf);
    std::printf("bell 15k: max err %.4f dB @ %.0f Hz\n", e, wf);
    REQUIRE(e <= 0.1);
}

TEST_CASE("Zero-latency magnitude matches analog prototype <= 0.1 dB", "[match]") {
    const double fs = GENERATE(44100.0, 48000.0, 96000.0);
    struct C { BandType t; double f, g, q; int slope; };
    std::vector<C> cases;
    for (double f : {40.0, 1000.0, 10000.0, 16000.0, 19000.0})
        for (double g : {-24.0, 12.0}) {
            cases.push_back({BandType::Bell, f, g, 0.7, 12});
            cases.push_back({BandType::Bell, f, g, 6.0, 12});
            for (int s : {6, 12, 24}) {
                cases.push_back({BandType::LowShelf, f, g, 0.7, s});
                cases.push_back({BandType::HighShelf, f, g, 0.7, s});
                cases.push_back({BandType::TiltShelf, f, g, 0.7, s});
            }
        }
    for (double f : {30.0, 1000.0, 15000.0})
        for (int s : {6, 12, 18, 24, 36, 48, 72, 96}) {
            cases.push_back({BandType::LowCut, f, 0, 0.7071, s});
            cases.push_back({BandType::HighCut, f, 0, 0.7071, s});
        }
    for (double f : {100.0, 5000.0, 15000.0}) {
        cases.push_back({BandType::Notch, f, 0, 2.0, 12});
        cases.push_back({BandType::BandPass, f, 0, 1.0, 12});
    }
    double worstAll = 0;
    for (auto& c : cases) {
        double wf = 0;
        const double e = maxMagErrorDb(fs, {band(c.t, c.f, c.g, c.q, c.slope)}, &wf);
        worstAll = std::max(worstAll, e);
        if (e > 0.1) std::printf("FAIL fs=%g type=%d f0=%g g=%g q=%g slope=%d err=%.3f dB @ %.0f Hz\n",
                                 fs, (int)c.t, c.f, c.g, c.q, c.slope, e, wf);
        CHECK(e <= 0.1);
    }
    std::printf("fs=%g: %zu cases, worst %.4f dB\n", fs, cases.size(), worstAll);
}
