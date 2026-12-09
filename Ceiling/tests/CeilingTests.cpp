#include "dsp/CeilingEngine.h"
#include "dsp/FFT.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>

using namespace ceiling;
namespace {
constexpr double kPi = std::numbers::pi;
struct St { std::vector<double> L, R; };
St run(double fs, const CeilingParams& p, St in, int block = 512) {
    CeilingEngine e; e.prepare(fs, block, 2); e.setParams(p);
    const int n = int(in.L.size());
    for (int s = 0; s < n; s += block) { const int m = std::min(block, n - s); double* ch[2] = {in.L.data() + s, in.R.data() + s}; e.process(ch, 2, m); }
    return in;
}
std::vector<double> sine(double fs, double f, double a, int n) { std::vector<double> x(static_cast<size_t>(n)); for (int i = 0; i < n; ++i) x[size_t(i)] = a * std::sin(2 * kPi * f * i / fs); return x; }
// test material: dense noise bursts, a synthetic drum loop, a synthetic full mix
St material(double fs, int kind, unsigned seed = 7) {
    const int n = int(fs * 4); std::mt19937 r(seed); std::normal_distribution<double> g(0, 1); std::uniform_real_distribution<double> u(-1, 1);
    std::vector<double> L(static_cast<size_t>(n)), R(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double t = i / fs; double l = 0, rr = 0;
        if (kind == 0) { const bool on = std::fmod(t, 0.25) < 0.08; const double a = on ? 0.5 : 0.02; l = a * g(r); rr = a * g(r); }
        if (kind == 1) {   // kick every 0.5 s, snare at the off-beat, hats
            const double tk = std::fmod(t, 0.5), ts = std::fmod(t + 0.25, 0.5), th = std::fmod(t, 0.125);
            const double kick = 0.9 * std::exp(-tk * 18) * std::sin(2 * kPi * (50 + 120 * std::exp(-tk * 40)) * tk);
            const double snare = ts < 0.2 ? 0.5 * std::exp(-ts * 25) * (0.6 * u(r) + 0.4 * std::sin(2 * kPi * 190 * ts)) : 0.0;
            const double hat = 0.15 * std::exp(-th * 80) * u(r);
            l = kick + snare + hat; rr = kick + 0.8 * snare + 1.2 * hat;
        }
        if (kind == 2) {   // full mix: drums + bass + chords + noise bed, hard-panned parts
            const double tk = std::fmod(t, 0.5);
            const double kick = 0.7 * std::exp(-tk * 15) * std::sin(2 * kPi * 55 * tk);
            const double bass = 0.3 * std::sin(2 * kPi * 55 * t) + 0.1 * std::sin(2 * kPi * 110 * t + 0.3);
            const double chord = 0.12 * (std::sin(2 * kPi * 261.6 * t) + std::sin(2 * kPi * 329.6 * t) + std::sin(2 * kPi * 392 * t));
            const double bed = 0.05 * g(r);
            l = kick + bass + chord + bed + 0.08 * std::sin(2 * kPi * 3100 * t); rr = kick + bass + 0.8 * chord + bed + 0.06 * u(r);
        }
        L[size_t(i)] = l; R[size_t(i)] = rr;
    }
    // real recordings are band-limited (anti-alias filter); remove content above 20 kHz
    int o = 0; while ((1 << o) < n) ++o;
    peq::FFT f(o); const int N = 1 << o;
    for (auto* v : {&L, &R}) {
        std::vector<std::complex<double>> X(static_cast<size_t>(N));
        for (int i = 0; i < n; ++i) X[size_t(i)] = (*v)[size_t(i)];
        f.forward(X.data());
        for (int k = 0; k < N; ++k) { const double fr = std::min(k, N - k) * fs / N; if (fr > 20000) X[size_t(k)] = 0; }
        f.inverse(X.data());
        for (int i = 0; i < n; ++i) (*v)[size_t(i)] = X[size_t(i)].real();
    }
    return St{L, R};
}
double peakDb(const std::vector<double>& x, int from) { double m = 0; for (size_t i = size_t(from); i < x.size(); ++i) m = std::max(m, std::abs(x[i])); return 20 * std::log10(m + 1e-30); }
// independent 4x true-peak measurement: ideal band-limited interpolation (one FFT over the whole signal, zero-padded;
// the first `from` and last 4096 samples are ignored)
double truePeakDb(const std::vector<double>& x, int from) {
    int o = 0; while ((1 << o) < int(x.size()) + 8192) ++o;
    const int N = 1 << o; peq::FFT f(o), f4(o + 2);
    std::vector<std::complex<double>> X(static_cast<size_t>(N)), Y(static_cast<size_t>(4 * N));
    for (size_t i = 0; i < x.size(); ++i) X[i] = x[i];
    f.forward(X.data());
    for (int k = 0; k < N / 2; ++k) { Y[size_t(k)] = X[size_t(k)]; if (k) Y[size_t(4 * N - k)] = X[size_t(N - k)]; }
    Y[size_t(N / 2)] = 0.5 * X[size_t(N / 2)]; Y[size_t(4 * N - N / 2)] = 0.5 * X[size_t(N / 2)];
    f4.inverse(Y.data());
    double m = 0;
    for (int i = 4 * from; i < 4 * (int(x.size()) - 4096); ++i) m = std::max(m, std::abs(4.0 * Y[size_t(i)].real()));
    return 20 * std::log10(m + 1e-30);
}
} // namespace

