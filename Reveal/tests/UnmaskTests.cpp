// Unmasking processor tests (spec section 7, "Unmasking tests")
#include "dsp/UnmaskEngine.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>

using namespace reveal;
using namespace maskcore;

namespace {
constexpr double kFs = 48000;
double dbToAmp(double spl) { return std::pow(10.0, (spl - 90.0) / 20.0); }

// synthetic vocal-like target: harmonic complex (f0 180-240 Hz with vibrato), formants at 700 / 1200 / 2600 Hz,
// syllables of ~250 ms with pauses, 62 dB SPL while active
std::vector<float> vocal(int n, unsigned seed = 5) {
    std::vector<float> y(static_cast<size_t>(n)); std::mt19937 rng(seed); std::uniform_real_distribution<double> u(0, 1);
    double ph = 0; double sylEnd = 0, nextOn = 0.05; bool on = false; double env = 0;
    const double fmt[3] = { 700, 1200, 2600 }, bw[3] = { 110, 140, 250 }, fg[3] = { 1.0, 0.6, 0.35 };
    for (int i = 0; i < n; ++i) {
        const double t = i / kFs;
        if (!on && t >= nextOn) { on = true; sylEnd = t + 0.18 + 0.15 * u(rng); }
        if (on && t >= sylEnd) { on = false; nextOn = t + 0.06 + 0.12 * u(rng); }
        env += ((on ? 1.0 : 0.0) - env) * (1.0 - std::exp(-1.0 / (0.01 * kFs)));
        const double f0 = 210 + 25 * std::sin(2 * std::numbers::pi * 0.7 * t) + 4 * std::sin(2 * std::numbers::pi * 5.5 * t);
        ph += 2 * std::numbers::pi * f0 / kFs;
        double s = 0;
        for (int h = 1; h * f0 < 8000; ++h) {
            double a = 0; for (int k = 0; k < 3; ++k) a += fg[k] / (1 + std::pow((h * f0 - fmt[k]) / bw[k], 2));
            s += (a + 0.02) / std::sqrt(double(h)) * std::sin(h * ph);
        }
        y[size_t(i)] = float(env * s);
    }
    double ms = 0, cnt = 0; for (auto v : y) if (std::abs(v) > 1e-4) { ms += v * v; ++cnt; }
    const double g = dbToAmp(62) / std::sqrt(2 * ms / std::max(1.0, cnt));
    for (auto& v : y) v = float(v * g);
    return y;
}
// broadband guitar-like masker: band-limited noise 150 Hz - 6 kHz with a mid-range hump, 66 dB SPL
std::vector<float> guitar(int n, unsigned seed = 9) {
    std::vector<float> y(static_cast<size_t>(n)); std::mt19937 rng(seed); std::normal_distribution<double> nd(0, 1);
    double h1 = 0, l1 = 0, l2 = 0, x1 = 0;
    const double ah = std::exp(-2 * std::numbers::pi * 150 / kFs), al = 1 - std::exp(-2 * std::numbers::pi * 3500 / kFs);
    for (int i = 0; i < n; ++i) {
        const double w = nd(rng);
        h1 = ah * (h1 + w - x1); x1 = w;          // high pass 150 Hz
        l1 += al * (h1 - l1); l2 += al * (l1 - l2); // low pass ~3.5 kHz (2nd order)
        y[size_t(i)] = float(l2);
    }
    double ms = 0; for (auto v : y) ms += double(v) * v; ms /= n;
    const double g = dbToAmp(66) / std::sqrt(2 * ms);
    for (auto& v : y) v = float(v * g);
    return y;
}
// process a mono masker (main, duplicated to stereo) with the target in the side chain
std::vector<float> runEngine(UnmaskEngine& e, const std::vector<float>& mainIn, const std::vector<float>& sc, int block = 256,
                             std::vector<float>* right = nullptr) {
    std::vector<float> l(mainIn), r(mainIn), sl(sc), sr(sc);
    for (size_t p = 0; p < l.size(); p += size_t(block)) {
        const int len = int(std::min<size_t>(size_t(block), l.size() - p));
        float* io[2] = { l.data() + p, r.data() + p }; const float* s[2] = { sl.data() + p, sr.data() + p };
        e.process(io, 2, len, s, 2);
    }
    if (right) *right = r;
    return l;
}
// target loudness loss (%), full display model, mean over the frames where the target plays
double targetLoss(const std::vector<float>& target, const std::vector<float>& masker, double* partialSone = nullptr) {
    const auto& t = defaultTuning();
    ExcitationAnalyzer at, am; at.prepare(kFs, t); am.prepare(kFs, t);
    MaskingEvaluator ev; ev.prepare(t, kFs, at.hopSamples());
    std::vector<AnalysisFrame> ft(64), fm(64); EvalFrame e;
    double sumA = 0, sumP = 0;
    for (size_t p = 0; p < target.size(); p += 512) {
        const int len = int(std::min<size_t>(512, target.size() - p));
        const int a = at.process(target.data() + p, len, ft.data(), 64), b = am.process(masker.data() + p, len, fm.data(), 64);
        for (int k = 0; k < std::min(a, b); ++k) {
            const AnalysisFrame* m = &fm[size_t(k)];
            if (ev.push(ft[size_t(k)], &m, 1, e) && e.pos > kFs * 0.5) { sumA += e.stlAlone; sumP += e.stlPartial; }
        }
    }
    if (partialSone) *partialSone = sumP;
    return 100.0 * (1.0 - sumP / sumA);
}
double rmsDb(const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += double(x[i]) * x[i]; return 10 * std::log10(s / double(b - a) + 1e-30); }
// level of a signal in a band [f1, f2] (FFT of a long segment)
double bandDb(const std::vector<float>& x, size_t a, double f1, double f2) {
    const int order = 15, N = 1 << order; Fft f(order);
    std::vector<double> re(static_cast<size_t>(N)), im(size_t(N), 0.0);
    for (int i = 0; i < N; ++i) re[size_t(i)] = x[a + size_t(i)] * (0.5 - 0.5 * std::cos(2 * std::numbers::pi * i / N));
    f.forward(re.data(), im.data());
    double s = 0; for (int k = 1; k < N / 2; ++k) { const double fk = k * kFs / N; if (fk >= f1 && fk < f2) s += re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)]; }
    return 10 * std::log10(s + 1e-30);
}
} // namespace

