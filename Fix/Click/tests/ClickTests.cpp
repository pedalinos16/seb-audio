#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>
#include "ClickEngine.h"
using namespace fixclick;

namespace {
constexpr double fs = 48000;
std::mt19937 rng(11);
// uniform in [a, b) from two 32-bit draws, as libstdc++'s uniform_real_distribution computes it: the same test signals on
// every platform (std::uniform_real_distribution is implementation-defined; MSVC gave other signals)
double U(double a, double b) {
    const double lo = double(rng()), hi = double(rng());
    double c = (lo + hi * 4294967296.0) / 18446744073709551616.0;
    if (c >= 1.0) c = std::nextafter(1.0, 0.0);
    return a + (b - a) * c;
}

std::vector<double> music(int n) {   // chords + bass + soft noise
    std::vector<double> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double t = i / fs;
        x[size_t(i)] = 0.18 * std::sin(2 * std::numbers::pi * 110 * t) + 0.08 * (std::sin(2 * std::numbers::pi * 261.6 * t) + std::sin(2 * std::numbers::pi * 329.6 * t)
                       + std::sin(2 * std::numbers::pi * 392 * t)) * (0.6 + 0.4 * std::sin(2 * std::numbers::pi * 0.5 * t)) + 0.003 * U(-1, 1);
    }
    return x;
}
std::vector<double> voice(int n) {   // formant source with syllables
    std::vector<double> x(static_cast<size_t>(n)); double ph = 0, y1[4] {}, y2[4] {};
    const double F[4] = { 650, 1100, 2700, 3500 }, G[4] = { 1, 0.5, 0.25, 0.1 };
    for (int i = 0; i < n; ++i) {
        const double t = i / fs, f0 = 160 * (1 + 0.06 * std::sin(2 * std::numbers::pi * 0.7 * t));
        ph += 2 * std::numbers::pi * f0 / fs; const double src = std::sin(ph) > 0 ? 0.3 : -0.3;
        double v = 0;
        for (int k = 0; k < 4; ++k) {
            const double r = 0.975, c = 2 * r * std::cos(2 * std::numbers::pi * F[k] / fs);
            const double y = src + c * y1[k] - r * r * y2[k]; y2[k] = y1[k]; y1[k] = y; v += G[k] * y;
        }
        const double env = std::pow(std::max(0.0, std::sin(2 * std::numbers::pi * 2.5 * t)), 0.5);
        x[size_t(i)] = 0.02 * v * env + 0.0005 * U(-1, 1);
    }
    return x;
}
std::vector<double> drums(int n) {
    std::vector<double> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double t = i / fs, tk = std::fmod(t, 0.5), ts = std::fmod(t + 0.25, 1.0), th = std::fmod(t, 0.125);
        // one draw per statement: the order of two calls inside one expression differs between compilers
        const double snare = ts < 0.2 ? U(-1, 1) : 0.0, hiss = U(-1, 1);
        x[size_t(i)] = 0.6 * std::exp(-tk * 18) * std::sin(2 * std::numbers::pi * (50 * tk + 3 * (1 - std::exp(-tk * 40))))
                       + 0.35 * std::exp(-ts * 25) * snare + 0.08 * std::exp(-th * 80) * hiss;
    }
    return x;
}
struct Click { int pos, len; };
std::vector<Click> addClicks(std::vector<double>& x, int count, double amp0, double amp1, int len0, int len1, bool highpass, const std::vector<double>* gate = nullptr) {
    std::vector<Click> cl; const int n = int(x.size());
    while (int(cl.size()) < count) {
        const int pos = int(U(0.3 * fs, n - 0.3 * fs)), len = int(U(len0, len1 + 1));
        if (gate && std::abs((*gate)[size_t(pos)]) < 0.003) continue;   // mouth clicks happen while talking
        bool clash = false; for (auto& c : cl) if (std::abs(c.pos - pos) < 0.05 * fs) clash = true; if (clash) continue;
        const double mag = U(amp0, amp1), sign = U(0, 1) < 0.5 ? -1 : 1;   // fixed order of the two draws (see above)
        const double amp = mag * sign; double prev = 0;
        for (int i = 0; i < len; ++i) {
            double v = amp * std::exp(-3.0 * i / len) * (i == 0 ? 1.0 : U(-1, 1));
            if (highpass) { const double h = v - prev; prev = v; v = h; }
            x[size_t(pos + i)] += v;
        }
        cl.push_back({ pos, len });
    }
    return cl;
}
std::vector<double> run(ClickEngine& e, const std::vector<double>& x) {
    const int n = int(x.size()), lat = e.latencySamples();
    std::vector<double> buf(x); buf.resize(size_t(n + lat), 0.0);
    for (int s = 0; s < int(buf.size()); s += 512) { double* ch[1] = { buf.data() + s }; e.process(ch, 1, std::min(512, int(buf.size()) - s)); }
    return std::vector<double>(buf.begin() + lat, buf.begin() + lat + n);
}
double errDb(const std::vector<double>& a, const std::vector<double>& ref, const std::vector<Click>& cl, int margin) {
    double s = 0; for (auto& c : cl) for (int i = c.pos - margin; i < c.pos + c.len + margin; ++i) s += (a[size_t(i)] - ref[size_t(i)]) * (a[size_t(i)] - ref[size_t(i)]);
    return 10 * std::log10(s + 1e-30);
}
// error reduction over the clicks that were repaired (missed ones are counted by the recall)
double repairedGainDb(const ClickEngine& e, const std::vector<double>& x, const std::vector<double>& y, const std::vector<double>& ref, const std::vector<Click>& cl, int margin) {
    const int nev = std::min(e.eventWrite.load(), ClickEngine::kEvents); double b = 0, a = 0;
    for (auto& c : cl) {
        bool hit = false; for (int k = 0; k < nev; ++k) { const auto& ev = e.events[k]; if (ev.pos <= c.pos + c.len && ev.pos + ev.len >= c.pos) hit = true; }
        if (!hit) continue;
        for (int i = c.pos - margin; i < c.pos + c.len + margin; ++i) { b += (x[size_t(i)] - ref[size_t(i)]) * (x[size_t(i)] - ref[size_t(i)]); a += (y[size_t(i)] - ref[size_t(i)]) * (y[size_t(i)] - ref[size_t(i)]); }
    }
    return 10 * std::log10((b + 1e-30) / (a + 1e-30));
}
int detected(const ClickEngine& e, const std::vector<Click>& cl, int lat) {
    int hit = 0; const int nev = std::min(e.eventWrite.load(), ClickEngine::kEvents);
    for (auto& c : cl) for (int k = 0; k < nev; ++k) { const auto& ev = e.events[k]; if (ev.pos <= c.pos + c.len && ev.pos + ev.len >= c.pos) { ++hit; break; } }
    (void) lat; return hit;
}
}

