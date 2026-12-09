#include "dsp/PressEngine.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>

using namespace press;
namespace {
constexpr double kPi = std::numbers::pi;
struct St { std::vector<double> L, R; };
St run(double fs, const PressParams& p, St in, int block = 256, const St* sc = nullptr) {
    PressEngine e; e.prepare(fs, block, 2); e.setParams(p);
    const int n = int(in.L.size());
    for (int s = 0; s < n; s += block) {
        const int m = std::min(block, n - s); double* ch[2] = {in.L.data() + s, in.R.data() + s};
        if (sc) { const double* q[2] = {sc->L.data() + s, sc->R.data() + s}; e.process(ch, 2, m, q, 2); } else e.process(ch, 2, m);
    }
    return in;
}
std::vector<double> sine(double fs, double f, double a, int n) { std::vector<double> x(static_cast<size_t>(n)); for (int i = 0; i < n; ++i) x[size_t(i)] = a * std::sin(2 * kPi * f * i / fs); return x; }
double toneDb(const std::vector<double>& y, double f, double fs, int a, int b) {
    double s = 0, c = 0; for (int i = a; i < b; ++i) { s += y[size_t(i)] * std::sin(2 * kPi * f * i / fs); c += y[size_t(i)] * std::cos(2 * kPi * f * i / fs); }
    return 20 * std::log10(2 * std::sqrt(s * s + c * c) / (b - a) + 1e-30);
}
// gain (dB) of a 1 kHz carrier over time, measured on 1 ms frames (carrier level known)
std::vector<double> gainTrace(const std::vector<double>& y, const std::vector<double>& x, double fs) {
    const int fr = int(fs / 1000); std::vector<double> g;
    for (int s = 0; s + fr <= int(y.size()); s += fr) {
        double a = 0, b = 0; for (int i = s; i < s + fr; ++i) { a += y[size_t(i)] * y[size_t(i)]; b += x[size_t(i)] * x[size_t(i)]; }
        g.push_back(10 * std::log10((a + 1e-30) / (b + 1e-30)));
    }
    return g;
}
} // namespace

TEST_CASE("P1 static curves match theory (all static styles, hard and soft knee, range, upward)", "[static]") {
    const double fs = 48000; const int n = int(fs * 2.5);
    struct C { double thr, ratio, knee, range, in; };
    const C cases[] = { {-20, 4, 0, 60, -10}, {-20, 4, 12, 60, -20}, {-30, 2, 24, 60, -24}, {-20, 8, 0, 6, -4}, {-24, 100, 0, 60, -12}, {-40, 3, 72, 60, -40} };
    for (int st = 0; st < kNumStyles; ++st) {
        if (kStyles[st].multiband) continue;   // TTM: verified separately
        double worst = 0;
        for (const auto& cc : cases) {
            PressParams p; p.style = st; p.thresholdDb = cc.thr; p.ratio = cc.ratio; p.kneeDb = cc.knee; p.rangeDb = cc.range;
            p.attackMs = 5; p.releaseMs = 300;
            if (kStyles[st].upward) { p.thresholdDb = cc.thr + 20; }
            const double a = std::pow(10.0, cc.in / 20.0);
            const auto x = sine(fs, 1000, a, n);
            const auto o = run(fs, p, St{x, x});
            const double meas = toneDb(o.L, 1000, fs, n - int(fs), n) - cc.in, theory = staticGain(p, cc.in);
            worst = std::max(worst, std::abs(meas - theory));
            if (std::abs(meas - theory) > 0.2) std::printf("   %s thr %g ratio %g knee %g range %g in %g: meas %+.3f theory %+.3f\n", kStyles[st].name, p.thresholdDb, cc.ratio, cc.knee, cc.range, cc.in, meas, theory);
        }
        std::printf("static %-10s worst deviation %.3f dB\n", kStyles[st].name, worst);
        // fast calibrated detectors ripple on a 1 kHz tone: the engine sits below the smooth theory curve (the display);
        // near-instantaneous detectors (< 1 ms, as fitted to the reference) ripple most, above all in feedback styles
        const bool instant = (kStyles[st].peakWeight < 0.5 && kStyles[st].rmsMs < 1.0) || (kStyles[st].peakWeight > 0.1 && kStyles[st].peakDecayMs < 1.0);
        // (near-instant detector: ripple on a 1 kHz tone puts the level up to ~2.7 dB off the smooth static curve)
        CHECK(worst <= (instant ? 3.0 : 0.45));
    }
    // every style's static curve (calibrated per style) is monotonic within 0.1 dB: more input never gives (noticeably) less output
    for (int st = 0; st < kNumStyles; ++st) {
        if (kStyles[st].multiband || kStyles[st].upward) continue;
        PressParams a; a.style = st; a.thresholdDb = -30; a.ratio = 4; a.kneeDb = 0;
        double prev = -1e9;
        for (double L = -60; L <= 0; L += 0.5) { const double out = L + staticGain(a, L); CHECK(out >= prev - 0.1); prev = out; }
    }
}

