#include "dsp/BandsEngine.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>

using namespace bands;
namespace {
constexpr double kPi = std::numbers::pi;
struct St { std::vector<double> L, R; };
St run(double fs, const BandsParams& p, St in, int block = 256, const St* sc = nullptr) {
    BandsEngine e; e.prepare(fs, block, 2); e.setParams(p);
    const int n = int(in.L.size());
    for (int s = 0; s < n; s += block) {
        const int m = std::min(block, n - s); double* ch[2] = {in.L.data() + s, in.R.data() + s};
        if (sc) { const double* q[2] = {sc->L.data() + s, sc->R.data() + s}; e.process(ch, 2, m, q, 2); } else e.process(ch, 2, m);
    }
    return in;
}
std::vector<double> sine(double fs, double f, double a, int n) { std::vector<double> x(static_cast<size_t>(n)); for (int i = 0; i < n; ++i) x[size_t(i)] = a * std::sin(2 * kPi * f * i / fs); return x; }
std::vector<double> add(std::vector<double> a, const std::vector<double>& b) { for (size_t i = 0; i < a.size(); ++i) a[i] += b[i]; return a; }
std::vector<double> noise(int n, double a, unsigned seed = 1) { std::mt19937 r(seed); std::normal_distribution<double> g(0, a); std::vector<double> x(static_cast<size_t>(n)); for (auto& v : x) v = g(r); return x; }
double toneDb(const std::vector<double>& y, double f, double fs, int a, int b) {
    double s = 0, c = 0; for (int i = a; i < b; ++i) { s += y[size_t(i)] * std::sin(2 * kPi * f * i / fs); c += y[size_t(i)] * std::cos(2 * kPi * f * i / fs); }
    return 20 * std::log10(2 * std::sqrt(s * s + c * c) / (b - a) + 1e-30);
}
double nullDb(const std::vector<double>& y, const std::vector<double>& x, int d, int from) {
    double m = 0, r = 0; for (size_t i = size_t(from); i < y.size(); ++i) { m = std::max(m, std::abs(y[i] - x[i - size_t(d)])); r = std::max(r, std::abs(x[i])); }
    return 20 * std::log10(m / r + 1e-30);
}
BandsParams sixBands() {
    BandsParams p; const double e[] = {20, 120, 500, 2000, 6000, 12000, 20000};
    for (int b = 0; b < kMaxBands; ++b) { auto& s = p.bands[size_t(b)]; s.enabled = true; s.loHz = e[b]; s.hiHz = e[b + 1]; s.thresholdDb = 0; }
    return p;
}
} // namespace

TEST_CASE("B1 Dynamic Phase without gain change is an exact identity", "[null]") {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        const int n = int(fs);
        const auto x = add(noise(n, 0.05), sine(fs, 1000, 0.2, n));
        auto p = sixBands();   // threshold 0 dB, signal far below -> no gain change
        BandsEngine e; e.prepare(fs, 256, 2); CHECK(e.latencyFor(p) == 0);
        const auto out = run(fs, p, St{x, x});
        const double nl = nullDb(out.L, x, 0, 0);
        std::printf("fs %g: dynamic phase null %.1f dB\n", fs, nl);
        CHECK(nl < -120.0);
    }
}

TEST_CASE("B2 static curves match theory (steady sine inside a wide band)", "[static]") {
    const double fs = 48000; const int n = int(fs * 2);
    struct C { DynMode m; double thr, ratio, range, knee, inDb; };
    const C cases[] = {
        {DynMode::Compress, -20, 4, 30, 0, -10}, {DynMode::Compress, -20, 4, 30, 6, -20}, {DynMode::Compress, -20, 4, 5, 0, -10},
        {DynMode::Compress, -30, 2, 30, 12, -26}, {DynMode::Limit, -20, 1, 30, 0, -12},
        {DynMode::Expand, -20, 2, 30, 0, -30}, {DynMode::Expand, -20, 3, 12, 0, -30},
        {DynMode::Gate, -20, 1, 18, 0, -30}, {DynMode::Upward, -20, 2, 30, 0, -32}, {DynMode::Upward, -20, 4, 6, 0, -40}};
    for (const auto& c : cases) {
        BandsParams p; auto& s = p.bands[0];
        s.enabled = true; s.loHz = 500; s.hiHz = 16000; s.slope = 48; s.mode = c.m; s.thresholdDb = c.thr; s.ratio = c.ratio; s.rangeDb = c.range; s.kneeDb = c.knee;
        s.attackMs = 5; s.releaseMs = 50;
        const double a = std::pow(10.0, c.inDb / 20.0);
        const auto x = sine(fs, 2800, a, n);
        const auto out = run(fs, p, St{x, x});
        const double meas = toneDb(out.L, 2800, fs, n / 2, n) - c.inDb;
        const double theory = staticGain(s, c.inDb);
        std::printf("mode %d thr %g ratio %g range %g knee %g in %g: measured %+.3f dB, theory %+.3f dB\n", int(c.m), c.thr, c.ratio, c.range, c.knee, c.inDb, meas, theory);
        CHECK(std::abs(meas - theory) <= 0.2);
    }
}

