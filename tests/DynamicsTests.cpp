#include "TestUtil.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <cstdio>

using namespace peqtest;

namespace {
BandParams dynBell(double f, double q, double rangeDb, double thrDb, double kneeDb = 0.0) {
    BandParams p; p.type = BandType::Bell; p.freq = f; p.q = q; p.gainDb = 0;
    p.dyn.enabled = true; p.dyn.rangeDb = rangeDb; p.dyn.thresholdDb = thrDb; p.dyn.kneeDb = kneeDb;
    p.dyn.attackMs = 5; p.dyn.releaseMs = 50; return p;
}
// run a sine through the engine; return the steady-state amplitude of the output at fSig (last 0.5 s)
double runSine(double fs, const BandParams& p, double fSig, double amp, double seconds = 2.0,
               double scAmp = -1, double* worstSpurDb = nullptr) {
    EqEngine e; e.prepare(fs, 256, 1); e.setBand(0, p);
    for (int i = 1; i < kMaxBands; ++i) e.setBand(i, BandParams::off());
    const int n = int(fs * seconds); std::vector<double> x(static_cast<size_t>(n)), sc(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        x[size_t(i)] = amp * std::sin(2 * std::numbers::pi * fSig * i / fs);
        sc[size_t(i)] = scAmp * std::sin(2 * std::numbers::pi * fSig * i / fs);
    }
    for (int s = 0; s < n; s += 256) {
        double* c[1] = {x.data() + s}; const double* scp[1] = {sc.data() + s};
        e.process(c, 1, std::min(256, n - s), scAmp >= 0 ? scp : nullptr, scAmp >= 0 ? 1 : 0);
    }
    const int len = int(fs / 2);  // last 0.5 s, integer number of cycles for the chosen freqs
    std::vector<double> tail(x.end() - len, x.end());
    // Hann-windowed DFT amplitude at fSig and spur search
    std::vector<double> w(static_cast<size_t>(len));
    double wsum = 0; for (int i = 0; i < len; ++i) { w[size_t(i)] = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * i / len); wsum += w[size_t(i)]; }
    auto ampAt = [&](double f) {
        std::complex<double> acc = 0;
        for (int i = 0; i < len; ++i) acc += tail[size_t(i)] * w[size_t(i)] * std::polar(1.0, -2 * std::numbers::pi * f * i / fs);
        return 2.0 * std::abs(acc) / wsum;
    };
    const double a0 = ampAt(fSig);
    if (worstSpurDb) {
        double worst = -300;
        for (double f = 50; f < std::min(20000.0, 0.45 * fs); f *= 1.02) {
            if (std::abs(f - fSig) < 30) continue;
            worst = std::max(worst, 20 * std::log10(ampAt(f) / a0 + 1e-30));
        }
        *worstSpurDb = worst;
    }
    return a0;
}
} // namespace

TEST_CASE("Gain computer: soft knee and range limit", "[dyn]") {
    CHECK(BandDetector::gainComputer(-30, -20, 0, -12) == Catch::Approx(0.0));
    CHECK(BandDetector::gainComputer(-15, -20, 0, -12) == Catch::Approx(-5.0));
    CHECK(BandDetector::gainComputer(0, -20, 0, -12) == Catch::Approx(-12.0));
    CHECK(BandDetector::gainComputer(-20, -20, 6, -12) == Catch::Approx(-0.75));   // (3^2)/(12)
    CHECK(BandDetector::gainComputer(-10, -20, 0, 6) == Catch::Approx(6.0));       // upward
}

TEST_CASE("Below threshold: dynamic band equals static band", "[dyn]") {
    const double a = runSine(48000, dynBell(1000, 1, -12, -10), 1000, 0.01);
    CHECK(20 * std::log10(a / 0.01) == Catch::Approx(0.0).margin(0.05));
}

TEST_CASE("Above threshold: band level is held at threshold until range is used", "[dyn]") {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        // -6 dBFS sine, threshold -20: overshoot 14 dB + the calibrated detector offset (kDynDetectorOffsetDb)
        const double a1 = runSine(fs, dynBell(1000, 1, -24, -20), 1000, 0.5);
        const double a2 = runSine(fs, dynBell(1000, 1, -12, -20), 1000, 0.5);
        const double a3 = runSine(fs, dynBell(1000, 1, +6, -20), 1000, 0.5);
        std::printf("fs %g: out %.2f / %.2f / %.2f dB (expect -15.8 / -12 / +6 rel.)\n", fs,
                    20 * std::log10(a1 / 0.5), 20 * std::log10(a2 / 0.5), 20 * std::log10(a3 / 0.5));
        CHECK(20 * std::log10(a1 / 0.5) == Catch::Approx(-14.0 - kDynDetectorOffsetDb).margin(0.5));
        CHECK(20 * std::log10(a2 / 0.5) == Catch::Approx(-12.0).margin(0.3));
        CHECK(20 * std::log10(a3 / 0.5) == Catch::Approx(6.0).margin(0.3));
    }
}

TEST_CASE("Detector is frequency selective", "[dyn]") {
    // loud 8 kHz sine, dynamic band at 200 Hz: almost no reduction (measured at 8 kHz -> bell at 200 Hz ~0 dB)
    const double a = runSine(48000, dynBell(200, 2, -12, -30), 8000, 0.5);
    CHECK(20 * std::log10(a / 0.5) > -0.3);
}

TEST_CASE("External sidechain drives the band", "[dyn]") {
    auto p = dynBell(1000, 1, -12, -20); p.dyn.sidechain = true;
    const double a = runSine(48000, p, 1000, 0.01, 2.0, 0.5); // quiet input, loud sidechain
    CHECK(20 * std::log10(a / 0.01) == Catch::Approx(-12.0).margin(0.3));
}

TEST_CASE("No zipper / modulation artefacts in steady state", "[dyn]") {
    double spur = 0;
    auto p = dynBell(1000, 1, -12, -26, 6); p.dyn.attackMs = 10; p.dyn.releaseMs = 150;
    runSine(48000, p, 1000, 0.25, 3.0, -1, &spur);
    std::printf("dynamic bell, steady 1 kHz sine: worst spur %.1f dB rel. fundamental\n", spur);
    CHECK(spur < -80.0);
}

TEST_CASE("Turning dynamics off releases smoothly (no NaN, bounded)", "[dyn]") {
    EqEngine e; e.prepare(48000, 256, 2);
    auto p = dynBell(1000, 1, -18, -30);
    std::vector<double> L(256), R(256); double* ch[2] = {L.data(), R.data()}; long t = 0;
    for (int blk = 0; blk < 800; ++blk) {
        p.dyn.enabled = (blk / 100) % 2 == 0; p.freq = 300 + 200 * std::sin(blk * 0.05);
        e.setBand(0, p);
        for (size_t j = 0; j < 256; ++j, ++t) L[j] = R[j] = 0.5 * std::sin(2 * std::numbers::pi * 1000 * double(t) / 48000);
        e.process(ch, 2, 256);
        for (size_t j = 0; j < 256; ++j) { REQUIRE(std::isfinite(L[j])); REQUIRE(std::abs(L[j]) < 2.0); }
    }
}