TEST_CASE("P2 step responses (+10 / -10 dB) per style", "[ballistics]") {
    const double fs = 48000; const int n = int(fs * 3), step = int(fs * 1), back = int(fs * 2);
    std::printf("%-10s %10s %10s %10s %10s\n", "style", "atk63 ms", "atk90 ms", "rel63 ms", "rel90 ms");
    for (int st = 0; st < kNumStyles; ++st) {
        if (kStyles[st].multiband || kStyles[st].upward) continue;
        PressParams p; p.style = st; p.thresholdDb = -30; p.ratio = 4; p.kneeDb = 0; p.attackMs = 10; p.releaseMs = 150;
        std::vector<double> x(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) x[size_t(i)] = (i >= step && i < back ? std::pow(10.0, -10.0 / 20) : std::pow(10.0, -20.0 / 20)) * std::sin(2 * kPi * 1000 * i / fs);
        const auto o = run(fs, p, St{x, x});
        const auto g = gainTrace(o.L, x, fs);
        const int s0 = step / int(fs / 1000), b0 = back / int(fs / 1000);
        const double gPre = g[size_t(s0 - 5)], gHi = g[size_t(b0 - 5)], gEnd = g.back();
        auto cross = [&](int from, double start, double end, double frac) {
            for (size_t k = size_t(from); k < g.size(); ++k) if ((end < start) ? g[k] <= start + frac * (end - start) : g[k] >= start + frac * (end - start)) return double(k - size_t(from)); return -1.0; };
        const double a63 = cross(s0, gPre, gHi, 0.632), a90 = cross(s0, gPre, gHi, 0.9), r63 = cross(b0, gHi, gEnd, 0.632), r90 = cross(b0, gHi, gEnd, 0.9);
        std::printf("%-10s %10.1f %10.1f %10.1f %10.1f   (GR %.1f -> %.1f dB)\n", kStyles[st].name, a63, a90, r63, r90, gPre, gHi);
        CHECK(a63 > 0); CHECK(r63 > 0);
        if (st == 0) {   // Clean (calibrated to the reference: release 150 ms reaches 63 % after ~45-80 ms)
            CHECK(a63 >= 4.0); CHECK(a63 <= 16.0); CHECK(r63 >= 30.0); CHECK(r63 <= 120.0);
        }
    }
}

TEST_CASE("P7 below the threshold the compressor is transparent; latency", "[transparent][latency]") {
    const double fs = 48000; const int n = int(fs);
    std::mt19937 r(5); std::normal_distribution<double> g(0, 0.01);
    std::vector<double> x(static_cast<size_t>(n)); for (auto& v : x) v = g(r);
    for (double laMax : {0.0, 5.0, 20.0}) {
        PressParams p; p.thresholdDb = -10; p.lookaheadMaxMs = laMax; p.lookaheadMs = laMax;
        PressEngine e; e.prepare(fs, 256, 2); const int lat = e.latencyFor(p);
        const auto o = run(fs, p, St{x, x});
        double m = 0; for (int i = lat + 100; i < n; ++i) m = std::max(m, std::abs(o.L[size_t(i)] - x[size_t(i - lat)]));
        std::printf("lookahead max %.0f ms: latency %d, null %.1f dB\n", laMax, lat, 20 * std::log10(m + 1e-30));
        CHECK(lat == int(std::lround(laMax * 48))); CHECK(20 * std::log10(m + 1e-30) < -120);
    }
}