TEST_CASE("B3 band isolation: 2-4 kHz band at -10 dB leaves a 200 Hz tone alone", "[isolation]") {
    const double fs = 48000; const int n = int(fs * 2);
    BandsParams p; auto& s = p.bands[0];
    s.enabled = true; s.loHz = 2000; s.hiHz = 4000; s.slope = 24; s.mode = DynMode::Compress; s.thresholdDb = -40; s.ratio = 100; s.rangeDb = 10; s.kneeDb = 0;
    const auto lo = sine(fs, 200, 0.3, n), hi = sine(fs, 2830, 0.3, n);
    const auto out = run(fs, p, St{add(lo, hi), add(lo, hi)});
    const double r200 = toneDb(out.L, 200, fs, n / 2, n) - toneDb(lo, 200, fs, n / 2, n);
    const double r2k8 = toneDb(out.L, 2830, fs, n / 2, n) - toneDb(hi, 2830, fs, n / 2, n);
    std::printf("isolation: 2.83 kHz %.2f dB, 200 Hz %.4f dB\n", r2k8, r200);
    CHECK(r2k8 < -8.0);
    CHECK(std::abs(r200) < 0.1);
}

TEST_CASE("B4 separate trigger range: detect 100 Hz, process 5 kHz", "[trigger]") {
    const double fs = 48000; const int n = int(fs * 2);
    BandsParams p; auto& s = p.bands[0];
    s.enabled = true; s.loHz = 4000; s.hiHz = 6500; s.mode = DynMode::Compress; s.thresholdDb = -30; s.ratio = 10; s.rangeDb = 12;
    const auto kick = sine(fs, 100, 0.5, n), top = sine(fs, 5000, 0.01, n);   // 5 kHz is far below threshold itself
    const auto x = add(kick, top);
    const auto own = run(fs, p, St{x, x});
    s.triggerSeparate = true; s.trigLoHz = 60; s.trigHiHz = 160;
    const auto trig = run(fs, p, St{x, x});
    const double rOwn = toneDb(own.L, 5000, fs, n / 2, n) - toneDb(top, 5000, fs, n / 2, n);
    const double rTrig = toneDb(trig.L, 5000, fs, n / 2, n) - toneDb(top, 5000, fs, n / 2, n);
    const double kickChange = toneDb(trig.L, 100, fs, n / 2, n) - toneDb(kick, 100, fs, n / 2, n);
    std::printf("trigger: 5 kHz own detection %.2f dB, triggered by 100 Hz %.2f dB, 100 Hz itself %.3f dB\n", rOwn, rTrig, kickChange);
    CHECK(std::abs(rOwn) < 0.1); CHECK(rTrig < -8.0); CHECK(std::abs(kickChange) < 0.1);
}

TEST_CASE("B5 lookahead: reduction before the onset, latency = max lookahead", "[lookahead]") {
    const double fs = 48000; const int n = int(fs), onset = n / 2;
    for (double la : {10.0, 0.0}) {
        BandsParams p; auto& s = p.bands[0];
        s.enabled = true; s.loHz = 1000; s.hiHz = 8000; s.mode = DynMode::Limit; s.thresholdDb = -30; s.rangeDb = 20; s.lookaheadMs = la; s.attackMs = 1;
        std::vector<double> x(static_cast<size_t>(n), 0.0);
        const auto bed = sine(fs, 3000, 0.01, n), hit = sine(fs, 3000, 0.5, n);
        for (int i = 0; i < n; ++i) x[size_t(i)] = i < onset ? bed[size_t(i)] : hit[size_t(i)];
        BandsEngine e; e.prepare(fs, 256, 2); const int lat = e.latencyFor(p);
        const auto out = run(fs, p, St{x, x});
        double before = 0, ref = 0;
        for (int i = onset - int(0.003 * fs); i < onset; ++i) { before += out.L[size_t(i + lat)] * out.L[size_t(i + lat)]; ref += x[size_t(i)] * x[size_t(i)]; }
        const double g = 10 * std::log10(before / ref);
        std::printf("lookahead %.0f ms: latency %d, gain in the 3 ms before onset %.2f dB\n", la, lat, g);
        CHECK(lat == int(std::lround(la * 1e-3 * fs)));
        if (la > 0) CHECK(g < -3.0); else CHECK(std::abs(g) < 0.1);
    }
}

