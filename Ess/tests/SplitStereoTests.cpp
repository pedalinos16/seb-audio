#include "EssTestUtil.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <cstdio>

using namespace esstest;

namespace {
EssParams base() { EssParams p; p.mode = DetectMode::Allround; p.thresholdDb = -20; p.rangeDb = 12; p.hpHz = 5000; p.lpHz = 20000; p.lookaheadMs = 2; return p; }
int latencyOf(double fs, const EssParams& p) { EssEngine e; e.prepare(fs, 256, 2); return e.latencyFor(p); }
std::vector<double> mix(const std::vector<double>& a, const std::vector<double>& b) { auto y = a; for (size_t i = 0; i < y.size(); ++i) y[i] += b[i]; return y; }
}

TEST_CASE("T7 split band at 0 dB reduction nulls against the delayed input", "[split]") {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        auto p = base(); p.processing = Processing::Split; p.thresholdDb = 0;   // never triggers
        const int n = int(fs);
        auto x = mix(bandNoise(fs, 100, 15000, 0.2, n), sine(fs, 440, 0.3, n));
        const auto out = run(fs, p, Stereo{x, x});
        const int lat = latencyOf(fs, p);
        const double err = maxAbsDiffDb(out.L, delayed(x, lat), 4000);
        std::printf("split null fs %g: latency %d, residual %.1f dB\n", fs, lat, err);
        CHECK(err < -100.0);
    }
}

TEST_CASE("T8 split band only reduces inside the band", "[split]") {
    const double fs = 48000; const int n = 48000;
    auto p = base(); p.processing = Processing::Split; p.hpHz = 5000;
    auto low = sine(fs, 400, 0.3, n), hi = sine(fs, 8000, 0.5, n);
    const auto out = run(fs, p, Stereo{mix(low, hi), mix(low, hi)});
    const int lat = latencyOf(fs, p);
    // measure each component by correlation with the delayed tones
    auto amp = [&](const std::vector<double>& y, double f) {
        double s = 0, c = 0; for (int i = n / 2; i < n; ++i) { s += y[size_t(i)] * std::sin(2 * kPi * f * (i - lat) / fs); c += y[size_t(i)] * std::cos(2 * kPi * f * (i - lat) / fs); }
        return 2 * std::sqrt(s * s + c * c) / (n / 2);
    };
    const double lowDb = 20 * std::log10(amp(out.L, 400) / 0.3), hiDb = 20 * std::log10(amp(out.L, 8000) / 0.5);
    std::printf("split: 400 Hz %.3f dB, 8 kHz %.2f dB\n", lowDb, hiDb);
    CHECK(std::abs(lowDb) < 0.1);
    CHECK(hiDb < -0.8 * lawDb(overDb(-6.0, -20.0), 12.0));
}

TEST_CASE("T6/T9 latency per lookahead/oversampling and OS keeps the null", "[os][latency]") {
    const double fs = 48000; const int n = 48000;
    auto x = bandNoise(fs, 100, 18000, 0.2, n);
    for (int os = 0; os < 3; ++os)
        for (auto proc : {Processing::Wide, Processing::Split}) {
            auto p = base(); p.oversampling = os; p.processing = proc; p.thresholdDb = 0;
            const int lat = latencyOf(fs, p);
            const auto out = run(fs, p, Stereo{x, x});
            const double err = maxAbsDiffDb(out.L, delayed(x, lat), 4000);
            std::printf("os %dx %s: latency %d samples (%.2f ms), null %.1f dB\n", 1 << os, proc == Processing::Split ? "split" : "wide", lat, 1000.0 * lat / fs, err);
            CHECK(err < (os == 0 ? -100.0 : -70.0));
        }
    EssParams z = base(); z.lookaheadOn = false; CHECK(latencyOf(fs, z) == 0);
    EssParams k = base(); k.lookaheadMs = 3; const int l3 = latencyOf(fs, k); k.lookaheadMs = 12; CHECK(latencyOf(fs, k) == l3); // constant latency
}