TEST_CASE("Click: clean material passes bit-exact (delayed)", "[declick]") {
    rng.seed(11);
    for (auto* gen : { &music, &voice }) {
        ClickEngine e; e.prepare(fs, 512, 1); Params p; e.setParams(p); e.reset();
        const auto x = (*gen)(int(6 * fs)); const auto y = run(e, x);
        int diff = 0; for (size_t i = 0; i < x.size(); ++i) if (x[i] != y[i]) ++diff;
        std::printf("clean: %d repairs, %d samples changed\n", e.totalRepairs.load(), diff);
        CHECK(e.totalRepairs.load() == 0); CHECK(diff == 0);
    }
}

TEST_CASE("C1: clicks in music are found and repaired", "[declick]") {
    rng.seed(21);
    ClickEngine e; e.prepare(fs, 512, 1); Params p; e.setParams(p); e.reset();
    const auto clean = music(int(8 * fs)); auto x = clean;
    const auto cl = addClicks(x, 60, 0.15, 0.6, 1, 40, false);
    const auto y = run(e, x);
    const double before = errDb(x, clean, cl, 48), after = errDb(y, clean, cl, 48);
    const int hit = detected(e, cl, e.latencySamples());
    const double rep = repairedGainDb(e, x, y, clean, cl, 48);
    std::printf("music clicks: %d/%zu detected, %d repairs, error %.1f -> %.1f dB (%.1f dB better; %.1f dB over the repaired clicks)\n", hit, cl.size(), e.totalRepairs.load(), before, after, before - after, rep);
    CHECK(hit >= int(0.95 * cl.size())); CHECK(rep > 20.0);
    CHECK(e.totalRepairs.load() <= int(cl.size()) + 6);
}