TEST_CASE("unmask: amount 0 is transparent; latency 0 (low latency) and exactly N (linear phase)", "[unmask][latency]") {
    const int n = int(kFs * 1.0);
    auto g = guitar(n); auto v = vocal(n);
    for (Engine eng : { Engine::LowLatency, Engine::LinearPhase }) {
        UnmaskEngine e; UnmaskParams p; p.amount = 0; p.engine = eng; e.setParams(p); e.prepare(kFs, 256);
        const auto y = runEngine(e, g, v);
        const int lat = e.latencySamples();
        double err = 0, ref = 0;
        for (int i = 4096; i < n; ++i) { const double d = y[size_t(i)] - g[size_t(i - lat)]; err += d * d; ref += double(g[size_t(i - lat)]) * g[size_t(i - lat)]; }
        const double nullDb = 10 * std::log10(err / ref + 1e-30);
        std::printf("engine %d: latency %d samples, amount-0 null %.1f dB\n", int(eng), lat, nullDb);
        CHECK(nullDb < -80.0);
        CHECK(lat == (eng == Engine::LowLatency ? 0 : 2048));
        // impulse: peak exactly at the reported latency
        UnmaskEngine e2; e2.setParams(p); e2.prepare(kFs, 256);
        std::vector<float> imp(8192, 0.0f), z(8192, 0.0f); imp[100] = 1.0f;
        const auto yi = runEngine(e2, imp, z);
        int pk = 0; for (int i = 0; i < 8192; ++i) if (std::abs(yi[size_t(i)]) > std::abs(yi[size_t(pk)])) pk = i;
        CHECK(pk - 100 == lat);
    }
    for (double fs2 : { 44100.0, 96000.0 }) {
        UnmaskEngine e; UnmaskParams p; p.engine = Engine::LinearPhase; e.setParams(p); e.prepare(fs2, 512);
        std::printf("linear phase at %.0f Hz: latency %d samples (%.1f ms)\n", fs2, e.latencySamples(), 1000.0 * e.latencySamples() / fs2);
        CHECK(e.latencySamples() == (fs2 > 50000 ? 4096 : 2048));
        UnmaskEngine e3; e3.prepare(fs2, 512); CHECK(e3.latencySamples() == 0);
    }
}

