#include "dsp/SoloFilter.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

using namespace peq;
namespace {
constexpr double kPi = std::numbers::pi;
double toneDb(const std::vector<double>& y, double f, double fs, int a, int b) {
    double s = 0, c = 0; for (int i = a; i < b; ++i) { s += y[size_t(i)] * std::sin(2 * kPi * f * i / fs); c += y[size_t(i)] * std::cos(2 * kPi * f * i / fs); }
    return 20 * std::log10(2 * std::sqrt(s * s + c * c) / (b - a) + 1e-30);
}
// solo gain (dB) for a tone at f, band b
double soloGain(const BandParams& p, double f, int band = 3) {
    const double fs = 48000; const int n = 48000;
    std::vector<double> L(static_cast<size_t>(n)), R(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) L[size_t(i)] = R[size_t(i)] = 0.5 * std::sin(2 * kPi * f * i / fs);
    SoloFilter s; s.prepare(fs);
    for (int i = 0; i < n; i += 256) s.process(L.data() + i, R.data() + i, std::min(256, n - i), band, p);
    return toneDb(L, f, fs, n / 2, n) - 20 * std::log10(0.5);
}
BandParams band(BandType t, double f, double q = 1.0, StereoPlacement pl = StereoPlacement::Stereo) {
    BandParams p; p.type = t; p.freq = f; p.q = q; p.placement = pl; p.gainDb = 6; return p;
}
} // namespace

TEST_CASE("band solo: region per filter type", "[solo]") {
    const auto bell = band(BandType::Bell, 1000, 4);
    const double b1k = soloGain(bell, 1000), b100 = soloGain(bell, 100), b10k = soloGain(bell, 10000);
    const auto ls = band(BandType::LowShelf, 200), hc = band(BandType::HighCut, 5000);
    const double l50 = soloGain(ls, 50), l2k = soloGain(ls, 2000), h10k = soloGain(hc, 12000), h500 = soloGain(hc, 500);
    const double tilt = soloGain(band(BandType::TiltShelf, 1000), 300);
    std::printf("solo bell 1 kHz Q4: 1 kHz %.2f, 100 Hz %.1f, 10 kHz %.1f dB | low shelf 200: 50 Hz %.2f, 2 kHz %.1f | high cut 5k: 12 kHz %.2f, 500 Hz %.1f | tilt %.2f\n",
                b1k, b100, b10k, l50, l2k, h10k, h500, tilt);
    CHECK(std::abs(b1k) < 0.1); CHECK(b100 < -25); CHECK(b10k < -25);
    CHECK(std::abs(l50) < 0.3); CHECK(l2k < -35);
    CHECK(h10k > -1.0); CHECK(h500 < -35);
    CHECK(std::abs(tilt) < 1e-6);
}

TEST_CASE("band solo: placement and pass-through", "[solo]") {
    // mono input through a side band -> silence; through a mid band -> unchanged at the centre frequency
    CHECK(soloGain(band(BandType::Bell, 1000, 2, StereoPlacement::Side), 1000) < -100);
    CHECK(std::abs(soloGain(band(BandType::Bell, 1000, 2, StereoPlacement::Mid), 1000)) < 0.1);
    // solo off: exact pass-through
    const int n = 4096; std::vector<double> L(static_cast<size_t>(n)), R(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) { L[size_t(i)] = std::sin(i * 0.01); R[size_t(i)] = std::cos(i * 0.013); }
    auto L0 = L, R0 = R; SoloFilter s; s.prepare(48000); s.process(L.data(), R.data(), n, -1, BandParams::off());
    CHECK(L == L0); CHECK(R == R0);
}

TEST_CASE("band solo: switching crossfades without clicks", "[solo]") {
    const double fs = 48000; const int n = int(fs * 2);
    std::vector<double> L(static_cast<size_t>(n)), R(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) L[size_t(i)] = R[size_t(i)] = 0.5 * std::sin(2 * kPi * 440 * i / fs);
    SoloFilter s; s.prepare(fs); double maxStep = 0, prev = 0;
    for (int i = 0; i < n; i += 128) {
        const int b = (i / 9600) % 3 == 0 ? -1 : (i / 9600) % 3;   // off, band 1, band 2, ...
        s.process(L.data() + i, R.data() + i, 128, b, band(b == 1 ? BandType::Bell : BandType::HighShelf, b == 1 ? 440.0 : 2000.0, 1.0));
    }
    for (int i = 0; i < n; ++i) { REQUIRE(std::isfinite(L[size_t(i)])); maxStep = std::max(maxStep, std::abs(L[size_t(i)] - prev)); prev = L[size_t(i)]; }
    std::printf("solo switching: max sample step %.4f (a 0.5 sine at 440 Hz alone steps 0.029)\n", maxStep);
    CHECK(maxStep < 0.05);
}