// ------------------------------------------------------------------ phase C: side-chain EQ, stereo modes, external SC, hold, lookahead, auto release
namespace {
std::vector<double> add(std::vector<double> a, const std::vector<double>& b) { for (size_t i = 0; i < a.size(); ++i) a[i] += b[i]; return a; }
std::vector<double> neg(std::vector<double> a) { for (auto& v : a) v = -v; return a; }
}

TEST_CASE("P4 side-chain EQ shapes the detector", "[sceq]") {
    const double fs = 48000; const int n = int(fs * 2);
    const auto lo = sine(fs, 100, 0.5, n), hi = sine(fs, 2000, 0.02, n);
    const auto x = add(lo, hi);
    auto hiGain = [&](const PressParams& p) { const auto o = run(fs, p, St{x, x}); return toneDb(o.L, 2000, fs, n / 2, n) - toneDb(hi, 2000, fs, n / 2, n); };
    PressParams p; p.thresholdDb = -30; p.ratio = 10; p.kneeDb = 0;
    const double none = hiGain(p);
    p.sc[0].enabled = true; p.sc[0].type = ScType::LowCut; p.sc[0].freq = 600; p.sc[0].slope = 48;
    const double cut = hiGain(p);
    p.sc[0].type = ScType::BrickLow; const double brick = hiGain(p);
    p.sc[1].enabled = true; p.sc[1].type = ScType::Bell; p.sc[1].freq = 2000; p.sc[1].gainDb = 24; p.sc[1].q = 2;
    const double boost = hiGain(p);
    PressParams a; a.thresholdDb = -30; a.ratio = 10; a.kneeDb = 0; const double ref = hiGain(a);
    a.sc[0].enabled = true; a.sc[0].type = ScType::AllPass; a.sc[0].freq = 150; const double ap = hiGain(a);
    PressParams m = a; m.sc[0].type = ScType::LowCut; m.sc[0].freq = 600; m.sc[0].slope = 48; m.sc[0].placement = peq::StereoPlacement::Side;
    const double sideOnly = hiGain(m);   // the cut sits on the side channel only: the (mono) 100 Hz still triggers
    std::printf("SC EQ: 2 kHz tone gain: none %.2f, low cut %.2f, brickwall %.2f, + bell boost %.2f, all-pass %.2f (ref %.2f), side-only cut %.2f dB\n",
                none, cut, brick, boost, ap, ref, sideOnly);
    CHECK(none < -10); CHECK(std::abs(cut) < 0.1); CHECK(std::abs(brick) < 0.1); CHECK(boost < -1.0);
    CHECK(std::abs(ap - ref) < 0.3); CHECK(std::abs(sideOnly - none) < 0.3);
}

