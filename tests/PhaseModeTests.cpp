#include "TestUtil.h"
#include <catch2/catch_test_macros.hpp>
#include <cstdio>

using namespace peqtest;

namespace {
BandParams band(BandType t, double f, double g, double q, int slope = 12) {
    BandParams p; p.type = t; p.freq = f; p.gainDb = g; p.q = q; p.slopeDbPerOct = slope; return p;
}
std::vector<std::vector<BandParams>> naturalCases() {
    std::vector<std::vector<BandParams>> c;
    for (double f : {40.0, 1000.0, 10000.0, 16000.0, 19000.0})
        for (double g : {-18.0, 12.0}) {
            c.push_back({band(BandType::Bell, f, g, 0.7)});
            c.push_back({band(BandType::Bell, f, g, 5.0)});
            c.push_back({band(BandType::LowShelf, f, g, 0.7)});
            c.push_back({band(BandType::HighShelf, f, g, 0.7, 24)});
            c.push_back({band(BandType::TiltShelf, f, g, 0.7, 6)});
        }
    for (double f : {30.0, 1000.0, 12000.0})
        for (int s : {6, 12, 24, 48, 96}) {
            c.push_back({band(BandType::LowCut, f, 0, 0.7071, s)});
            c.push_back({band(BandType::HighCut, f, 0, 0.7071, s)});
        }
    for (double f : {100.0, 5000.0, 15000.0}) {
        c.push_back({band(BandType::Notch, f, 0, 2.0)});
        c.push_back({band(BandType::BandPass, f, 0, 1.0)});
    }
    // a multi-band mix with M/S placement
    auto m = band(BandType::Bell, 3000, 6, 1); m.placement = StereoPlacement::Mid;
    c.push_back({band(BandType::LowCut, 60, 0, 0.7071, 24), band(BandType::Bell, 250, -4, 1.5), m, band(BandType::HighShelf, 9000, 3, 0.7)});
    return c;
}
} // namespace

TEST_CASE("Natural Phase: magnitude <= 0.1 dB and phase <= 5 deg vs analog, latency <= ~3 ms", "[natural]") {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        double wm = 0, wp = 0; int lat = 0;
        for (auto& c : naturalCases()) {
            const auto e = magPhaseError(fs, c, PhaseMode::Natural);
            EqEngine probe; probe.prepare(fs, 512, 2); probe.setPhaseMode(PhaseMode::Natural, 0); lat = probe.latencySamples();
            if (e.magDb > 0.1 || e.phaseDeg > 5.0)
                std::printf("FAIL fs=%g type=%d f0=%g g=%g q=%g slope=%d: mag %.3f dB @%.0f, phase %.2f deg @%.0f\n", fs, (int)c[0].type,
                            c[0].freq, c[0].gainDb, c[0].q, c[0].slopeDbPerOct, e.magDb, e.fMag, e.phaseDeg, e.fPhase);
            CHECK(e.magDb <= 0.1);
            CHECK(e.phaseDeg <= 5.0);
            wm = std::max(wm, e.magDb); wp = std::max(wp, e.phaseDeg);
        }
        std::printf("Natural fs=%g: worst mag %.4f dB, worst phase %.3f deg, latency %d samples (%.2f ms)\n", fs, wm, wp, lat, 1000.0 * lat / fs);
        CHECK(1000.0 * lat / fs <= 3.2);
    }
}