TEST_CASE("B6 fast modulation: finite, bounded", "[mod]") {
    const double fs = 48000; const int n = int(fs * 2);
    BandsEngine e; e.prepare(fs, 128, 2);
    auto x = add(noise(n, 0.2), sine(fs, 300, 0.3, n)); auto L = x, R = x;
    auto p = sixBands();
    for (int s = 0; s < n; s += 128) {
        for (int b = 0; b < kMaxBands; ++b) {
            auto& q = p.bands[size_t(b)];
            q.mode = DynMode(b % 5); q.thresholdDb = -30 + 20 * std::sin(s * 0.001 + b); q.ratio = 1 + 8 * (0.5 + 0.5 * std::sin(s * 0.0007));
            q.loHz = 50 * std::pow(2.0, b * 1.3 + 0.5 * std::sin(s * 0.0003)); q.hiHz = q.loHz * 3; q.slope = 6 * (1 + b);
            q.lookaheadMs = (s / 4800) % 2 ? 5 : 0; q.stereo = StereoMode(b % 3); q.link = 0.5;
        }
        e.setParams(p); double* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, 128);
    }
    for (double v : L) { REQUIRE(std::isfinite(v)); REQUIRE(std::abs(v) < 20.0); }
}

// ------------------------------------------------------------------ phase C: linear and minimum phase
#include "dsp/FFT.h"
namespace {
std::vector<double> magResponseDb(const std::vector<double>& h) {   // |FFT| in dB, size N/2
    int o = 0; while ((1 << o) < int(h.size())) ++o;
    peq::FFT f(o); std::vector<std::complex<double>> X(size_t(1) << o);
    for (size_t i = 0; i < h.size(); ++i) X[i] = h[i];
    f.forward(X.data());
    std::vector<double> r(X.size() / 2); for (size_t k = 0; k < r.size(); ++k) r[k] = 20 * std::log10(std::abs(X[k]) + 1e-30);
    return r;
}
BandsParams sixBandsMode(PhaseMode m, int slope) { auto p = sixBands(); p.phase = m; for (auto& b : p.bands) b.slope = slope; return p; }
}

TEST_CASE("C1 Linear Phase without gain change: null and exact latency", "[linear]") {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        const int n = int(fs * 1.5);
        const auto x = add(noise(n, 0.05), sine(fs, 1000, 0.2, n));
        auto p = sixBandsMode(PhaseMode::Linear, 24);
        BandsEngine e; e.prepare(fs, 256, 2); const int lat = e.latencyFor(p);
        const auto out = run(fs, p, St{x, x});
        const double nl = nullDb(out.L, x, lat, lat + int(0.1 * fs));
        std::printf("fs %g: linear phase latency %d, null %.1f dB\n", fs, lat, nl);
        CHECK(nl < -100.0);
    }
}

TEST_CASE("C2 Minimum Phase without gain change: magnitude-flat sum", "[minimum]") {
    const double fs = 48000; const int n = 1 << 16;
    for (int slope : {6, 12, 24, 48}) {
        const int at = int(0.1 * fs);   // after the 20 ms structure fade-in
        std::vector<double> imp(size_t(n + at), 0.0); imp[size_t(at)] = 1.0;
        const auto out = run(fs, sixBandsMode(PhaseMode::Minimum, slope), St{imp, imp});
        const auto r = magResponseDb(std::vector<double>(out.L.begin() + at, out.L.end()));
        double dev = 0; for (size_t k = size_t(20.0 * n / fs); k < size_t(20000.0 * n / fs); ++k) dev = std::max(dev, std::abs(r[k]));
        std::printf("minimum phase slope %d: max deviation 20 Hz-20 kHz %.4f dB\n", slope, dev);
        CHECK(dev < 0.05);
    }
}