TEST_CASE("L1 brickwall: sample peaks never exceed the ceiling (all styles)", "[brickwall]") {
    const double fs = 48000;
    for (int os : {0, 2})
        for (int style = 0; style < kNumStyles; ++style)
            for (int kind = 0; kind < 3; ++kind) {
                CeilingParams p; p.style = style; p.gainDb = 12; p.ceilingDb = -1.0; p.oversamplingLog2 = os; p.lookaheadMs = 1; p.attackMs = 5; p.releaseMs = 80;
                const auto out = run(fs, p, material(fs, kind));
                const double pk = std::max(peakDb(out.L, 0), peakDb(out.R, 0));
                if (kind == 2) std::printf("os %2dx style %-11s: output peak %.6f dBFS (ceiling -1)\n", 1 << os, kStyles[style].name, pk);
                CHECK(pk <= -1.0 + 1e-6);
            }
}

TEST_CASE("L2 true peak: 4x interpolated peaks never exceed the ceiling", "[truepeak]") {
    const double fs = 48000;
    for (int os : {0, 1, 2})
        for (int style : {0, 4, 5, 7})
            for (int kind = 0; kind < 3; ++kind) {
                CeilingParams p; p.style = style; p.gainDb = 14; p.ceilingDb = -1.0; p.truePeak = true; p.oversamplingLog2 = os;
                const auto out = run(fs, p, material(fs, kind, 11));
                const double tp = std::max(truePeakDb(out.L, 4096), truePeakDb(out.R, 4096));
                std::printf("true peak os %dx style %-11s material %d: %.4f dBTP (ceiling -1)\n", 1 << os, kStyles[style].name, kind, tp);
                CHECK(tp <= -1.0 + 1e-4);
            }
}

TEST_CASE("L3 below the ceiling the limiter is transparent", "[transparent]") {
    const double fs = 48000; const int n = int(fs * 2);
    CeilingParams p; p.ceilingDb = 0; p.gainDb = 0;
    std::mt19937 r(3); std::normal_distribution<double> g(0, 0.05);
    std::vector<double> x(static_cast<size_t>(n)); for (auto& v : x) v = std::clamp(g(r), -0.7, 0.7);
    {   // band-limit to 19 kHz: in true-peak mode the band above ~20 kHz is removed on purpose
        int o = 0; while ((1 << o) < n) ++o; const int N = 1 << o; peq::FFT f(o);
        std::vector<std::complex<double>> X(static_cast<size_t>(N)); for (int i = 0; i < n; ++i) X[size_t(i)] = x[size_t(i)];
        f.forward(X.data()); for (int k = 0; k < N; ++k) if (std::min(k, N - k) * fs / N > 19000) X[size_t(k)] = 0;
        f.inverse(X.data()); for (int i = 0; i < n; ++i) x[size_t(i)] = X[size_t(i)].real();
    }
    for (bool tp : {false, true}) {
        p.truePeak = tp;
        CeilingEngine e; e.prepare(fs, 512, 2); const int lat = e.latencyFor(p);
        const auto out = run(fs, p, St{x, x});
        double m = 0; for (int i = lat + 4800; i < n; ++i) m = std::max(m, std::abs(out.L[size_t(i)] - x[size_t(i - lat)]));
        std::printf("transparent (true peak %d): latency %d, null %.1f dB\n", int(tp), lat, 20 * std::log10(m + 1e-30));
        CHECK(20 * std::log10(m + 1e-30) < (tp ? -80.0 : -120.0));   // true peak: FIR low-pass passband ripple
    }
}