TEST_CASE("P4 stereo modes and link", "[stereo]") {
    const double fs = 48000; const int n = int(fs * 2);
    const auto loud = sine(fs, 1000, 0.5, n), quiet = sine(fs, 3000, 0.01, n);
    auto tone = [&](const std::vector<double>& y, double f, double ref) { return toneDb(y, f, fs, n / 2, n) - ref; };
    const double refQ = toneDb(quiet, 3000, fs, n / 2, n), refL = toneDb(loud, 1000, fs, n / 2, n);
    PressParams p; p.thresholdDb = -30; p.ratio = 10; p.kneeDb = 0;
    // L/R link
    p.link = 0; auto o = run(fs, p, St{loud, quiet}); const double rUnl = tone(o.R, 3000, refQ);
    p.link = 1; o = run(fs, p, St{loud, quiet}); const double rLnk = tone(o.R, 3000, refQ);
    // mid = loud 1 kHz (L = R), side = quiet 3 kHz (L = -R): left = loud + quiet, right = loud - quiet
    const auto L = add(loud, quiet), R = add(loud, neg(quiet));
    auto ms = [&](StereoMode m, double lnk) { PressParams q = p; q.stereo = m; q.link = lnk; const auto y = run(fs, q, St{L, R});
        std::vector<double> mid(static_cast<size_t>(n)), side(static_cast<size_t>(n)); for (int i = 0; i < n; ++i) { mid[size_t(i)] = 0.5 * (y.L[size_t(i)] + y.R[size_t(i)]); side[size_t(i)] = 0.5 * (y.L[size_t(i)] - y.R[size_t(i)]); }
        return std::pair { tone(mid, 1000, refL), tone(side, 3000, refQ) }; };
    const auto msU = ms(StereoMode::MidSide, 0), mO = ms(StereoMode::MidOnly, 1), sO = ms(StereoMode::SideOnly, 1);
    const auto m2s = ms(StereoMode::MidToSide, 1), s2m = ms(StereoMode::SideToMid, 1);
    std::printf("link: quiet right %.2f (unlinked) / %.2f dB (linked)\n", rUnl, rLnk);
    std::printf("M/S unlinked: mid %.2f side %.2f | mid only: %.2f / %.2f | side only: %.2f / %.2f | M>S: %.2f / %.2f | S>M: %.2f / %.2f dB\n",
                msU.first, msU.second, mO.first, mO.second, sO.first, sO.second, m2s.first, m2s.second, s2m.first, s2m.second);
    CHECK(std::abs(rUnl) < 0.05); CHECK(rLnk < -10);
    CHECK(msU.first < -10); CHECK(std::abs(msU.second) < 0.05);
    CHECK(mO.first < -10); CHECK(std::abs(mO.second) < 0.05);
    CHECK(std::abs(sO.first) < 0.05); CHECK(std::abs(sO.second) < 0.05);   // the side is quiet (below threshold)
    CHECK(std::abs(m2s.first) < 0.05); CHECK(m2s.second < -10);              // loud mid ducks the side
    CHECK(std::abs(s2m.first) < 0.05); CHECK(std::abs(s2m.second) < 0.05);  // quiet side: no action
}

TEST_CASE("P4 external side chain", "[sidechain]") {
    const double fs = 48000; const int n = int(fs * 2);
    const auto main = sine(fs, 1000, 0.01, n), key = sine(fs, 1000, 0.5, n), z = sine(fs, 1000, 0.0, n);
    PressParams p; p.thresholdDb = -30; p.ratio = 10; p.kneeDb = 0; p.sidechain = true;
    St k{key, key}, s{z, z};
    const auto a = run(fs, p, St{main, main}, 256, &k), b = run(fs, p, St{main, main}, 256, &s);
    const double ra = toneDb(a.L, 1000, fs, n / 2, n) + 40, rb = toneDb(b.L, 1000, fs, n / 2, n) + 40;
    std::printf("external side chain: loud key %.2f dB, silent key %.3f dB\n", ra, rb);
    CHECK(ra < -15); CHECK(std::abs(rb) < 0.05);
}