TEST_CASE("C3 static curve, isolation and band gain in linear / minimum phase", "[linear][minimum]") {
    const double fs = 48000; const int n = int(fs * 2);
    for (PhaseMode m : {PhaseMode::Linear, PhaseMode::Minimum}) {
        // static curve: compress 4:1, -20 dB threshold, input -10 dB at 2.8 kHz inside 500 Hz..16 kHz
        BandsParams p; p.phase = m; auto& s = p.bands[0];
        s.enabled = true; s.loHz = 500; s.hiHz = 16000; s.slope = 48; s.thresholdDb = -20; s.ratio = 4; s.kneeDb = 0; s.rangeDb = 30; s.attackMs = 5; s.releaseMs = 50;
        const auto x = sine(fs, 2800, std::pow(10.0, -0.5), n);
        const auto out = run(fs, p, St{x, x});
        const double meas = toneDb(out.L, 2800, fs, n / 2, n) + 10.0;
        // isolation: 2-4 kHz band at 10 dB GR, 24 dB/oct; 200 Hz must stay within 0.1 dB
        BandsParams q; q.phase = m; auto& t = q.bands[0];
        t.enabled = true; t.loHz = 2000; t.hiHz = 4000; t.slope = 24; t.thresholdDb = -40; t.ratio = 100; t.rangeDb = 10; t.kneeDb = 0;
        const auto lo = sine(fs, 200, 0.3, n), hi = sine(fs, 2830, 0.3, n);
        const auto o2 = run(fs, q, St{add(lo, hi), add(lo, hi)});
        const double r200 = toneDb(o2.L, 200, fs, n / 2, n) - toneDb(lo, 200, fs, n / 2, n);
        const double r2k8 = toneDb(o2.L, 2830, fs, n / 2, n) - toneDb(hi, 2830, fs, n / 2, n);
        // overlapping bands multiply: two static -6 dB bands (make-up gain only) overlapping 1-2 kHz -> -12 dB at 1.4 kHz
        BandsParams v; v.phase = m;
        for (int b = 0; b < 2; ++b) { auto& u = v.bands[size_t(b)]; u.enabled = true; u.thresholdDb = 0; u.gainDb = -6; u.slope = 48; }
        v.bands[0].loHz = 150; v.bands[0].hiHz = 6000; v.bands[1].loHz = 400; v.bands[1].hiHz = 12000;
        const auto tone = sine(fs, 1414, 0.1, n), far = sine(fs, 40, 0.1, n);
        const auto o3 = run(fs, v, St{add(tone, far), add(tone, far)});
        const double ov = toneDb(o3.L, 1414, fs, n / 2, n) - toneDb(tone, 1414, fs, n / 2, n);
        const double fr = toneDb(o3.L, 40, fs, n / 2, n) - toneDb(far, 40, fs, n / 2, n);
        std::printf("%s: static %+.3f dB (theory -7.5), isolation 200 Hz %.4f dB / 2.83 kHz %.2f dB, overlap %.2f dB, 40 Hz %.4f dB\n",
                    m == PhaseMode::Linear ? "linear " : "minimum", meas, r200, r2k8, ov, fr);
        CHECK(std::abs(meas + 7.5) < 0.2);
        CHECK(std::abs(r200) < 0.1); CHECK(r2k8 < -3.0);   // 1-octave band: the crossovers overlap at its centre
        CHECK(std::abs(ov + 12.0) < 0.2); CHECK(std::abs(fr) < 0.1);
    }
}

TEST_CASE("C4 processing-mode switching while running", "[switch]") {
    const double fs = 48000; const int n = int(fs * 3), blk = 256;
    BandsEngine e; e.prepare(fs, blk, 2);
    auto x = add(noise(n, 0.1), sine(fs, 220, 0.3, n)); auto L = x, R = x;
    auto p = sixBands(); for (auto& b : p.bands) b.thresholdDb = -30;
    for (int s = 0; s < n; s += blk) {
        p.phase = PhaseMode((s / int(0.4 * fs)) % 3);
        p.bands[2].loHz = 500 * std::pow(2.0, 0.5 * std::sin(s * 1e-4));   // moving edge (kernel redesign / LR retune)
        e.setParams(p); double* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, std::min(blk, n - s));
    }
    double mx = 0; for (double v : L) { REQUIRE(std::isfinite(v)); mx = std::max(mx, std::abs(v)); }
    CHECK(mx < 2.0);
    p.phase = PhaseMode::Linear; CHECK(e.latencyFor(p) == 2048 + 512);
    p.phase = PhaseMode::Minimum; CHECK(e.latencyFor(p) == 0);
}