TEST_CASE("unmask: cutting the masker reduces the target's loudness loss, only where and when needed", "[unmask][effect]") {
    const int n = int(kFs * 4.0);
    const auto v = vocal(n), g = guitar(n);
    for (Engine eng : { Engine::LowLatency, Engine::LinearPhase }) {
        UnmaskEngine e; UnmaskParams p; p.engine = eng; p.amount = 0.8; p.sensitivity = 0.6; p.maxCutDb = 9; e.setParams(p); e.prepare(kFs, 256);
        auto y = runEngine(e, g, v);
        const int lat = e.latencySamples();
        std::vector<float> yA(y.begin() + lat, y.end()); yA.resize(size_t(n), 0.0f);   // align
        const double before = targetLoss(v, g), after = targetLoss(v, yA);
        // where: bands far away from the vocal formants / outside the range change little
        const size_t a = size_t(kFs * 1.5);
        const double dLow = bandDb(yA, a, 150, 300) - bandDb(g, a, 150, 300);
        const double dMid = bandDb(yA, a, 900, 1500) - bandDb(g, a, 900, 1500);
        const double dHigh = bandDb(yA, a, 13000, 20000) - bandDb(g, a, 13000, 20000);
        std::printf("engine %d: target loudness loss %.1f %% -> %.1f %% (%.1f points); masker change 150-300 Hz %.2f dB, 0.9-1.5 kHz %.2f dB, >13 kHz %.2f dB, overall %.2f dB\n",
                    int(eng), before, after, before - after, dLow, dMid, dHigh, rmsDb(yA, a, size_t(n)) - rmsDb(g, a, size_t(n)));
        CHECK(after < before - 5.0);      // measurable reduction of the loss
        CHECK(dMid < -1.0);               // the masker is cut where the vocal lives
        CHECK(std::abs(dHigh) < 0.5);     // outside the range: untouched
        // when: with the side chain silent the masker passes unchanged (after the release)
        UnmaskEngine e2; e2.setParams(p); e2.prepare(kFs, 256);
        std::vector<float> silent(size_t(n), 0.0f);
        const auto y2 = runEngine(e2, g, silent);
        double err = 0, ref = 0; for (int i = lat + 4096; i < n; ++i) { const double d = y2[size_t(i)] - g[size_t(i - lat)]; err += d * d; ref += double(g[size_t(i)]) * g[size_t(i)]; }
        std::printf("engine %d: silent target -> masker null %.1f dB\n", int(eng), 10 * std::log10(err / ref + 1e-30));
        CHECK(10 * std::log10(err / ref + 1e-30) < -60.0);
    }
}

TEST_CASE("unmask: lift target boosts only masked regions, limited by Max Lift", "[unmask][lift]") {
    const int n = int(kFs * 3.0);
    const auto v = vocal(n), g = guitar(n);
    UnmaskEngine e; UnmaskParams p; p.mode = UnmaskMode::LiftTarget; p.amount = 1.0; p.sensitivity = 0.8; p.maxLiftDb = 4; e.setParams(p); e.prepare(kFs, 256);
    const auto y = runEngine(e, v, g);   // target on the main input, masker in the side chain
    double maxG = -100, minG = 100;
    for (double x : e.channelGains()) { maxG = std::max(maxG, x); minG = std::min(minG, x); }
    const double before = targetLoss(v, g), after = targetLoss(y, g);
    std::printf("lift: channel gains %.2f .. %.2f dB, target loss %.1f %% -> %.1f %%\n", minG, maxG, before, after);
    CHECK(minG >= -1e-9); CHECK(maxG <= 4.0 + 1e-9); CHECK(maxG > 0.5);
    CHECK(after < before);
}

