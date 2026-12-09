// Listening level (Auto / Manual), listening profiles and the calibration-free Level model
#include "maskcore/AnalysisWorker.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>

using namespace maskcore;

namespace {
constexpr double kFs = 48000;
struct Pair { std::vector<float> target, masker; };
Pair scene(int n, double gainDb) {   // vocal-like target (syllables) + band noise masker; gain = mix level change
    Pair p; p.target.resize(static_cast<size_t>(n)); p.masker.resize(static_cast<size_t>(n));
    std::mt19937 rng(4); std::normal_distribution<double> nd(0, 1);
    double ph = 0, h1 = 0, x1 = 0, l1 = 0, l2 = 0; const double g = std::pow(10.0, gainDb / 20.0);
    for (int i = 0; i < n; ++i) {
        const double t = i / kFs, f0 = 200 + 15 * std::sin(2 * std::numbers::pi * 0.6 * t);
        ph += 2 * std::numbers::pi * f0 / kFs;
        double v = 0; for (int h = 1; h * f0 < 5000; ++h) v += std::sin(h * ph) / h * (1 + 2 / (1 + std::pow((h * f0 - 900) / 250, 2)));
        const double env = std::fmod(t, 0.45) < 0.3 ? 1.0 : 0.0;
        const double w = nd(rng); h1 = 0.97 * (h1 + w - x1); x1 = w; l1 += 0.35 * (h1 - l1); l2 += 0.35 * (l1 - l2);
        p.target[size_t(i)] = float(g * 0.03 * env * v); p.masker[size_t(i)] = float(g * 0.12 * l2);
    }
    return p;
}
double meanLoss(const Pair& p, double cal, bool level) {
    MaskTuning t; t.fullScaleSineDbSpl = cal;
    ExcitationAnalyzer a, b; a.prepare(kFs, t); b.prepare(kFs, t); a.setLevelModel(level); b.setLevelModel(level);
    MaskingEvaluator ev; ev.prepare(t, kFs, a.hopSamples()); ev.setLevelModel(level);
    std::vector<AnalysisFrame> fa(64), fb(64); EvalFrame e; double s = 0; int k = 0;
    for (size_t pos = 0; pos + 512 <= p.target.size(); pos += 512) {
        const int na = a.process(p.target.data() + pos, 512, fa.data(), 64), nb = b.process(p.masker.data() + pos, 512, fb.data(), 64);
        for (int j = 0; j < std::min(na, nb); ++j) { const AnalysisFrame* m = &fb[size_t(j)]; if (ev.push(fa[size_t(j)], &m, 1, e) && e.pos > kFs) { s += e.lossPercent; ++k; } }
    }
    return s / std::max(1, k);
}
} // namespace

TEST_CASE("Level model: independent of calibration and mix level; Psychoacoustic model depends on it at low levels", "[listening][level]") {
    const int n = int(kFs * 3);
    const auto p0 = scene(n, 0), pq = scene(n, -30);
    const double l70 = meanLoss(p0, 70, true), l110 = meanLoss(p0, 110, true), lq = meanLoss(pq, 90, true);
    const double p70 = meanLoss(pq, 70, false), p110 = meanLoss(pq, 110, false);
    std::printf("Level model: loss %.1f %% (cal 70), %.1f %% (cal 110), %.1f %% (mix -30 dB); psychoacoustic, mix -30 dB: %.1f %% (cal 70) vs %.1f %% (cal 110)\n",
                l70, l110, lq, p70, p110);
    CHECK(std::abs(l70 - l110) < 1.0); CHECK(std::abs(l70 - lq) < 1.0);
    CHECK(l70 > 20.0);                     // it still sees the masking
    CHECK(std::abs(p70 - p110) > 5.0);     // the psychoacoustic model does depend on the assumed level
}

TEST_CASE("listening profile: headphones use the diffuse-field outer ear", "[listening]") {
    CHECK(outerEarDiffuseDb(2500) == Catch::Approx(14.9).margin(1e-9));
    CHECK(outerEarFreeFieldDb(2500) == Catch::Approx(16.8).margin(1e-9));
    CHECK(omeDb(1000, true) - omeDb(1000, false) == Catch::Approx(3.8 - 2.6).margin(1e-9));
    CHECK(std::abs(omeDbFast(4000, true) - omeDb(4000, true)) < 0.02);
}

TEST_CASE("Auto listening level: the same mix at -20 / -10 / 0 dB ends at the same loudness and the same masking", "[listening][auto]") {
    const std::string g = "reveal-auto-" + std::to_string(bus::currentPid());
    double res[3][3]{};
    const double gains[3] = { -20, -10, 0 };
    for (int k = 0; k < 3; ++k) {
        bus::SharedBus::removeRegion(g);
        bus::SharedBus b; REQUIRE(b.open(g)); b.claim("Mix", bus::Role::Analyzer, 0, kFs, 2.5);
        auto w = std::make_unique<AnalysisWorker>(); w->setBus(&b);
        w->prepare(kFs, 512, defaultTuning(), false);
        w->autoTargetPhon = 80.0f; w->autoCal = 90.0f; w->targetIsMain = false; w->sidechainConnected = true;
        const int n = int(kFs * 24);
        const auto p = scene(n, gains[k]);
        double loss = 0; int cnt = 0;
        for (int pos = 0; pos + 512 <= n; pos += 512) {
            w->fullScaleDbSpl = w->autoCal.load();   // what the processor does in its timer
            const float* m[2] = { p.masker.data() + pos, p.masker.data() + pos }; const float* s[2] = { p.target.data() + pos, p.target.data() + pos };
            w->pushAudio(m, 2, s, 2, 512, pos, true);
            w->processPendingForTest();
            DisplayFrame d; while (w->display.pop(d)) if (pos > n * 3 / 4) { loss += d.lossPercent; ++cnt; }
            MultiFrame mf; while (w->multi.pop(mf)) {}
        }
        res[k][0] = w->autoCal.load(); res[k][1] = w->mixPhon.load(); res[k][2] = loss / std::max(1, cnt);
        std::printf("mix %+3.0f dB: auto calibration %.1f dB SPL, mix loudness level %.1f phon, target loss %.1f %%\n", gains[k], res[k][0], res[k][1], res[k][2]);
        bus::SharedBus::removeRegion(g);
    }
    for (int k = 0; k < 3; ++k) {
        CHECK(std::abs(res[k][1] - 80.0) < 2.0);                       // the mix ends at the target loudness
        CHECK(std::abs(res[k][0] - (res[2][0] - gains[k])) < 1.5);     // calibration compensates the mix level
        CHECK(std::abs(res[k][2] - res[2][2]) < 2.0);                  // same masking result
    }
}