TEST_CASE("L6 latency is exact for every oversampling / lookahead / true-peak setting", "[latency]") {
    const double fs = 48000;
    for (int os = 0; os <= 5; ++os) for (double la : {0.0, 1.0, 5.0}) for (bool tp : {false, true}) {
        CeilingParams p; p.ceilingDb = 0; p.oversamplingLog2 = os; p.lookaheadMs = la; p.truePeak = tp; p.style = 4;   // Aggressive: min lookahead 0.1 ms
        CeilingEngine e; e.prepare(fs, 512, 2); const int lat = e.latencyFor(p);
        const int at = 3000, n = at + lat + 2000;
        std::vector<double> x(static_cast<size_t>(n), 0.0); x[size_t(at)] = 0.25;
        const auto out = run(fs, p, St{x, x});
        int pk = 0; for (int i = 0; i < n; ++i) if (std::abs(out.L[size_t(i)]) > std::abs(out.L[size_t(pk)])) pk = i;
        if (la == 1.0) std::printf("os %2dx la %.0f ms tp %d: latency %d, impulse at +%d\n", 1 << os, la, int(tp), lat, pk - at);
        CHECK(pk - at == lat);
    }
}

TEST_CASE("L4 two stages: short transients recover fast, sustained overload uses the slow stage", "[stages]") {
    const double fs = 48000; const int n = int(fs * 2);
    CeilingParams p; p.ceilingDb = 0; p.gainDb = 6; p.style = 5;   // default (calibrated) attack / release
    // isolated 2 ms click at +6 dB over a quiet bed: gain should be back within ~1 dB after 30 ms
    std::vector<double> x(static_cast<size_t>(n)); const auto bed = sine(fs, 200, 0.05, n);
    for (int i = 0; i < n; ++i) x[size_t(i)] = bed[size_t(i)] + (i >= n / 2 && i < n / 2 + 96 ? 1.0 : 0.0);
    CeilingEngine e; e.prepare(fs, 512, 2); const int lat = e.latencyFor(p);
    const auto out = run(fs, p, St{x, x});
    auto gainAt = [&](int i) { double a = 0, b = 0; for (int k = -120; k < 120; ++k) { a += out.L[size_t(i + lat + k)] * bed[size_t(i + k)]; b += bed[size_t(i + k)] * bed[size_t(i + k)]; } return 20 * std::log10(a / b) - 6.0; };   // remove the +6 dB input gain
    const double g30 = gainAt(n / 2 + 96 + int(0.03 * fs));
    // sustained loud sine: settles; low THD means the slow stage carries the reduction
    const auto loud = sine(fs, 100, 2.0, n);   // +6 dB over 0 dBFS after the gain
    p.gainDb = 0; p.ceilingDb = -6;
    const auto o2 = run(fs, p, St{loud, loud});
    double pk = 0; for (int i = n / 2; i < n; ++i) pk = std::max(pk, std::abs(o2.L[size_t(i)]));
    std::printf("stages: gain 30 ms after an isolated click %.2f dB; sustained sine peak %.3f dBFS\n", g30, 20 * std::log10(pk));
    CHECK(g30 > -1.0);
    CHECK(20 * std::log10(pk) <= -6.0 + 1e-6); CHECK(20 * std::log10(pk) > -6.5);
}

