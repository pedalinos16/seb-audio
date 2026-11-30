#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdio>
#include "PlosiveEngine.h"
#include "TestSignals.h"
using namespace fixplosive;
using namespace fixtest;

namespace {
constexpr double fs = 48000;
struct Burst { size_t start, len; };
// 2nd-order Butterworth low-pass twice (LR4) for measuring the LF band
Vec lowBand(const Vec& x, double fc) {
    Vec y(x); const double w = std::tan(kPi * fc / fs), q = std::sqrt(0.5), k = 1 / q;
    for (int st = 0; st < 2; ++st) {
        double s1 = 0, s2 = 0; const double a1 = 1 / (1 + w * (w + k)), a2 = w * a1, a3 = w * a2;
        for (auto& v : y) { const double v3 = v - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2 * v1 - s1; s2 = 2 * v2 - s2; v = v2; }
    }
    return y;
}
double bandPower(const Vec& x, size_t a, size_t b) { return energy(x, a, b) / double(b - a); }
Vec speech(double sec, unsigned seed) {   // synthetic voice at a realistic level: peak -6 dBFS
    auto v = voice(fs, sec, seed); double pk = 1e-12; for (auto q : v) pk = std::max(pk, std::abs(q)); for (auto& q : v) q *= 0.5 / pk; return v;
}
// band power helper (2nd-order high-pass + LR4 low-pass)
Vec band(const Vec& x, double lo, double hi) {
    Vec y = lowBand(x, hi); const double w = std::tan(kPi * lo / fs), k = std::sqrt(2.0); double s1 = 0, s2 = 0; const double a1 = 1 / (1 + w * (w + k)), a2 = w * a1, a3 = w * a2;
    for (auto& v : y) { const double v3 = v - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2 * v1 - s1; s2 = 2 * v2 - s2; v = v - k * v1 - v2; }
    return y;
}
// voice with pops every ~1.5 s. Real pops hit hard: their 20-80 Hz power is about as loud as the voice itself
// (150 Hz-3 kHz power over the pop) - here -6..+6 dB - and so far (> 10 dB) above the voice's own LF background
Vec withPops(const Vec& clean, std::vector<Burst>& bursts, unsigned seed, Vec* popsOnly = nullptr) {
    std::mt19937 rng(seed); std::uniform_real_distribution<double> U(0, 1);
    Vec x(clean); if (popsOnly) popsOnly->assign(clean.size(), 0.0);
    const Vec vb = band(clean, 150, 3000);
    for (size_t pos = size_t(0.8 * fs); pos + size_t(0.2 * fs) < x.size(); pos += size_t((1.2 + 0.6 * U(rng)) * fs)) {
        const double ms = 10 + 70 * U(rng); auto p = plosive(fs, ms, unsigned(pos));
        const Vec plf = band(p, 20, 80);
        const double pv = std::max(bandPower(vb, pos, pos + p.size()), 0.3 * bandPower(vb, 0, vb.size())), pp = bandPower(plf, 0, plf.size());   // in a pause: relative to the voice's average level
        const double g = std::sqrt(pv * std::pow(10.0, (-6 + 12 * U(rng)) / 10) / pp);
        for (size_t i = 0; i < p.size(); ++i) { x[pos + i] += g * p[i]; if (popsOnly) (*popsOnly)[pos + i] += g * p[i]; }
        bursts.push_back({ pos, p.size() });
    }
    return x;
}
Vec run(PlosiveEngine& e, const Vec& in, int block = 512) {
    Vec y(in);
    for (size_t s = 0; s < y.size(); s += size_t(block)) { double* ch[1] = { y.data() + s }; e.process(ch, 1, int(std::min<size_t>(size_t(block), y.size() - s))); }
    return y;
}
}

TEST_CASE("P1: detects plosive pops on speech, few false alarms", "[plosive]") {
    const double sec = 60; const auto clean = speech(sec, 7);
    std::vector<Burst> bursts; const auto x = withPops(clean, bursts, 11);
    PlosiveEngine e; e.prepare(fs, 512, 1); e.setParams(Params {}); e.reset();
    std::vector<float> trace; trace.reserve(x.size()); e.gainTrace = &trace;
    run(e, x); const int D = e.latencySamples();
    int hit = 0;
    for (auto& b : bursts) {
        float g = 1; for (size_t i = b.start + size_t(D); i < std::min(trace.size(), b.start + b.len + size_t(D)); ++i) g = std::min(g, trace[i]);
        if (20 * std::log10(g) < -3) ++hit;
    }
    const double recall = double(hit) / bursts.size();
    PlosiveEngine f; f.prepare(fs, 512, 1); f.setParams(Params {}); f.reset(); run(f, clean);
    const double fpPerMin = f.eventCount.load() / (sec / 60);
    std::printf("P1: %zu pops, recall %.1f %%, false alarms on clean speech %.1f / min, events with pops %d\n", bursts.size(), 100 * recall, fpPerMin, e.eventCount.load());
    CHECK(recall >= 0.9); CHECK(fpPerMin <= 1.0);
}