TEST_CASE("P3 hold, lookahead, auto release", "[hold][lookahead][autorelease]") {
    const double fs = 48000; const int n = int(fs * 2), step = int(fs);
    std::vector<double> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) x[size_t(i)] = (i < step ? 0.5 : 0.05) * std::sin(2 * kPi * 1000 * i / fs);
    auto gainAt = [&](const PressParams& p, double ms) { const auto o = run(fs, p, St{x, x}); const auto g = gainTrace(o.L, x, fs); return g[size_t(step / 48 + int(ms))]; };
    PressParams p; p.thresholdDb = -30; p.ratio = 10; p.kneeDb = 0; p.releaseMs = 50;
    const double noHold = gainAt(p, 60) - gainAt(p, -5);
    p.holdMs = 100; const double hold = gainAt(p, 60) - gainAt(p, -5), after = gainAt(p, 250) - gainAt(p, -5);
    std::printf("hold: gain recovered 60 ms after the drop: %.2f dB without hold, %.2f dB with 100 ms hold (%.2f dB at 250 ms)\n", noHold, hold, after);
    CHECK(noHold > 3); CHECK(hold < 0.5); CHECK(after > 5);
    // lookahead: reduction before the onset of a loud burst
    std::vector<double> y(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) y[size_t(i)] = (i < step ? 0.01 : 0.5) * std::sin(2 * kPi * 1000 * i / fs);
    for (double la : {0.0, 5.0}) {
        PressParams q; q.thresholdDb = -30; q.ratio = 10; q.kneeDb = 0; q.attackMs = 1; q.lookaheadMaxMs = 5; q.lookaheadMs = la;
        PressEngine e; e.prepare(fs, 256, 2); const int lat = e.latencyFor(q);
        const auto o = run(fs, q, St{y, y});
        double a = 0, b = 0; for (int i = step - 96; i < step; ++i) { a += o.L[size_t(i + lat)] * o.L[size_t(i + lat)]; b += y[size_t(i)] * y[size_t(i)]; }
        const double g = 10 * std::log10(a / b);
        std::printf("lookahead %.0f ms (max 5, latency %d): gain in the 2 ms before the onset %.2f dB\n", la, lat, g);
        if (la > 0) CHECK(g < -3.0); else CHECK(std::abs(g) < 0.1);
    }
    // auto release: percussive material releases faster than sustained material
    auto releaseTime = [&](bool percussive, bool autoRel) {
        std::vector<double> z(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            const double t = double(i) / fs;
            const double loudEnv = percussive ? std::exp(-std::fmod(t, 0.125) * 40) : 1.0;
            z[size_t(i)] = (i < step ? 0.6 * loudEnv : 0.02) * std::sin(2 * kPi * 1000 * i / fs);
        }
        PressParams q; q.thresholdDb = -30; q.ratio = 4; q.kneeDb = 0; q.releaseMs = 200; q.autoRelease = autoRel;
        const auto o = run(fs, q, St{z, z}); const auto g = gainTrace(o.L, z, fs);
        const double g0 = g[size_t(step / 48 + 2)], gEnd = g.back();
        for (size_t k = size_t(step / 48 + 2); k < g.size(); ++k) if (g[k] >= g0 + 0.632 * (gEnd - g0)) return double(k) - step / 48.0;
        return -1.0;
    };
    const double tSus = releaseTime(false, true), tPerc = releaseTime(true, true), mSus = releaseTime(false, false), mPerc = releaseTime(true, false);
    std::printf("auto release (release 200 ms): 63 %% recovery after sustained %.0f ms (manual %.0f), after percussive %.0f ms (manual %.0f)\n", tSus, mSus, tPerc, mPerc);
    // calibrated to the reference: auto release lengthens the release on sustained material and shortens it on percussive material
    CHECK(tSus > mSus); CHECK(tPerc < mPerc); CHECK(tSus / mSus > 1.2 * (tPerc / mPerc));
}

// ------------------------------------------------------------------ phase D: TTM, character, oversampling, THD, latency, automation
namespace {
double harmonicDb(const std::vector<double>& y, double f, double fs, int a, int b) { return toneDb(y, f, fs, a, b); }
int ttmStyle() { for (int s = 0; s < kNumStyles; ++s) if (kStyles[s].multiband) return s; return 0; }
}

TEST_CASE("TTM: three-band downward + upward compression", "[ttm]") {
    const double fs = 48000; const int n = int(fs * 3);
    const auto low = sine(fs, 60, 0.5, n), high = sine(fs, 8000, 0.001, n);   // loud bass, very quiet top
    PressParams p; p.style = ttmStyle(); p.thresholdDb = -24; p.ratio = 4; p.rangeDb = 24;
    const auto o = run(fs, p, St{add(low, high), add(low, high)});
    const double gl = harmonicDb(o.L, 60, fs, 2 * n / 3, n) - harmonicDb(low, 60, fs, 2 * n / 3, n);
    const double gh = harmonicDb(o.L, 8000, fs, 2 * n / 3, n) - harmonicDb(high, 8000, fs, 2 * n / 3, n);
    std::printf("TTM: loud 60 Hz %.2f dB, quiet 8 kHz %+.2f dB (independent bands: down and up at the same time)\n", gl, gh);
    CHECK(gl < -6.0); CHECK(gh > 6.0);
}