TEST_CASE("L5 channel linking: transient and release amounts", "[link]") {
    const double fs = 48000; const int n = int(fs * 2);
    const auto loud = sine(fs, 500, 2.0, n), quiet = sine(fs, 700, 0.1, n);   // loud channel 6 dB over 0 dBFS
    auto rQuiet = [&](double lt, double lr) {
        CeilingParams p; p.ceilingDb = 0; p.linkTransient = lt; p.linkRelease = lr;
        const auto o = run(fs, p, St{loud, quiet});
        double a = 0, b = 0; for (int i = n / 2; i < n - 5000; ++i) { a += o.R[size_t(i + 0)] * o.R[size_t(i)]; b += quiet[size_t(i)] * quiet[size_t(i)]; }
        return 10 * std::log10(a / b);
    };
    const double none = rQuiet(0, 0), both = rQuiet(1, 1), relOnly = rQuiet(0, 1);
    std::printf("link: quiet channel %.2f dB (none), %.2f dB (release only), %.2f dB (both)\n", none, relOnly, both);
    CHECK(std::abs(none) < 0.05); CHECK(both < -4.0); CHECK(relOnly < -3.0);
}

TEST_CASE("L11 fast automation: finite and below the ceiling", "[mod]") {
    const double fs = 48000; auto m = material(fs, 2); const int n = int(m.L.size());
    CeilingEngine e; e.prepare(fs, 256, 2); CeilingParams p; p.ceilingDb = -1;
    for (int s = 0; s < n; s += 256) {
        p.gainDb = 6 + 6 * std::sin(s * 1e-3); p.releaseMs = 10 + 400 * (0.5 + 0.5 * std::sin(s * 3e-4)); p.attackMs = 20 * (0.5 + 0.5 * std::sin(s * 7e-4));
        p.style = (s / 9600) % kNumStyles; p.linkTransient = 0.5 + 0.5 * std::sin(s * 1e-4);
        e.setParams(p); double* ch[2] = {m.L.data() + s, m.R.data() + s}; e.process(ch, 2, std::min(256, n - s));
    }
    double pk = 0; for (int i = 0; i < n; ++i) { REQUIRE(std::isfinite(m.L[size_t(i)])); pk = std::max(pk, std::abs(m.L[size_t(i)])); }
    CHECK(20 * std::log10(pk) <= -1.0 + 1e-6);
}

// ------------------------------------------------------------------ phase B: metering, dither, unity / audition, THD
namespace {
// stereo 1 kHz sine segments (dBFS, seconds) as in EBU Tech 3341 / 3342
std::vector<double> segments(double fs, std::initializer_list<std::pair<double, double>> segs) {
    std::vector<double> x; double ph = 0;
    for (auto [db, sec] : segs) { const double a = std::pow(10.0, db / 20.0); const int n = int(std::lround(sec * fs));
        for (int i = 0; i < n; ++i) { x.push_back(a * std::sin(ph)); ph += 2 * kPi * 1000 / fs; } }
    return x;
}
struct Meas { double m, s, i, lra, maxS; };
Meas meter(double fs, const std::vector<double>& x) {
    peq::LoudnessMeter lm; lm.prepare(fs, 2);
    double maxS = -200;
    for (size_t s = 0; s < x.size(); s += 480) {
        const int n = int(std::min<size_t>(480, x.size() - s)); const double* ch[2] = {x.data() + s, x.data() + s};
        lm.process(ch, 2, n); maxS = std::max(maxS, lm.shortTerm.load());
    }
    return {lm.momentary.load(), lm.shortTerm.load(), lm.integratedNow(), lm.rangeNow(), maxS};
}
}