TEST_CASE("C3: mouth clicks in a voice (mouth mode)", "[declick]") {
    rng.seed(31);
    ClickEngine e; e.prepare(fs, 512, 1); Params p; p.mode = Mode::Mouth; p.sensitivity = 6; p.maxLenMs = 5; e.setParams(p); e.reset();
    const auto clean = voice(int(8 * fs)); auto x = clean;
    const auto cl = addClicks(x, 40, 0.03, 0.08, 10, 60, true, nullptr);   // audible mouth clicks, while talking and in pauses
    const auto y = run(e, x);
    // audible = the click's high band (first difference) stands >= 6 dB above the voice's high band around it;
    // quieter clicks are masked by the voice and deliberately left alone - but nothing may get worse
    const int nev = std::min(e.eventWrite.load(), ClickEngine::kEvents);
    int audible = 0, hitAud = 0, worse = 0; double bA = 0, aA = 0;
    for (auto& c : cl) {
        double ec = 0, ev = 0, eb = 0, ea = 0;
        for (int i = c.pos; i < c.pos + c.len; ++i) { const double d = (x[size_t(i)] - clean[size_t(i)]) - (x[size_t(i - 1)] - clean[size_t(i - 1)]); ec += d * d; }
        for (int i = c.pos - 480; i < c.pos + c.len + 480; ++i) { const double d = clean[size_t(i)] - clean[size_t(i - 1)]; ev += d * d; }
        for (int i = c.pos - 48; i < c.pos + c.len + 48; ++i) { eb += std::pow(x[size_t(i)] - clean[size_t(i)], 2); ea += std::pow(y[size_t(i)] - clean[size_t(i)], 2); }
        if (ea > eb * 1.0001) ++worse;
        if (10 * std::log10((ec / c.len) / (ev / (c.len + 960) + 1e-20)) < 6) continue;
        ++audible; bA += eb; aA += ea;
        for (int k = 0; k < nev; ++k) if (e.events[k].pos <= c.pos + c.len && e.events[k].pos + e.events[k].len >= c.pos) { ++hitAud; break; }
    }
    const double red = 10 * std::log10(bA / (aA + 1e-30));
    std::printf("mouth clicks: %d of %zu audible (>= 6 dB above the voice's high band), %d of them repaired, error there -%.1f dB; %d repairs; %d clicks made worse\n",
                audible, cl.size(), hitAud, red, e.totalRepairs.load(), worse);
    CHECK(hitAud >= int(0.9 * audible)); CHECK(red >= 10.0); CHECK(worse == 0); CHECK(e.totalRepairs.load() <= int(cl.size()) + 5);
}

TEST_CASE("C2: drums are left (almost) alone", "[declick]") {
    rng.seed(41);
    ClickEngine e; e.prepare(fs, 512, 1); Params p; e.setParams(p); e.reset();
    const auto x = drums(int(8 * fs)); const auto y = run(e, x);
    double d = 0, s = 0; for (size_t i = 0; i < x.size(); ++i) { d += (y[i] - x[i]) * (y[i] - x[i]); s += x[i] * x[i]; }
    std::printf("drums: %d repairs in 8 s, change %.1f dB below the signal\n", e.totalRepairs.load(), 10 * std::log10(s / (d + 1e-30)));
    CHECK(e.totalRepairs.load() <= 16); CHECK(10 * std::log10(s / (d + 1e-30)) > 40.0);
}

