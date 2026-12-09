#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdio>
#include "ClipEngine.h"
#include "TestSignals.h"
using namespace fixclip;
using namespace fixtest;

namespace {
constexpr double fs = 48000;
Vec run(ClipEngine& e, const Vec& x) {   // latency-compensated
    const size_t L = size_t(e.latencySamples()); Vec buf(x); buf.resize(x.size() + L, 0.0);
    for (size_t s = 0; s < buf.size(); s += 512) { double* ch[1] = { buf.data() + s }; e.process(ch, 1, int(std::min<size_t>(512, buf.size() - s))); }
    return Vec(buf.begin() + long(L), buf.begin() + long(L + x.size()));
}
// voice with glottal pulses (Rosenberg-like open / closing phase) through four formants, syllables: a natural crest
// factor (the square-wave source of fixtest::voice is far too dense for clipping tests)
Vec pulseVoice(double sec) {
    const int n = int(sec * fs); Vec x(static_cast<size_t>(n)); double ph = 0, y1[4] {}, y2[4] {};
    const double F[4] = { 700, 1200, 2600, 3400 }, G[4] = { 1, 0.6, 0.3, 0.15 };
    for (int i = 0; i < n; ++i) {
        const double t = i / fs, f0 = 140 * (1 + 0.08 * std::sin(2 * kPi * 0.6 * t)); ph += f0 / fs; if (ph >= 1) ph -= 1;
        const double g = ph < 0.4 ? 0.5 - 0.5 * std::cos(kPi * ph / 0.4) : (ph < 0.6 ? std::cos(kPi * (ph - 0.4) / 0.4) : 0.0);
        static double prev = 0; const double src = g - prev; prev = g;   // flow derivative
        double v = 0;
        for (int k = 0; k < 4; ++k) { const double r = 0.97, c = 2 * r * std::cos(2 * kPi * F[k] / fs); const double y = src + c * y1[k] - r * r * y2[k]; y2[k] = y1[k]; y1[k] = y; v += G[k] * y; }
        x[size_t(i)] = v * std::pow(std::max(0.0, std::sin(2 * kPi * 1.8 * t)), 0.5);
    }
    return x;
}
Vec normalised(Vec v, double peak) { double pk = 1e-12; for (auto q : v) pk = std::max(pk, std::abs(q)); for (auto& q : v) q *= peak / pk; return v; }
}

TEST_CASE("L1: hard clipping at -1/-3/-6/-10 dB re. peak - SDR on the clipped samples improves", "[clip]") {
    // music: as the behaviour target (L1; -10 dB: 5.5); voice with sharp glottal pulses: a least-squares interpolation
    // underestimates sharp peaks, so light clipping of pulse tips gains little (documented limit) - but never worse
    const double needMusic[4] = { 5, 8, 8, 5.5 }, needVoice[4] = { 0, 3, 8, 6 }, depth[4] = { 1, 3, 6, 10 };
    for (int mat = 0; mat < 2; ++mat) {
        const auto clean = normalised(mat == 0 ? music(fs, 6) : pulseVoice(6), 0.9);
        for (int k = 0; k < 4; ++k) {
            const double* need = mat == 0 ? needMusic : needVoice;
            const double th = 0.9 * std::pow(10.0, -depth[k] / 20);
            Vec x(clean); std::vector<size_t> idx; for (size_t i = 0; i < x.size(); ++i) if (std::abs(x[i]) > th) { x[i] = std::copysign(th, x[i]); idx.push_back(i); }
            ClipEngine e; Params p; p.outputGainDb = 0; p.autoGain = false; e.setParams(p); e.prepare(fs, 512, 1); e.setParams(p); e.reset();
            const auto y = run(e, x);
            double es = 0, ein = 0, eout = 0; for (size_t i : idx) { es += clean[i] * clean[i]; ein += std::pow(x[i] - clean[i], 2); eout += std::pow(y[i] - clean[i], 2); }
            const double before = 10 * std::log10(es / ein), after = 10 * std::log10(es / (eout + 1e-30));
            std::printf("L1 %s clipped at -%.0f dB (%.2f %% of samples): SDR on clipped samples %.1f -> %.1f dB (+%.1f, need +%.0f)\n",
                        mat == 0 ? "music" : "voice", depth[k], 100.0 * idx.size() / x.size(), before, after, after - before, need[k]);
            CHECK(after - before >= need[k]);
        }
    }
}