TEST_CASE("L7 loudness meter: EBU Tech 3341 / 3342 test cases", "[loudness]") {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        // 3341 cases 1, 2: steady -23 / -33 dBFS stereo sine -> M, S, I = -23 / -33
        const auto c1 = meter(fs, segments(fs, {{-23, 20}})), c2 = meter(fs, segments(fs, {{-33, 20}}));
        const auto c3 = meter(fs, segments(fs, {{-36, 10}, {-23, 60}, {-36, 10}}));
        const auto c4 = meter(fs, segments(fs, {{-72, 10}, {-36, 10}, {-23, 60}, {-36, 10}, {-72, 10}}));
        const auto c5 = meter(fs, segments(fs, {{-26, 20}, {-20, 20.1}, {-26, 20}}));
        std::printf("fs %g: case1 M %.2f S %.2f I %.2f | case2 I %.2f | case3 I %.2f | case4 I %.2f | case5 I %.2f\n", fs, c1.m, c1.s, c1.i, c2.i, c3.i, c4.i, c5.i);
        CHECK(std::abs(c1.m + 23) <= 0.1); CHECK(std::abs(c1.s + 23) <= 0.1); CHECK(std::abs(c1.i + 23) <= 0.1);
        CHECK(std::abs(c2.m + 33) <= 0.1); CHECK(std::abs(c2.s + 33) <= 0.1); CHECK(std::abs(c2.i + 33) <= 0.1);
        CHECK(std::abs(c3.i + 23) <= 0.1); CHECK(std::abs(c4.i + 23) <= 0.1); CHECK(std::abs(c5.i + 23) <= 0.1);
        // 3341 case 9: -20 dBFS for 1.34 s / -30 dBFS for 1.66 s, x5 -> short-term stays at -23 after the first 3 s
        std::vector<double> c9; for (int k = 0; k < 6; ++k) { auto s = segments(fs, {{-20, 1.34}, {-30, 1.66}}); c9.insert(c9.end(), s.begin(), s.end()); }
        peq::LoudnessMeter lm; lm.prepare(fs, 2); double lo = 0, hi = -200;
        for (size_t s = 0; s < c9.size(); s += 480) { const int n = int(std::min<size_t>(480, c9.size() - s)); const double* ch[2] = {c9.data() + s, c9.data() + s};
            lm.process(ch, 2, n); if (double(s) / fs > 3.5) { lo = std::min(lo, lm.shortTerm.load()); hi = std::max(hi, lm.shortTerm.load()); } }
        std::printf("        case9 short-term %.2f .. %.2f\n", lo, hi);
        CHECK(std::abs(lo + 23) <= 0.1); CHECK(std::abs(hi + 23) <= 0.1);
        // 3342 LRA cases 1-4
        const auto r1 = meter(fs, segments(fs, {{-20, 20}, {-30, 20}})), r2 = meter(fs, segments(fs, {{-20, 20}, {-15, 20}}));
        const auto r3 = meter(fs, segments(fs, {{-40, 20}, {-20, 20}})), r4 = meter(fs, segments(fs, {{-50, 20}, {-35, 20}, {-20, 20}, {-35, 20}, {-50, 20}}));
        std::printf("        LRA case1 %.2f (10) case2 %.2f (5) case3 %.2f (20) case4 %.2f (15)\n", r1.lra, r2.lra, r3.lra, r4.lra);
        CHECK(std::abs(r1.lra - 10) <= 1); CHECK(std::abs(r2.lra - 5) <= 1); CHECK(std::abs(r3.lra - 20) <= 1); CHECK(std::abs(r4.lra - 15) <= 1);
    }
    // true peak: -6 dBFS sine at fs/4 sampled at 45 degrees (sample peaks -9 dBFS) -> -6.02 dBTP (3341 tolerance -0.4 / +0.2)
    const double fs = 48000; std::vector<double> t(48000); for (size_t i = 0; i < t.size(); ++i) t[i] = 0.5 * std::sin(kPi / 2 * double(i) + kPi / 4);
    peq::LoudnessMeter lm; lm.prepare(fs, 2); const double* ch[2] = {t.data(), t.data()}; lm.process(ch, 2, int(t.size()));
    std::printf("true peak of a -6.02 dBFS fs/4 sine at 45 deg: %.3f dBTP\n", lm.truePeakDb.load());
    CHECK(lm.truePeakDb.load() >= -6.02 - 0.4); CHECK(lm.truePeakDb.load() <= -6.02 + 0.2);
}