TEST_CASE("character modes: harmonic signatures, oversampling reduces aliasing", "[character]") {
    const double fs = 48000; const int n = int(fs * 1.5);
    const auto x = sine(fs, 1000, 0.5, n);
    double h2[4], h3[4];
    for (int ch = 1; ch <= 3; ++ch) {
        PressParams p; p.thresholdDb = 0; p.character = Character(ch); p.driveDb = 12;
        const auto o = run(fs, p, St{x, x});
        const double f1 = harmonicDb(o.L, 1000, fs, n / 2, n);
        h2[ch] = harmonicDb(o.L, 2000, fs, n / 2, n) - f1; h3[ch] = harmonicDb(o.L, 3000, fs, n / 2, n) - f1;
        std::printf("character %-6s drive 12 dB, 1 kHz -6 dBFS: H2 %.1f dB, H3 %.1f dB\n", kCharacters[ch].name, h2[ch], h3[ch]);
    }
    CHECK(h2[1] > h3[1]);   // tube: even harmonics dominate
    CHECK(h3[2] > h2[2]);   // diode: odd harmonics dominate
    // aliasing: diode, 7 kHz: 7th harmonic (49 kHz) folds to 1 kHz, 5th (35 kHz) to 13 kHz
    const auto hf = sine(fs, 7000, 0.5, n);
    double alias[2];
    for (int k = 0; k < 2; ++k) {
        PressParams p; p.thresholdDb = 0; p.character = Character::Diode; p.driveDb = 18; p.oversamplingLog2 = k ? 2 : 0;
        const auto o = run(fs, p, St{hf, hf});
        const double f1 = harmonicDb(o.L, 7000, fs, n / 2, n);
        alias[k] = std::max(harmonicDb(o.L, 1000, fs, n / 2, n), harmonicDb(o.L, 13000, fs, n / 2, n)) - f1;
    }
    std::printf("aliasing (diode, 18 dB drive, 7 kHz): 1x %.1f dB, 4x %.1f dB\n", alias[0], alias[1]);
    CHECK(alias[1] < alias[0] - 20);
}

TEST_CASE("THD+N report per style and character, 1x and 4x", "[thd]") {
    const double fs = 48000; const int n = int(fs * 1.2);
    auto thd = [&](const PressParams& p, double inDb) {
        const auto x = sine(fs, 1000, std::pow(10.0, inDb / 20), n); const auto o = run(fs, p, St{x, x});
        const int a = n / 2; double s = 0, c = 0;
        for (int i = a; i < n; ++i) { s += o.L[size_t(i)] * std::sin(2 * kPi * 1000 * i / fs); c += o.L[size_t(i)] * std::cos(2 * kPi * 1000 * i / fs); }
        s *= 2.0 / (n - a); c *= 2.0 / (n - a); double res = 0, f = 0;
        for (int i = a; i < n; ++i) { const double v = s * std::sin(2 * kPi * 1000 * i / fs) + c * std::cos(2 * kPi * 1000 * i / fs); res += (o.L[size_t(i)] - v) * (o.L[size_t(i)] - v); f += v * v; }
        return 10 * std::log10(res / f + 1e-30);
    };
    std::printf("THD+N (dB), 1 kHz sine, threshold -20 dB, ratio 4, attack 10 ms, release 150 ms\n%-10s %8s %8s %8s\n", "style", "-20 dBFS", "-10", "0");
    for (int st = 0; st < kNumStyles; ++st) {
        PressParams p; p.style = st; p.thresholdDb = -20;
        const double a = thd(p, -20), b = thd(p, -10), c = thd(p, 0);
        std::printf("%-10s %8.1f %8.1f %8.1f\n", kStyles[st].name, a, b, c);
        CHECK(std::isfinite(a + b + c));
    }
    std::printf("%-22s %8s %8s %8s %8s\n", "character (Clean)", "1x -10", "1x 0", "4x -10", "4x 0");
    for (int ch = 0; ch < 4; ++ch) for (bool post : {false, true}) {
        if (ch == 0 && post) continue;
        PressParams p; p.thresholdDb = -20; p.character = Character(ch); p.driveDb = 12; p.charPost = post;
        double v[4]; int k = 0;
        for (int os : {0, 2}) { p.oversamplingLog2 = os; v[k++] = thd(p, -10); v[k++] = thd(p, 0); }
        std::printf("%-8s %-13s %8.1f %8.1f %8.1f %8.1f\n", kCharacters[ch].name, ch ? (post ? "post" : "pre") : "", v[0], v[1], v[2], v[3]);
    }
}