TEST_CASE("C5 display response matches the processed magnitude in every mode", "[display]") {
    const double fs = 48000; const int n = int(fs * 2);
    for (PhaseMode m : {PhaseMode::Dynamic, PhaseMode::Linear, PhaseMode::Minimum}) {
        BandsParams p; p.phase = m; auto& s = p.bands[0];
        s.enabled = true; s.loHz = 400; s.hiHz = 3000; s.slope = 24; s.thresholdDb = 0; s.gainDb = -9;   // static band gain
        double worst = 0;
        for (double f : {150.0, 400.0, 900.0, 3000.0, 6000.0}) {
            const auto x = sine(fs, f, 0.1, n);
            const auto out = run(fs, p, St{x, x});
            const double meas = toneDb(out.L, f, fs, n / 2, n) + 20.0, disp = bandResponseDb(s, -9.0, f, m);
            worst = std::max(worst, std::abs(meas - disp));
        }
        std::printf("display vs measured, mode %d: worst %.3f dB\n", int(m), worst);
        CHECK(worst < 0.25);
    }
}

// ------------------------------------------------------------------ phase D: oversampling, side chain, M/S, link, mix
TEST_CASE("D1 oversampling: flat, exact latency and static curve at 2x / 4x in every mode", "[os]") {
    const double fs = 48000;
    for (int os : {1, 2}) for (PhaseMode m : {PhaseMode::Dynamic, PhaseMode::Linear, PhaseMode::Minimum}) {
        auto p = sixBandsMode(m, 24); p.oversampling = os;
        BandsEngine e; e.prepare(fs, 256, 2); const int lat = e.latencyFor(p);
        const int at = int(0.1 * fs), n = 1 << 15;
        std::vector<double> imp(size_t(n + at + lat), 0.0); imp[size_t(at)] = 1.0;
        const auto out = run(fs, p, St{imp, imp});
        int pk = 0; for (size_t i = 0; i < out.L.size(); ++i) if (std::abs(out.L[i]) > std::abs(out.L[size_t(pk)])) pk = int(i);
        const auto r = magResponseDb(std::vector<double>(out.L.begin() + at, out.L.begin() + at + n));
        double dev = 0; for (size_t k = size_t(20.0 * n / fs); k < size_t(20000.0 * n / fs); ++k) dev = std::max(dev, std::abs(r[k]));
        // static curve
        BandsParams q; q.phase = m; q.oversampling = os; auto& s = q.bands[0];
        s.enabled = true; s.loHz = 500; s.hiHz = 16000; s.slope = 48; s.thresholdDb = -20; s.ratio = 4; s.kneeDb = 0; s.attackMs = 5; s.releaseMs = 50;
        const int N = int(fs * 2); const auto x = sine(fs, 2800, std::pow(10.0, -0.5), N);
        const auto o2 = run(fs, q, St{x, x});
        const double meas = toneDb(o2.L, 2800, fs, N / 2, N) + 10.0;
        std::printf("os %dx mode %d: latency %d, impulse peak at +%d, flat within %.4f dB, static %+.3f dB\n", 1 << os, int(m), lat, pk - at, dev, meas);
        if (m != PhaseMode::Minimum) CHECK(pk - at == lat);   // minimum phase has no single "peak = delay"
        CHECK(dev < 0.05);
        CHECK(std::abs(meas + 7.5) < 0.2);
    }
}

TEST_CASE("D2 external side chain drives the band", "[sidechain]") {
    const double fs = 48000; const int n = int(fs * 2);
    BandsParams p; auto& s = p.bands[0];
    s.enabled = true; s.loHz = 500; s.hiHz = 4000; s.thresholdDb = -30; s.ratio = 10; s.rangeDb = 12; s.sidechain = true;
    const auto main = sine(fs, 1000, 0.01, n);     // -40 dB: below threshold by itself
    const auto key = sine(fs, 1000, 0.5, n), quiet = sine(fs, 1000, 0.0, n);
    St k{key, key}, z{quiet, quiet};
    const auto a = run(fs, p, St{main, main}, 256, &k), b = run(fs, p, St{main, main}, 256, &z);
    const double ra = toneDb(a.L, 1000, fs, n / 2, n) + 40, rb = toneDb(b.L, 1000, fs, n / 2, n) + 40;
    std::printf("side chain: loud key %.2f dB, silent key %.3f dB\n", ra, rb);
    CHECK(ra < -9.0); CHECK(std::abs(rb) < 0.05);
}