TEST_CASE("L8 dither: TPDF statistics and noise-shaping spectra", "[dither]") {
    const double fs = 48000; const int n = 1 << 17; const double q = std::pow(2.0, -15);
    for (int shaping = 0; shaping < 3; ++shaping) {
        CeilingParams p; p.ceilingDb = 0; p.ditherBits = 16; p.noiseShaping = shaping;
        std::vector<double> x = sine(fs, 997, 0.01, n);   // -40 dBFS, no limiting
        CeilingEngine e; e.prepare(fs, 512, 2); const int lat = e.latencyFor(p);
        const auto out = run(fs, p, St{x, x});
        std::vector<double> err; for (int i = lat + 4096; i < n; ++i) err.push_back(out.L[size_t(i)] - x[size_t(i - lat)]);
        bool onGrid = true; for (int i = lat + 4096; i < n; ++i) { const double v = out.L[size_t(i)] / q; onGrid &= std::abs(v - std::round(v)) < 1e-6; }
        double mean = 0, var = 0, mx = 0; for (double v : err) { mean += v; mx = std::max(mx, std::abs(v)); } mean /= double(err.size());
        for (double v : err) var += (v - mean) * (v - mean); var /= double(err.size());
        // spectrum of the error in octave-ish bands vs |NTF|^2
        const int N = 1 << 16; peq::FFT f(16); std::vector<std::complex<double>> X(static_cast<size_t>(N));
        for (int i = 0; i < N; ++i) { const double w = 2 * kPi * i / N; X[size_t(i)] = err[size_t(i)] * (0.35875 - 0.48829 * std::cos(w) + 0.14128 * std::cos(2 * w) - 0.01168 * std::cos(3 * w)); }   // Blackman-Harris
        f.forward(X.data());
        const double* h = shaping == 1 ? std::array<double, 9>{1.623, -0.982, 0.109}.data() : nullptr; (void)h;
        static const double hm[3] = {1.623, -0.982, 0.109}, hs[9] = {2.412, -3.370, 3.937, -4.174, 3.353, -2.205, 1.281, -0.569, 0.0847};
        const double* hh = shaping == 1 ? hm : shaping == 2 ? hs : nullptr; const int hn = shaping == 1 ? 3 : shaping == 2 ? 9 : 0;
        double worst = 0, refOff = 0; int cnt = 0;
        std::vector<double> dev;
        for (double fc : {200.0, 1000.0, 3000.0, 6000.0, 10000.0, 14000.0, 18000.0, 22000.0}) {
            double pw = 0; int k0 = int(fc / 1.2 * N / fs), k1 = int(fc * 1.2 * N / fs);
            double nt = 0;
            for (int k = k0; k <= k1; ++k) {
                pw += std::norm(X[size_t(k)]);
                std::complex<double> ntf = 1.0; for (int j = 0; j < hn; ++j) ntf -= hh[j] * std::polar(1.0, -2 * kPi * k / N * (j + 1));
                nt += std::norm(ntf);
            }
            dev.push_back(10 * std::log10(pw / nt)); refOff += dev.back(); ++cnt;
        }
        refOff /= cnt; for (double d : dev) worst = std::max(worst, std::abs(d - refOff));
        std::printf("dither shaping %d: on 16-bit grid %d, error mean %.2e LSB, var %.3f LSB^2 (plain TPDF: 0.25), max |e| %.2f LSB, spectrum vs NTF within %.2f dB\n",
                    shaping, int(onGrid), mean / q, var / (q * q), mx / q, worst);
        CHECK(onGrid); CHECK(std::abs(mean / q) < 0.01);
        if (shaping == 0) { CHECK(std::abs(var / (q * q) - 0.25) < 0.01); CHECK(mx / q <= 1.5 + 1e-9); }
        CHECK(worst < 1.0);
    }
}

TEST_CASE("L10 unity gain and audition", "[unity]") {
    const double fs = 48000; const int n = int(fs * 2);
    const auto x = sine(fs, 440, 0.3, n);   // -10.5 dBFS
    CeilingParams p; p.gainDb = 6; p.unityGain = true;   // limiter does nothing (0.6 < 1), output matched -> identical to input
    CeilingEngine e; e.prepare(fs, 512, 2); const int lat = e.latencyFor(p);
    const auto o = run(fs, p, St{x, x});
    double m = 0; for (int i = lat + 4800; i < n; ++i) m = std::max(m, std::abs(o.L[size_t(i)] - x[size_t(i - lat)]));
    // audition: input - output; with 6 dB of limiting on a loud sine the delta is what was removed
    CeilingParams a; a.gainDb = 12; a.ceilingDb = 0;
    const auto loud = sine(fs, 440, 0.9, n);
    const auto lim = run(fs, a, St{loud, loud}); a.audition = true; const auto del = run(fs, a, St{loud, loud});
    double m2 = 0; for (int i = lat + 4800; i < n - 1000; ++i) m2 = std::max(m2, std::abs(lim.L[size_t(i)] + del.L[size_t(i)] - loud[size_t(i - e.latencyFor(a))] * std::pow(10.0, 0.6)));
    std::printf("unity gain: deviation %.1f dB; audition: limited + delta - gained input %.1f dB\n", 20 * std::log10(m + 1e-30), 20 * std::log10(m2 + 1e-30));
    CHECK(20 * std::log10(m + 1e-30) < -120); CHECK(20 * std::log10(m2 + 1e-30) < -120);
}