TEST_CASE("latency for every oversampling / lookahead setting (impulse lands at the reported latency)", "[latency]") {
    const double fs = 48000;
    for (int os = 0; os <= 5; ++os) for (double la : {0.0, 10.0}) {
        PressParams p; p.thresholdDb = 0; p.oversamplingLog2 = os; p.lookaheadMaxMs = la; p.lookaheadMs = la;
        PressEngine e; e.prepare(fs, 256, 2); const int lat = e.latencyFor(p);
        const int at = 2000, n = at + lat + 2000;
        std::vector<double> x(static_cast<size_t>(n), 0.0); x[size_t(at)] = 0.1;
        const auto o = run(fs, p, St{x, x});
        int pk = 0; for (int i = 0; i < n; ++i) if (std::abs(o.L[size_t(i)]) > std::abs(o.L[size_t(pk)])) pk = i;
        std::printf("os %2dx lookahead max %2.0f ms: latency %4d, impulse at +%d\n", 1 << os, la, lat, pk - at);
        CHECK(pk - at == lat);
    }
}

TEST_CASE("fast automation of every parameter: finite, bounded", "[mod]") {
    const double fs = 48000; const int n = int(fs * 3);
    std::mt19937 r(9); std::normal_distribution<double> g(0, 0.2);
    std::vector<double> L(static_cast<size_t>(n)), R(static_cast<size_t>(n)); for (int i = 0; i < n; ++i) { L[size_t(i)] = g(r); R[size_t(i)] = g(r); }
    PressEngine e; e.prepare(fs, 128, 2); PressParams p;
    double prev = 0, maxJump = 0;
    for (int s = 0; s < n; s += 128) {
        p.thresholdDb = -30 + 20 * std::sin(s * 1e-3); p.ratio = 1 + 20 * (0.5 + 0.5 * std::sin(s * 7e-4)); p.kneeDb = 36 * (0.5 + 0.5 * std::sin(s * 3e-4));
        p.attackMs = 0.01 + 50 * (0.5 + 0.5 * std::sin(s * 5e-4)); p.releaseMs = 10 + 1000 * (0.5 + 0.5 * std::sin(s * 2e-4));
        p.style = (s / 4800) % kNumStyles; p.character = Character((s / 9600) % 4); p.driveDb = 12; p.stereo = StereoMode((s / 7200) % 6);
        p.mix = 0.5 + 0.5 * std::sin(s * 1e-4); p.makeupDb = 6 * std::sin(s * 2e-4);
        p.sc[0].enabled = true; p.sc[0].type = ScType((s / 6000) % 11); p.sc[0].freq = 200 * std::pow(2.0, 3 * (0.5 + 0.5 * std::sin(s * 4e-4)));
        e.setParams(p); double* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, std::min(128, n - s));
    }
    for (int i = 0; i < n; ++i) { REQUIRE(std::isfinite(L[size_t(i)])); REQUIRE(std::abs(L[size_t(i)]) < 8.0); maxJump = std::max(maxJump, std::abs(L[size_t(i)] - prev)); prev = L[size_t(i)]; }
    std::printf("automation: max sample-to-sample step %.3f\n", maxJump);
}
