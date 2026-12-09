#include "EssTestUtil.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <cstdio>

using namespace esstest;

namespace {
EssParams allround() { EssParams p; p.mode = DetectMode::Allround; p.thresholdDb = -20; p.rangeDb = 12; p.hpHz = 4000; p.lpHz = 20000; p.lookaheadMs = 2; return p; }
}

TEST_CASE("T1 below threshold: output equals delayed input", "[allround]") {
    const double fs = 48000; auto p = allround(); p.thresholdDb = 0;
    Stereo in{ bandNoise(fs, 5000, 9000, 0.02, 48000), bandNoise(fs, 5000, 9000, 0.02, 48000, 2) };
    const auto out = run(fs, p, in);
    EssEngine probe; probe.prepare(fs, 256, 2); const int la = probe.latencyFor(p);
    CHECK(la == 720);   // lookahead on: constant 15 ms latency
    const double err = maxAbsDiffDb(out.L, delayed(in.L, la), 2000);
    std::printf("T1 null: %.1f dB\n", err);
    CHECK(err < -120.0);
}

TEST_CASE("T2/T3 steady HF tone: reduction follows the calibrated law (fraction of Range, saturating)", "[allround]") {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        auto p = allround();
        for (double amp : {0.5, 0.2, 0.05}) {
            // 0.5 -> -6 dBFS -> overshoot 14 dB; 0.2 -> -14 dBFS -> 6 dB; 0.05 -> -26 -> 0
            const double expect = lawDb(overDb(20 * std::log10(amp), -20.0), 12.0);
            const int n = int(fs);
            Stereo in{ sine(fs, 7000, amp, n), sine(fs, 7000, amp, n) };
            const auto out = run(fs, p, in);
            const double red = rmsDb(in.L, n / 2, n - 200) - rmsDb(out.L, n / 2, n - 200);
            std::printf("fs %g amp %.2f: reduction %.2f dB (expect %.1f)\n", fs, amp, red, expect);
            CHECK(red == Catch::Approx(expect).margin(0.5));
            CHECK(red <= p.rangeDb + 0.05);
        }
    }
}

TEST_CASE("T4 detection band selectivity", "[allround]") {
    const double fs = 48000; auto p = allround(); const int n = 48000;
    Stereo in{ sine(fs, 500, 1.0, n), sine(fs, 500, 1.0, n) };
    const auto out = run(fs, p, in);
    const double red = rmsDb(in.L, n / 2, n - 200) - rmsDb(out.L, n / 2, n - 200);
    CHECK(std::abs(red) < 0.1);
}

TEST_CASE("T5 lookahead: reduction starts before onset; none with lookahead 0", "[allround]") {
    const double fs = 48000; const int n = 24000, onset = 12000;
    auto burst = bandNoise(fs, 5000, 9000, 0.3, n);
    for (int i = 0; i < onset; ++i) burst[size_t(i)] = 0;
    // constant low tone everywhere so we can measure gain before the onset
    auto tone = sine(fs, 300, 0.1, n);
    std::vector<double> x(static_cast<size_t>(n)); for (int i = 0; i < n; ++i) x[size_t(i)] = tone[size_t(i)] + burst[size_t(i)];
    for (double la : {5.0, 0.0}) {
        auto p = allround(); p.lookaheadMs = la; p.rangeDb = 20;
        EssEngine probe; probe.prepare(fs, 256, 2); const int lat = probe.latencyFor(p);
        const auto out = run(fs, p, Stereo{x, x});
        // output is delayed by lat: input sample i appears at i+lat
        double preGainDb = 0;   // gain on the tone in the 2 ms right before onset (output time)
        double eIn = 0, eOut = 0;
        for (int i = onset - int(0.002 * fs); i < onset; ++i) { eIn += x[size_t(i)] * x[size_t(i)]; eOut += out.L[size_t(i + lat)] * out.L[size_t(i + lat)]; }
        preGainDb = 10 * std::log10(eOut / eIn);
        double maxDiffBefore = 0;
        for (int i = 0; i < onset; ++i) maxDiffBefore = std::max(maxDiffBefore, std::abs(out.L[size_t(i + lat)] - x[size_t(i)]));
        std::printf("lookahead %.0f ms: gain in 2 ms before onset %.2f dB, max diff before onset %.2e\n", la, preGainDb, maxDiffBefore);
        if (la > 0) CHECK(preGainDb < -1.0);
        else CHECK(maxDiffBefore < 1e-12);
    }
}

TEST_CASE("T6 lookahead off: zero latency, still de-esses", "[allround][latency]") {
    const double fs = 48000; auto p = allround(); p.lookaheadOn = false; p.processing = Processing::Split; p.oversampling = 2;
    EssEngine e; e.prepare(fs, 256, 2); CHECK(e.latencyFor(p) == 0);
    const int n = 48000; Stereo in{ sine(fs, 7000, 0.5, n), sine(fs, 7000, 0.5, n) };
    const auto out = run(fs, p, in);
    const double red = rmsDb(in.L, n / 2, n - 200) - rmsDb(out.L, n / 2, n - 200);
    CHECK(red == Catch::Approx(lawDb(overDb(-6.0, -20.0), 12.0)).margin(0.5));
}

TEST_CASE("Threshold -inf: everything in band is reduced (law, never above Range)", "[allround]") {
    EssParams p; p.mode = DetectMode::Allround; p.thresholdDb = -80; p.rangeDb = 6;
    const double fs = 48000; const int n = 48000; Stereo in{ sine(fs, 7000, 0.001, n), sine(fs, 7000, 0.001, n) };
    const auto out = run(fs, p, in);
    CHECK(rmsDb(in.L, n / 2, n - 1000) - rmsDb(out.L, n / 2, n - 1000) == Catch::Approx(lawDb(200.0, 6.0)).margin(0.3));   // -inf threshold: saturated, capped at Range
}

TEST_CASE("T15 automation: finite, no clicks", "[allround][mod]") {
    const double fs = 48000; const int n = 96000; auto p = allround();
    EssEngine e; e.prepare(fs, 128, 2);
    auto x = bandNoise(fs, 3000, 12000, 0.2, n); auto L = x, R = x;
    for (int s = 0; s < n; s += 128) {
        p.thresholdDb = -30 + 20 * std::sin(s * 0.001); p.rangeDb = 12 + 10 * std::sin(s * 0.0007); p.hpHz = 5000 + 2000 * std::sin(s * 0.0003);
        e.setParams(p); double* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, 128);
    }
    for (double v : L) REQUIRE(std::isfinite(v));
    for (double v : L) REQUIRE(std::abs(v) < 2.0);
}