TEST_CASE("unmask: no clicks and stable output under fast parameter changes", "[unmask][stability]") {
    const int n = int(kFs * 3.0);
    const auto v = vocal(n), g = guitar(n);
    std::mt19937 rng(11); std::uniform_real_distribution<double> u(0, 1);
    for (Engine eng : { Engine::LowLatency, Engine::LinearPhase }) {
        UnmaskEngine e; UnmaskParams p; p.engine = eng; e.setParams(p); e.prepare(kFs, 128);
        std::vector<float> l(g), r(g), sl(v), sr(v);
        double peakOut = 0, peakIn = 0;
        for (size_t pos = 0; pos < l.size(); pos += 128) {
            if (pos % 1024 == 0) {   // every ~21 ms: random amount / sensitivity / times / limits / range / mix / output
                p.amount = u(rng); p.sensitivity = u(rng); p.attackMs = 1 + 200 * u(rng); p.releaseMs = 10 + 1000 * u(rng);
                p.maxCutDb = 24 * u(rng); p.freqLo = 20 + 2000 * u(rng); p.freqHi = 2000 + 18000 * u(rng);
                p.mix = u(rng); p.outDb = -6 + 12 * u(rng); p.apply = ApplyTo(int(3 * u(rng)) % 3);
                e.setParams(p);
            }
            float* io[2] = { l.data() + pos, r.data() + pos }; const float* s[2] = { sl.data() + pos, sr.data() + pos };
            e.process(io, 2, int(std::min<size_t>(128, l.size() - pos)), s, 2);
        }
        bool finite = true;
        for (size_t i = 0; i < l.size(); ++i) { finite &= std::isfinite(l[i]) && std::isfinite(r[i]); peakOut = std::max(peakOut, double(std::abs(l[i]))); peakIn = std::max(peakIn, double(std::abs(g[i]))); }
        // clicks: the change the processor applies (output - scaled input) has no sample-to-sample jumps larger than
        // what the input itself has
        const int lat = e.latencySamples();
        double jumpIn = 0, jumpDiff = 0;
        for (size_t i = size_t(lat) + 4096 + 1; i < l.size(); ++i) {
            jumpIn = std::max(jumpIn, std::abs(double(g[i - size_t(lat)]) - g[i - size_t(lat) - 1]));
            jumpDiff = std::max(jumpDiff, std::abs(double(l[i]) - l[i - 1]));
        }
        std::printf("engine %d: finite %d, peak in %.3f out %.3f, max step in %.4f out %.4f\n", int(eng), int(finite), peakIn, peakOut, jumpIn, jumpDiff);
        CHECK(finite); CHECK(peakOut < 4 * peakIn); CHECK(jumpDiff < 3.0 * jumpIn);
    }
}

TEST_CASE("unmask: CPU per instance at 48 kHz", "[unmask][cpu]") {
    const int n = int(kFs * 5.0);
    const auto v = vocal(n), g = guitar(n);
    for (Engine eng : { Engine::LowLatency, Engine::LinearPhase }) {
        UnmaskEngine e; UnmaskParams p; p.engine = eng; e.setParams(p); e.prepare(kFs, 512);
        const auto t0 = std::chrono::steady_clock::now();
        runEngine(e, g, v, 512);
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("CPU: processor (%s) %.1f %% of one core (this machine)\n", eng == Engine::LowLatency ? "low latency" : "linear phase", 100 * s / 5.0);
        CHECK(s < 5.0);   // faster than real time
    }
}
