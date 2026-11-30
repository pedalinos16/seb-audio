#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdio>
#include "BreathEngine.h"
#include "TestSignals.h"
using namespace fixbreath;
using namespace fixtest;

namespace {
constexpr double fs = 48000;
struct Region { size_t start, len; double levelDb = 0; };
struct Scene { Vec x; std::vector<Region> breaths, sibilants, phrases; };
// phrases of synthetic speech (voiced syllables, peak -6 dBFS) with sibilants in them; between phrases a pause with a
// breath 10-22 dB below the voice level; noise floor -75 dBFS
Scene scene(double sec, unsigned seed) {
    std::mt19937 rng(seed); std::uniform_real_distribution<double> U(0, 1), N(-1, 1);
    Scene s; s.x.assign(size_t(sec * fs), 0.0);
    for (auto& v : s.x) v = 2.5e-4 * N(rng);
    size_t pos = size_t(0.3 * fs);
    while (pos + size_t(3 * fs) < s.x.size()) {
        const double plen = 1.5 + U(rng); auto v = voice(fs, plen, seed + unsigned(pos)); double pk = 1e-12, e = 0;
        for (auto q : v) { pk = std::max(pk, std::abs(q)); } for (auto& q : v) { q *= 0.5 / pk; e += q * q; }
        const double vrms = std::sqrt(e / v.size());
        for (size_t i = 0; i < v.size(); ++i) s.x[pos + i] += v[i];
        s.phrases.push_back({ pos, v.size(), 20 * std::log10(vrms) });
        // a sibilant in a syllable gap (the voice envelope is zero every 0.5 s)
        const size_t sp = pos + size_t((0.5 + 0.5 * std::floor(U(rng) * (plen - 0.6) / 0.5)) * fs) - size_t(0.06 * fs);
        auto sib = sibilant(fs, 120, unsigned(sp)); for (size_t i = 0; i < sib.size(); ++i) s.x[sp + i] += vrms * 0.7 * sib[i];
        s.sibilants.push_back({ sp, sib.size(), 20 * std::log10(vrms * 0.7) });
        pos += v.size() + size_t(0.15 * fs);
        const double blen = 250 + 250 * U(rng), bdb = 20 * std::log10(vrms) - 10 - 12 * U(rng);
        auto b = breath(fs, blen, unsigned(pos)); for (size_t i = 0; i < b.size(); ++i) s.x[pos + i] += std::pow(10.0, bdb / 20) * b[i];
        s.breaths.push_back({ pos, b.size(), bdb });
        pos += b.size() + size_t((0.15 + 0.2 * U(rng)) * fs);
    }
    return s;
}
Vec run(BreathEngine& e, const Vec& in, std::vector<float>* trace = nullptr) {
    Vec y(in); if (trace) { trace->clear(); trace->reserve(in.size()); e.gainTrace = trace; }
    for (size_t s = 0; s < y.size(); s += 512) { double* ch[1] = { y.data() + s }; e.process(ch, 1, int(std::min<size_t>(512, y.size() - s))); }
    e.gainTrace = nullptr; return y;
}
// level change (dB) of a region (aligned output vs input), core = middle part
double changeDb(const Vec& x, const Vec& y, const Region& r, size_t D, double core = 0.6) {
    const size_t a = r.start + size_t(r.len * (1 - core) / 2), b = r.start + size_t(r.len * (1 + core) / 2);
    double ex = 0, ey = 0; for (size_t i = a; i < b && i + D < y.size(); ++i) { ex += x[i] * x[i]; ey += y[i + D] * y[i + D]; }
    return 10 * std::log10((ey + 1e-30) / (ex + 1e-30));
}
}

TEST_CASE("B1: breaths lowered by the gain setting (+-2 dB); B2: voice and sibilants untouched", "[breath]") {
    const auto sc = scene(60, 3);
    BreathEngine e; e.prepare(fs, 512, 1); Params p; p.gainDb = -15; e.setParams(p); e.reset();
    const auto y = run(e, sc.x); const size_t D = size_t(e.latencySamples());
    int ok = 0; double worst = 0;
    for (auto& b : sc.breaths) { const double c = changeDb(sc.x, y, b, D); worst = std::max(worst, std::abs(c + 15)); ok += std::abs(c + 15) <= 2; }
    double vMax = 0, sMax = 0;
    for (auto& r : sc.phrases) vMax = std::max(vMax, std::abs(changeDb(sc.x, y, r, D, 0.9)));
    for (auto& r : sc.sibilants) sMax = std::max(sMax, std::abs(changeDb(sc.x, y, r, D, 0.8)));
    std::printf("B1 gain -15 dB: %d / %zu breaths within +-2 dB (worst deviation %.1f dB); B2: phrases max change %.2f dB, sibilants %.2f dB; %d breaths counted\n",
                ok, sc.breaths.size(), worst, vMax, sMax, e.breathCount.load());
    CHECK(ok >= int(0.9 * sc.breaths.size())); CHECK(vMax < 0.5); CHECK(sMax < 0.5);
}