TEST_CASE("Linear Phase: magnitude vs analog |H|, zero phase after latency, per resolution", "[linear]") {
    const double fs = 48000;
    // low-frequency accuracy is limited by the kernel length -> report per resolution
    for (int res = 0; res < LinearPhaseEngine::kNumRes; ++res) {
        double wm = 0, wp = 0, wmHi = 0, wpHi = 0;
        for (auto& c : naturalCases()) {
            const auto e = magPhaseError(fs, c, PhaseMode::Linear, res, -40.0);
            wm = std::max(wm, e.magDb); wp = std::max(wp, e.phaseDeg);
            if (c[0].freq >= 1000.0) { wmHi = std::max(wmHi, e.magDb); wpHi = std::max(wpHi, e.phaseDeg); }
            if (res == LinearPhaseEngine::kNumRes - 1 && e.magDb > 0.1)
                std::printf("  max-res case type=%d f0=%g g=%g q=%g slope=%d: %.3f dB @ %.0f Hz\n", (int)c[0].type, c[0].freq, c[0].gainDb, c[0].q, c[0].slopeDbPerOct, e.magDb, e.fMag);
        }
        EqEngine probe; probe.prepare(fs, 512, 2); probe.setPhaseMode(PhaseMode::Linear, res);
        const int lat = probe.latencySamples();
        std::printf("Linear res %d (%d taps): worst mag %.3f dB (bands >= 1 kHz: %.3f dB), worst phase %.3f deg (>= 1 kHz: %.3f), latency %d (%.1f ms)\n",
                    res, LinearPhaseEngine::tapsFor(fs, res), wm, wmHi, wp, wpHi, lat, 1000.0 * lat / fs);
        CHECK(wpHi <= 1.0);                       // linear phase: no phase error after removing the latency
        if (res == LinearPhaseEngine::kNumRes - 1) CHECK(wp <= 1.0);
        if (res >= 2) CHECK(wmHi <= 0.1);         // High and up: bands >= 1 kHz within 0.1 dB
        if (res == LinearPhaseEngine::kNumRes - 1) CHECK(wm <= 0.1);  // Max: every case incl. 30 Hz 96 dB/oct cuts
    }
}

TEST_CASE("Linear Phase: kernel change crossfades without clicks or NaN", "[linear]") {
    EqEngine e; e.prepare(48000, 512, 2); e.setPhaseMode(PhaseMode::Linear, 1);
    BandParams b; b.type = BandType::Bell; b.freq = 1000; b.q = 1; b.gainDb = 0;
    std::vector<double> L(512), R(512); double* ch[2] = {L.data(), R.data()}; long t = 0; double maxD2 = 0, prev1 = 0, prev2 = 0;
    for (int blk = 0; blk < 600; ++blk) {
        b.gainDb = (blk / 60) % 2 ? 12.0 : -12.0; e.setBand(0, b);
        for (size_t j = 0; j < 512; ++j, ++t) L[j] = R[j] = 0.25 * std::sin(2 * std::numbers::pi * 1000 * double(t) / 48000);
        e.process(ch, 2, 512);
        if (blk % 20 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(3));
        for (size_t j = 0; j < 512; ++j) {
            REQUIRE(std::isfinite(L[j]));
            if (blk > 20) maxD2 = std::max(maxD2, std::abs(L[j] - 2 * prev1 + prev2));
            prev2 = prev1; prev1 = L[j];
        }
    }
    const double sineD2 = 0.25 * std::pow(10.0, 12 / 20.0) * std::pow(2 * std::numbers::pi * 1000 / 48000, 2);
    CHECK(maxD2 < 1.5 * sineD2);
}

TEST_CASE("Mode switching keeps output finite and reports latency", "[linear]") {
    EqEngine e; e.prepare(44100, 256, 2);
    std::vector<double> L(256, 0.1), R(256, 0.1); double* ch[2] = {L.data(), R.data()};
    for (int m = 0; m < 3; ++m)
        for (int r = 0; r < 5; ++r) {
            e.setPhaseMode(PhaseMode(m), r);
            for (int k = 0; k < 20; ++k) { e.process(ch, 2, 256); for (double v : L) REQUIRE(std::isfinite(v)); }
            if (m == 0) CHECK(e.latencySamples() == 0);
            if (m == 2) CHECK(e.latencySamples() == LinearPhaseEngine::tapsFor(44100, r) / 2 + std::max(256, LinearPhaseEngine::tapsFor(44100, r) / 64));
        }
}