TEST_CASE("OS: reduction still works and stays bounded", "[os]") {
    const double fs = 48000; const int n = 48000;
    for (int os = 1; os < 3; ++os) {
        auto p = base(); p.oversampling = os;
        Stereo in{ sine(fs, 7000, 0.5, n), sine(fs, 7000, 0.5, n) };
        const auto out = run(fs, p, in);
        const double red = rmsDb(in.L, n / 2, n - 400) - rmsDb(out.L, n / 2, n - 400);
        CHECK(red == Catch::Approx(lawDb(overDb(-6.0, -20.0), 12.0)).margin(0.5));
    }
}

TEST_CASE("T10 stereo link 100% vs 0%", "[stereo]") {
    const double fs = 48000; const int n = 48000;
    auto sib = sine(fs, 7000, 0.5, n), quiet = sine(fs, 1000, 0.2, n);
    for (double link : {1.0, 0.0}) {
        auto p = base(); p.stereoLink = link;
        Stereo in{ mix(sib, quiet), quiet };
        const auto out = run(fs, p, in);
        const double rL = rmsDb(in.L, n / 2, n - 400) - rmsDb(out.L, n / 2, n - 400);
        const double rR = rmsDb(in.R, n / 2, n - 400) - rmsDb(out.R, n / 2, n - 400);
        std::printf("link %.0f%%: L reduced %.2f dB, R reduced %.2f dB\n", link * 100, rL, rR);
        CHECK(rL > 3.0);
        if (link > 0.5) CHECK(rR > 6.0); else CHECK(std::abs(rR) < 0.1);
    }
}

TEST_CASE("T11 Mid-only / Side-only processing", "[stereo]") {
    const double fs = 48000; const int n = 48000;
    auto s = sine(fs, 7000, 0.4, n); auto neg = s; for (auto& v : neg) v = -v;
    // side-only sibilant: L = s, R = -s
    for (auto mode : {StereoMode::Mid, StereoMode::Side}) {
        auto p = base(); p.stereoMode = mode;
        const auto outSide = run(fs, p, Stereo{s, neg});
        const auto outMid = run(fs, p, Stereo{s, s});
        const double rSide = rmsDb(s, n / 2, n - 400) - rmsDb(outSide.L, n / 2, n - 400);
        const double rMid = rmsDb(s, n / 2, n - 400) - rmsDb(outMid.L, n / 2, n - 400);
        std::printf("%s-only: side sibilant reduced %.2f dB, mid sibilant reduced %.2f dB\n", mode == StereoMode::Mid ? "Mid" : "Side", rSide, rMid);
        const double want = 0.8 * lawDb(overDb(20 * std::log10(0.4), -20.0), 12.0);
        if (mode == StereoMode::Mid) { CHECK(std::abs(rSide) < 0.1); CHECK(rMid > want); }
        else { CHECK(std::abs(rMid) < 0.1); CHECK(rSide > want); }
    }
}

TEST_CASE("T14 listen delta + wet = delayed dry", "[listen]") {
    const double fs = 48000; const int n = 48000;
    auto x = mix(bandNoise(fs, 4000, 10000, 0.3, n), sine(fs, 300, 0.3, n));
    for (auto proc : {Processing::Wide, Processing::Split}) {
        auto p = base(); p.processing = proc;
        const auto wet = run(fs, p, Stereo{x, x});
        p.listen = Listen::Delta;
        const auto delta = run(fs, p, Stereo{x, x});
        const int lat = latencyOf(fs, p);
        auto sum = wet.L; for (size_t i = 0; i < sum.size(); ++i) sum[i] += delta.L[i];
        const double err = maxAbsDiffDb(sum, delayed(x, lat), 4000);
        std::printf("delta+wet null (%s): %.1f dB\n", proc == Processing::Split ? "split" : "wide", err);
        CHECK(err < -100.0);
    }
}