TEST_CASE("B1: target mode brings breaths to the target level", "[breath]") {
    const auto sc = scene(40, 5);
    BreathEngine e; e.prepare(fs, 512, 1); Params p; p.mode = Mode::Target; p.targetDb = -45; e.setParams(p); e.reset();
    const auto y = run(e, sc.x); const size_t D = size_t(e.latencySamples());
    int ok = 0; double worst = 0;
    for (auto& b : sc.breaths) {
        const size_t a = b.start + size_t(b.len * 0.2), z = b.start + size_t(b.len * 0.8); double ey = 0; for (size_t i = a; i < z; ++i) ey += y[i + D] * y[i + D];
        const double outDb = 10 * std::log10(ey / (z - a)), inDb = b.levelDb + 10 * std::log10(1.0);   // breath RMS (unit RMS x level)
        const double want = std::min(inDb, -45.0); const double dev = outDb - want;
        worst = std::max(worst, std::abs(dev)); ok += std::abs(dev) <= 2;
    }
    std::printf("B1 target -45 dBFS: %d / %zu breaths within +-2 dB (worst %.1f dB)\n", ok, sc.breaths.size(), worst);
    CHECK(ok >= int(0.9 * sc.breaths.size()));
}

TEST_CASE("B3: latency, fades, delta, bypass, stability, CPU", "[breath]") {
    BreathEngine e; e.prepare(fs, 512, 2); CHECK(e.latencySamples() == 9600);
    const auto sc = scene(20, 7);
    Params p; p.deltaOnly = true; e.setParams(p); e.reset(); const auto d = run(e, sc.x);
    p.deltaOnly = false; e.setParams(p); e.reset(); std::vector<float> tr; const auto y = run(e, sc.x, &tr);
    const size_t D = 9600; double err = 0, ref = 0;
    for (size_t i = D; i < sc.x.size(); ++i) { err += std::pow(d[i] + y[i] - sc.x[i - D], 2); ref += sc.x[i - D] * sc.x[i - D]; }
    CHECK(err / ref < 1e-20);
    // fade length: the gain moves from 1 to the breath gain within ~ the fade time (30 ms default)
    size_t longest = 0, run0 = 0; for (size_t i = 1; i < tr.size(); ++i) { if (tr[i] < 0.999f && tr[i] > 0.19f && std::abs(tr[i] - tr[i - 1]) > 1e-7f) ++run0; else { longest = std::max(longest, run0); run0 = 0; } }
    std::printf("B3: latency %d samples (%.0f ms); longest gain ramp %.1f ms (fade 30 ms)\n", e.latencySamples(), 1000.0 * e.latencySamples() / fs, 1000.0 * longest / fs);
    CHECK(longest <= size_t(0.035 * fs));
    p.bypass = true; e.setParams(p); e.reset(); const auto bp = run(e, sc.x); double be = 0; for (size_t i = D; i < sc.x.size(); ++i) be = std::max(be, std::abs(bp[i] - sc.x[i - D]));
    CHECK(be == 0.0);
    std::mt19937 rng(3); std::uniform_real_distribution<double> U(-1, 1);
    Vec L(size_t(4 * fs)), R(L.size()); for (size_t i = 0; i < L.size(); ++i) { L[i] = i < L.size() / 3 ? 0.0 : (i < 2 * L.size() / 3 ? 0.5 : U(rng)); R[i] = L[i]; }
    BreathEngine s; s.prepare(fs, 256, 2); s.setParams(Params {}); s.reset();
    for (size_t k = 0; k < L.size(); k += 256) { double* ch[2] = { L.data() + k, R.data() + k }; s.process(ch, 2, 256); }
    bool finite = true; for (auto v : L) finite &= std::isfinite(v); CHECK(finite);
    BreathEngine c; c.prepare(fs, 512, 2); c.setParams(Params {}); c.reset(); Vec A(sc.x), B(sc.x);
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t k = 0; k + 512 <= A.size(); k += 512) { double* ch[2] = { A.data() + k, B.data() + k }; c.process(ch, 2, 512); }
    const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 20.0;
    std::printf("B3: CPU stereo %.2f %% of one core\n", 100 * cpu); CHECK(cpu < 0.03);
}