TEST_CASE("C4: latency, stereo link and listen mode", "[declick]") {
    rng.seed(51);
    for (double rate : { 44100.0, 48000.0, 96000.0 }) {
        ClickEngine e; e.prepare(rate, 512, 2); e.setParams(Params {}); e.reset();
        std::vector<double> L(4096, 0.0), R(4096, 0.0); L[100] = 0.5; R[100] = 0.25;   // a lone impulse is a click
        std::vector<double> l2(L), r2(R); l2.resize(4096 + size_t(e.latencySamples())); r2.resize(l2.size());
        for (size_t s = 0; s < l2.size(); s += 256) { double* ch[2] = { l2.data() + s, r2.data() + s }; e.process(ch, 2, int(std::min<size_t>(256, l2.size() - s))); }
        CHECK(std::abs(l2[100 + size_t(e.latencySamples())]) < 0.05);   // removed, at the reported latency
        std::printf("fs %.0f: latency %d samples (%.1f ms)\n", rate, e.latencySamples(), 1000.0 * e.latencySamples() / rate);
    }
    ClickEngine e; e.prepare(fs, 512, 1); Params p; p.listen = Listen::Clicks; e.setParams(p); e.reset();
    const auto clean = music(int(3 * fs)); auto x = clean; const auto cl = addClicks(x, 10, 0.3, 0.5, 2, 10, false);
    const auto y = run(e, x);
    // (the hard cut at the very end of the test signal is a click too - it is repaired; leave it out here)
    double outside = 0; for (size_t i = 0; i + size_t(0.01 * fs) < y.size(); ++i) { bool near = false; for (auto& c : cl) if (int(i) > c.pos - 60 && int(i) < c.pos + c.len + 60) near = true; if (!near) outside = std::max(outside, std::abs(y[i])); }
    CHECK(outside == 0.0);   // listen: only the removed clicks are heard
}

TEST_CASE("C4: frequency skew - low, wide clicks are found more readily with negative skew", "[declick]") {
    rng.seed(61);
    const auto clean = music(int(6 * fs)); auto x = clean;
    // vinyl-like clicks: a short pulse smeared by a ~1 kHz low-pass, 1-3 ms long, fairly quiet
    std::vector<Click> cl;
    while (cl.size() < 30) {
        const int pos = int(U(0.3 * fs, x.size() - 0.3 * fs)); bool clash = false; for (auto& c : cl) if (std::abs(c.pos - pos) < 0.05 * fs) clash = true; if (clash) continue;
        const int len = int(U(0.002 * fs, 0.005 * fs)); const double amp = U(0.1, 0.3) * (U(0, 1) < 0.5 ? -1 : 1); double lp = 0;
        for (int i = 0; i < len; ++i) { const double v = i < 8 ? amp * U(0.5, 1) : 0.0; lp += 0.12 * (v - lp); x[size_t(pos + i)] += 6 * lp * std::exp(-3.0 * i / len); }
        cl.push_back({ pos, len });
    }
    int found[2] {};
    for (int k = 0; k < 2; ++k) {
        ClickEngine e; e.prepare(fs, 512, 1); Params p; p.skew = k == 0 ? 0.0 : -0.8; e.setParams(p); e.reset(); run(e, x);
        found[k] = detected(e, cl, e.latencySamples());
    }
    ClickEngine f; f.prepare(fs, 512, 1); Params pf; pf.skew = -0.8; f.setParams(pf); f.reset(); run(f, clean);   // and clean music stays untouched
    std::printf("skew: low clicks found %d / %zu with skew 0, %d with skew -0.8; repairs on the clean music at -0.8: %d\n", found[0], cl.size(), found[1], f.totalRepairs.load());
    CHECK(f.totalRepairs.load() == 0);
    CHECK(found[1] > found[0]);
}