TEST_CASE("D3 Mid/Side band and stereo link", "[ms][link]") {
    const double fs = 48000; const int n = int(fs * 2);
    for (PhaseMode m : {PhaseMode::Dynamic, PhaseMode::Linear, PhaseMode::Minimum}) {
        BandsParams p; p.phase = m; auto& s = p.bands[0];
        s.enabled = true; s.loHz = 500; s.hiHz = 4000; s.thresholdDb = -30; s.ratio = 10; s.rangeDb = 12; s.stereo = StereoMode::Mid;
        const auto t = sine(fs, 1400, 0.3, n); std::vector<double> neg(t); for (auto& v : neg) v = -v;
        const auto mid = run(fs, p, St{t, t}), side = run(fs, p, St{t, neg});
        const double rm = toneDb(mid.L, 1400, fs, n / 2, n) - toneDb(t, 1400, fs, n / 2, n), rs = toneDb(side.L, 1400, fs, n / 2, n) - toneDb(t, 1400, fs, n / 2, n);
        // stereo link: loud left, quiet right
        BandsParams q; q.phase = m; auto& u = q.bands[0];
        u.enabled = true; u.loHz = 500; u.hiHz = 4000; u.thresholdDb = -30; u.ratio = 10; u.rangeDb = 12;
        const auto qt = sine(fs, 1400, 0.01, n);
        u.link = 0; const auto o0 = run(fs, q, St{t, qt});
        u.link = 1; const auto o1 = run(fs, q, St{t, qt});
        const double r0 = toneDb(o0.R, 1400, fs, n / 2, n) + 40, r1 = toneDb(o1.R, 1400, fs, n / 2, n) + 40;
        std::printf("mode %d: mid band on mid %.2f dB, on side %.3f dB; right channel link 0 %.3f dB, link 1 %.2f dB\n", int(m), rm, rs, r0, r1);
        CHECK(rm < -6.0); CHECK(std::abs(rs) < 0.05); CHECK(std::abs(r0) < 0.05); CHECK(r1 < -6.0);
    }
}

TEST_CASE("D4 mix 0 / 100 / 200 %", "[mix]") {
    const double fs = 48000; const int n = int(fs * 2);
    for (PhaseMode m : {PhaseMode::Dynamic, PhaseMode::Linear}) {
        BandsParams p; p.phase = m; auto& s = p.bands[0];
        s.enabled = true; s.loHz = 20; s.hiHz = 20000; s.thresholdDb = 0; s.gainDb = -6;   // static -6 dB everywhere
        const auto x = sine(fs, 700, 0.1, n);
        const double g = std::pow(10.0, -6.0 / 20.0);
        for (double mix : {0.0, 1.0, 2.0}) {
            p.mix = mix;
            const auto out = run(fs, p, St{x, x});
            const double meas = toneDb(out.L, 700, fs, n / 2, n) + 20, theory = 20 * std::log10(std::abs(1 + mix * (g - 1)));
            std::printf("mode %d mix %.0f %%: %+.3f dB (theory %+.3f)\n", int(m), mix * 100, meas, theory);
            CHECK(std::abs(meas - theory) < 0.05);
        }
    }
}

TEST_CASE("D5 oversampling switch while running", "[os]") {
    const double fs = 48000; const int n = int(fs * 3), blk = 300;
    BandsEngine e; e.prepare(fs, 512, 2);
    auto x = add(noise(n, 0.1), sine(fs, 220, 0.3, n)); auto L = x, R = x;
    auto p = sixBands(); for (auto& b : p.bands) { b.thresholdDb = -30; b.lookaheadMs = 3; }
    for (int s = 0; s < n; s += blk) {
        p.oversampling = (s / int(0.3 * fs)) % 3; p.phase = PhaseMode((s / int(0.7 * fs)) % 3);
        e.setParams(p); double* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, std::min(blk, n - s));
    }
    double mx = 0; for (double v : L) { REQUIRE(std::isfinite(v)); mx = std::max(mx, std::abs(v)); }
    CHECK(mx < 2.0);
}