TEST_CASE("L9 THD+N report: 1 kHz sine at 1-6 dB gain reduction per style and oversampling", "[thd]") {
    const double fs = 48000; const int n = int(fs * 1.5);
    for (double ft : {50.0, 1000.0}) {
    std::printf("THD+N (dB rel. fundamental), %.0f Hz sine 0 dBFS + gain = GR\n%-12s", ft, "style");
    for (int os : {0, 2}) for (int gr : {1, 3, 6}) std::printf("  %dx/%ddB", 1 << os, gr);
    std::printf("\n");
    for (int st = 0; st < kNumStyles; ++st) {
        std::printf("%-12s", kStyles[st].name);
        for (int os : {0, 2}) for (int gr : {1, 3, 6}) {
            CeilingParams p; p.style = st; p.gainDb = gr; p.ceilingDb = 0; p.oversamplingLog2 = os;
            const auto x = sine(fs, ft, 1.0, n);
            const auto o = run(fs, p, St{x, x});
            // fit the fundamental over the last 0.5 s and measure the residual
            double s = 0, c = 0; const int a = n - int(0.5 * fs);
            for (int i = a; i < n; ++i) { s += o.L[size_t(i)] * std::sin(2 * kPi * ft * i / fs); c += o.L[size_t(i)] * std::cos(2 * kPi * ft * i / fs); }
            s *= 2.0 / (n - a); c *= 2.0 / (n - a);
            double res = 0, fund = 0;
            for (int i = a; i < n; ++i) { const double f1 = s * std::sin(2 * kPi * ft * i / fs) + c * std::cos(2 * kPi * ft * i / fs); res += (o.L[size_t(i)] - f1) * (o.L[size_t(i)] - f1); fund += f1 * f1; }
            const double thd = 10 * std::log10(res / fund + 1e-30);
            std::printf("  %8.1f", thd);
            CHECK(std::isfinite(thd));
        }
        std::printf("\n");
    }
    }
}

TEST_CASE("style report: loudness, crest, gain-reduction movement per style", "[styles]") {
    const double fs = 48000;
    for (int kind : {1, 2}) {
        std::printf("%s at +8 dB gain, ceiling -1 dBFS\n%-12s %9s %9s %9s %9s\n", kind == 1 ? "drum loop" : "full mix", "style", "I LUFS", "crest dB", "GR mean", "GR std");
        const auto m = material(fs, kind);
        for (int st = 0; st < kNumStyles; ++st) {
            CeilingParams p; p.style = st; p.gainDb = 8; p.ceilingDb = -1;
            CeilingEngine e; e.prepare(fs, 512, 2); e.setParams(p);
            auto L = m.L, R = m.R; std::vector<float> gr; int read = 0;
            for (size_t s = 0; s < L.size(); s += 512) {
                const int n = int(std::min<size_t>(512, L.size() - s)); double* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, n);
                for (const int w = e.histWrite.load(); read < w; ++read) gr.push_back(e.hist[size_t(read % CeilingEngine::kHist)].gr);
            }
            double gm = 0, gs = 0; const size_t a = gr.size() / 4; for (size_t i = a; i < gr.size(); ++i) gm += gr[i]; gm /= double(gr.size() - a);
            for (size_t i = a; i < gr.size(); ++i) gs += (gr[i] - gm) * (gr[i] - gm); gs = std::sqrt(gs / double(gr.size() - a));
            double pk = 0, ms = 0; for (size_t i = L.size() / 4; i < L.size(); ++i) { pk = std::max(pk, std::abs(L[i])); ms += L[i] * L[i]; } ms /= double(L.size() - L.size() / 4);
            std::printf("%-12s %9.2f %9.2f %9.2f %9.2f\n", kStyles[st].name, e.loudness.integratedNow(), 20 * std::log10(pk / std::sqrt(ms)), gm, gs);
            CHECK(20 * std::log10(pk) <= -1.0 + 1e-6);
        }
    }
}