TEST_CASE("L2: consistency - unclipped samples bit-exact, restored samples at or beyond the clip level", "[clip]") {
    const auto clean = normalised(music(fs, 5), 0.9); const double th = 0.9 * std::pow(10.0, -6 / 20.0);
    Vec x(clean); for (auto& v : x) if (std::abs(v) > th) v = std::copysign(th, v);
    ClipEngine e; Params p; p.outputGainDb = 0; p.autoGain = false; e.setParams(p); e.prepare(fs, 512, 1); e.setParams(p); e.reset();
    const auto y = run(e, x);
    int changedUnclipped = 0, below = 0, clipped = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const bool cl = std::abs(x[i]) >= th * (1 - 1e-12);
        if (!cl && y[i] != x[i]) ++changedUnclipped;
        if (cl) { ++clipped; if (std::copysign(1.0, x[i]) * y[i] < th * 0.999) ++below; }
    }
    std::printf("L2: %d clipped samples, %d of them below the clip level after restoration, %d unclipped samples changed\n", clipped, below, changedUnclipped);
    CHECK(changedUnclipped == 0); CHECK(below == 0);
}

TEST_CASE("L3: auto gain keeps the output below 0 dBFS; quality = iterations; latency; clean passes", "[clip]") {
    const auto clean = normalised(music(fs, 6), 1.0); Vec x(clean); for (auto& v : x) v = std::clamp(v * 2.0, -1.0, 1.0);   // 6 dB into a 0 dBFS clip
    ClipEngine e; Params p; e.setParams(p); e.prepare(fs, 512, 1); e.setParams(p); e.reset();
    const auto y = run(e, x); double pk = 0; for (size_t i = size_t(fs); i < y.size(); ++i) pk = std::max(pk, std::abs(y[i]));
    std::printf("L3: input clipped at 0 dBFS, output peak after the first second %.2f dBFS, gain %.1f dB, latency %d samples (%.1f ms)\n", 20 * std::log10(pk), e.gainDb.load(), e.latencySamples(), 1000.0 * e.latencySamples() / fs);
    CHECK(pk <= 1.0);
    // quality: more iterations are not worse (music; see the corpus results for the trade-off on pulse-like voices)
    const double th = 0.9 * std::pow(10.0, -6 / 20.0); const auto c2 = normalised(music(fs, 4, 7), 0.9); Vec x2(c2); std::vector<size_t> idx;
    for (size_t i = 0; i < x2.size(); ++i) if (std::abs(x2[i]) > th) { x2[i] = std::copysign(th, x2[i]); idx.push_back(i); }
    double sdr[2] {};
    for (int q = 0; q < 2; ++q) {
        ClipEngine f; Params pq; pq.outputGainDb = 0; pq.autoGain = false; pq.quality = q == 0 ? 1 : 5; f.setParams(pq); f.prepare(fs, 512, 1); f.setParams(pq); f.reset();
        const auto yq = run(f, x2); double es = 0, ee = 0; for (size_t i : idx) { es += c2[i] * c2[i]; ee += std::pow(yq[i] - c2[i], 2); } sdr[q] = 10 * std::log10(es / ee);
    }
    std::printf("L3: quality 1 -> %.1f dB, quality 5 -> %.1f dB on the clipped samples\n", sdr[0], sdr[1]);
    CHECK(sdr[1] >= sdr[0] - 0.2);
    // a clean signal passes bit-exactly (0 dB gain, auto gain off)
    const auto c3 = normalised(music(fs, 3), 0.8); ClipEngine g; Params pg; pg.outputGainDb = 0; pg.autoGain = false; g.setParams(pg); g.prepare(fs, 512, 2); g.setParams(pg); g.reset();
    const auto y3 = run(g, c3); int diff = 0; for (size_t i = 0; i < c3.size(); ++i) diff += y3[i] != c3[i]; CHECK(diff == 0);
    // CPU (stereo, -6 dB clipping, quality 3)
    ClipEngine h; Params ph; h.setParams(ph); h.prepare(fs, 512, 2); h.setParams(ph); h.reset(); Vec A(x), B(x);
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t k = 0; k + 512 <= A.size(); k += 512) { double* ch[2] = { A.data() + k, B.data() + k }; h.process(ch, 2, 512); }
    const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 6.0;
    std::printf("L3: CPU stereo, 6 dB into the clip, quality 3: %.1f %% of one core\n", 100 * cpu);
    CHECK(cpu < 0.5);
}