TEST_CASE("P2: LF inside pops reduced >= 10 dB, untouched outside", "[plosive]") {
    // the pops alone ride along through the identical (time-varying, linear) processing: their residual is exact
    const double sec = 40; const auto clean = speech(sec, 3);
    std::vector<Burst> bursts; Vec pops; const auto x = withPops(clean, bursts, 5, &pops);
    PlosiveEngine e; e.prepare(fs, 512, 2); e.setParams(Params {}); e.reset(); e.setAnalysisChannels(1);
    Vec y(x), pr(pops);
    for (size_t s = 0; s < y.size(); s += 512) { const int m = int(std::min<size_t>(512, y.size() - s)); double* ch[2] = { y.data() + s, pr.data() + s }; e.process(ch, 2, m); }
    const size_t D = size_t(e.latencySamples());
    Vec xd(x.size(), 0.0), pd(x.size(), 0.0); for (size_t i = D; i < x.size(); ++i) { xd[i] = x[i - D]; pd[i] = pops[i - D]; }
    const auto lp = lowBand(pd, 100), lr = lowBand(pr, 100);   // well inside the reduced band (limit 200 Hz)
    double in = 0, out = 0; std::vector<char> near(x.size(), 0);
    for (auto& b : bursts) {
        const size_t a = b.start + D, z = std::min(x.size(), b.start + b.len + D);
        in += energy(lp, a, z); out += energy(lr, a, z);
        for (size_t i = (a > size_t(0.02 * fs) ? a - size_t(0.02 * fs) : 0); i < std::min(x.size(), z + size_t(0.5 * fs)); ++i) near[i] = 1;   // + release tail
    }
    double ox = 0, oy = 0, diff = 0;
    for (size_t i = D; i < x.size(); ++i) if (!near[i]) { ox += xd[i] * xd[i]; oy += y[i] * y[i]; diff += (y[i] - xd[i]) * (y[i] - xd[i]); }
    const double redDb = 10 * std::log10(in / out), outsideDb = 10 * std::log10(oy / ox);
    std::printf("P2: pop LF (< 100 Hz) reduced by %.1f dB; outside pops level change %.4f dB, difference %.1f dB below the signal\n", redDb, outsideDb, 10 * std::log10(ox / (diff + 1e-30)));
    CHECK(redDb >= 10); CHECK(std::abs(outsideDb) < 0.1);
}

TEST_CASE("P3: latency, delta, bypass, modes, stability, CPU", "[plosive]") {
    PlosiveEngine e; e.prepare(fs, 512, 2);
    CHECK(e.latencySamples() == 864); CHECK(1000.0 * e.latencySamples() / fs <= 20.0);
    const auto clean = speech(20, 4); std::vector<Burst> b; const auto x = withPops(clean, b, 9);
    // delta + output = delayed input; bypass = delayed input
    Params p; p.deltaOnly = true; e.setParams(p); e.reset(); const auto d = run(e, x);
    p.deltaOnly = false; e.setParams(p); e.reset(); const auto y = run(e, x);
    const size_t D = size_t(e.latencySamples()); double err = 0, ref = 0;
    for (size_t i = D; i < x.size(); ++i) { err += (d[i] + y[i] - x[i - D]) * (d[i] + y[i] - x[i - D]); ref += x[i - D] * x[i - D]; }
    CHECK(err / ref < 1e-20);
    p.bypass = true; e.setParams(p); e.reset(); const auto bp = run(e, x); double be = 0; for (size_t i = D; i < x.size(); ++i) be = std::max(be, std::abs(bp[i] - x[i - D]));
    CHECK(be == 0.0);
    // strong mode reduces more than gentle; frequency limit 100 Hz leaves 150-200 Hz alone
    auto lfIn = [&](const Vec& v) { const auto l = lowBand(v, 200); double s = 0; for (auto& q : b) s += energy(l, q.start + D, q.start + q.len + D); return s; };
    Params g; e.setParams(g); e.reset(); const double eg = lfIn(run(e, x));
    Params st; st.mode = Mode::Strong; e.setParams(st); e.reset(); const double es = lfIn(run(e, x));
    std::printf("P3: LF energy in pops: gentle %.3g, strong %.3g\n", eg, es);
    CHECK(es < eg);
    // silence / DC / full-scale noise
    std::mt19937 rng(3); std::uniform_real_distribution<double> U(-1, 1);
    Vec L(size_t(4 * fs)), R(L.size()); for (size_t i = 0; i < L.size(); ++i) { L[i] = i < L.size() / 3 ? 0.0 : (i < 2 * L.size() / 3 ? 0.5 : U(rng)); R[i] = L[i]; }
    PlosiveEngine s; s.prepare(fs, 256, 2); s.setParams(Params {}); s.reset();
    for (size_t k = 0; k < L.size(); k += 256) { double* ch[2] = { L.data() + k, R.data() + k }; s.process(ch, 2, 256); }
    bool finite = true; double peak = 0; for (auto v : L) { finite &= std::isfinite(v); peak = std::max(peak, std::abs(v)); }
    CHECK(finite); CHECK(peak < 2.0);
    // CPU: stereo 48 kHz
    PlosiveEngine c; c.prepare(fs, 512, 2); c.setParams(Params {}); c.reset(); Vec A(x), B(x);
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t k = 0; k + 512 <= A.size(); k += 512) { double* ch[2] = { A.data() + k, B.data() + k }; c.process(ch, 2, 512); }
    const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 20.0;
    std::printf("P3: CPU stereo %.2f %% of one core\n", 100 * cpu); CHECK(cpu < 0.02);
}
