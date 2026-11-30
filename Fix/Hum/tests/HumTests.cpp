#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <thread>
#include <cstdio>
#include "HumEngine.h"
#include "TestSignals.h"
using namespace fixhum;
using namespace fixtest;

namespace {
constexpr double fs = 48000;
struct Hum { Vec x; Vec phase; };   // hum signal and the instantaneous phase of its fundamental
Hum makeHum(double base, double drift, double sec, double levelDb, int harmonics, double fsr = fs) {
    const int n = int(sec * fsr); Hum h { Vec(static_cast<size_t>(n)), Vec(static_cast<size_t>(n)) }; double ph = 0;
    const double a0 = std::pow(10.0, levelDb / 20);
    for (int i = 0; i < n; ++i) {
        const double t = i / fsr, f = base * (1 + drift * std::sin(2 * kPi * t / 60.0));   // realistic slow drift
        ph += 2 * kPi * f / fsr; h.phase[size_t(i)] = ph; double v = 0;
        for (int k = 1; k <= harmonics; ++k) v += a0 * (k % 2 ? 1.0 : 0.6) / std::pow(k, 0.7) * std::sin(k * ph + 0.3 * k);
        h.x[size_t(i)] = v;
    }
    return h;
}
Vec run(HumEngine& e, const Vec& in, int block = 512) {
    Vec y(in);
    for (size_t s = 0; s < y.size(); s += size_t(block)) { double* ch[1] = { y.data() + s }; e.process(ch, 1, int(std::min<size_t>(size_t(block), y.size() - s))); }
    return y;
}
// residual hum: least-squares fit of each hum harmonic (known phase) to (out - clean), in 2 s segments (0.5 Hz resolution).
// Lines where the clean material itself has energy (a note or voice harmonic sitting on the line) are skipped:
// there hum and signal cannot be separated, the change is signal damage, measured by SI-SDR instead.
double humResidualDb(const Vec& diff, const Hum& h, const Vec& clean, int harmonics, size_t a, size_t b, double rate = fs) {
    double res = 0; const size_t seg = size_t(2.0 * rate);
    auto fit = [&](const Vec& v, size_t s, int k) {
        double cc = 0, ss = 0, cx = 0, sx = 0;
        for (size_t i = s; i < s + seg; ++i) { const double c = std::cos(k * h.phase[i]), sn = std::sin(k * h.phase[i]); cc += c * c; ss += sn * sn; cx += c * v[i]; sx += sn * v[i]; }
        return cx * cx / cc + sx * sx / ss;
    };
    for (size_t s = a; s + seg <= b; s += seg)
        for (int k = 1; k <= harmonics; ++k)
            if (fit(clean, s, k) < 0.01 * fit(h.x, s, k)) res += fit(diff, s, k);
    return 10 * std::log10(res + 1e-30);
}
}

TEST_CASE("H1: auto-detects 50 vs 60 Hz and tracks drift", "[hum]") {
    for (double base : { 50.0, 60.0 }) {
        HumEngine e; e.prepare(fs, 512, 1); e.setParams(Params {}); e.reset();
        const auto h = makeHum(base, 0.01, 12, -30, 12);
        auto x = music(fs, 12); for (size_t i = 0; i < x.size(); ++i) x[i] += h.x[i];
        double maxErr = 0;
        for (size_t s = 0; s < x.size(); s += 512) {
            double* ch[1] = { x.data() + s }; e.process(ch, 1, 512);
            if (s > size_t(4 * fs)) {
                const double t = s / fs, f = base * (1 + 0.01 * std::sin(2 * kPi * t / 60.0));
                maxErr = std::max(maxErr, std::abs(e.status().frequency - f));
            }
        }
        const auto st = e.status();
        std::printf("base %.0f: detected %d Hz, locked %d, prominence %.1f dB, max tracking error %.3f Hz (drift up to %.2f Hz)\n", base, st.family, int(st.locked), st.prominenceDb, maxErr, base * 0.01 * std::sin(2 * kPi * 12 / 60.0));
        CHECK(st.family == int(base)); CHECK(st.locked); CHECK(maxErr < 0.05);
    }
}

TEST_CASE("H2/H3/H4: hum removed >= 30 dB, SI-SDR up, spectrum away from the lines unchanged", "[hum]") {
    // default settings (protect off); with "protect music" on, lines briefly covered by notes are notched less: >= 25 dB, < 1 dB
    for (bool protect : { false, true })
    for (int material = 0; material < 2; ++material)
        for (double base : { 50.0, 60.0 }) {
            HumEngine e; e.prepare(fs, 512, 1); Params p; p.protect = protect; e.setParams(p); e.reset();
            const double sec = 14; const auto clean = material == 0 ? music(fs, sec) : voice(fs, sec);
            const double sigDb = 10 * std::log10(energy(clean) / clean.size());
            const auto h = makeHum(base, 0.006, sec, 0, 12);
            const double humDb0 = 10 * std::log10(energy(h.x) / h.x.size());
            Vec hum = h.x; for (auto& v : hum) v *= std::pow(10.0, (sigDb - 10 - humDb0) / 20);   // hum 10 dB below the signal
            Hum hs { hum, h.phase };
            Vec x(clean); for (size_t i = 0; i < x.size(); ++i) x[i] += hum[i];
            const auto y = run(e, x);
            const size_t a = size_t(4 * fs), b = x.size();
            Vec d(y.size()); for (size_t i = 0; i < d.size(); ++i) d[i] = y[i] - clean[i];
            const double humIn = humResidualDb(hum, hs, clean, 12, a, b), humOut = humResidualDb(d, hs, clean, 12, a, b);
            const double sdrIn = siSdr(x, clean, a, b), sdrOut = siSdr(y, clean, a, b);
            double sdrBound = 0;   // the same notches applied statically to the clean signal: what any notch bank must cost
            {
                HumEngine st; st.prepare(fs, 512, 1); Params ps; ps.base = Base::Manual; ps.manualHz = base; ps.protect = false; st.setParams(ps); st.reset();
                sdrBound = siSdr(run(st, clean), clean, a, b);
            }
            // spectrum outside +-2 bandwidths of each line (bandwidth = k f / Q, widened by the drift)
            const int order = 15; const auto P0 = welch(clean, a, b, order), P1 = welch(y, a, b, order);
            const double binHz = fs / (1 << order); double worst = 0, worstHz = 0;
            for (double lo = 30; lo < 16000; lo *= std::pow(2.0, 1.0 / 6)) {
                const double hi = lo * std::pow(2.0, 1.0 / 6); double s0 = 0, s1 = 0; int used = 0;
                for (int k = int(lo / binHz); k < int(hi / binHz); ++k) {
                    const double f = k * binHz; bool near = false;
                    for (int hk = 1; hk <= p.harmonics; ++hk) { const double bw = hk * base / HumEngine::notchQ(p.q, hk); if (std::abs(f - hk * base) < 2 * bw + hk * base * 0.006 + 2 * binHz) near = true; }
                    if (near || P0[size_t(k)] < 1e-12 * P0[size_t(std::max(1, int(1000 / binHz)))]) continue;
                    s0 += P0[size_t(k)]; s1 += P1[size_t(k)]; ++used;
                }
                if (used > 3 && s0 > 0 && std::abs(10 * std::log10(s1 / s0)) > worst) { worst = std::abs(10 * std::log10(s1 / s0)); worstHz = lo; }
            }
            std::printf("%s%s %.0f Hz: hum %.1f -> %.1f dB (-%.1f dB), SI-SDR %.1f -> %.1f dB (+%.1f, notch bound %.1f), spectrum off the lines max %.2f dB (at %.0f Hz)\n",
                        protect ? "[protect] " : "", material ? "voice" : "music", base, humIn, humOut, humIn - humOut, sdrIn, sdrOut, sdrOut - sdrIn, sdrBound, worst, worstHz);
            CHECK(humIn - humOut >= (protect ? 25.0 : 30.0)); CHECK(sdrOut >= sdrBound - 2.0); if (protect) CHECK(sdrOut >= sdrBound); CHECK(worst < (protect ? 1.0 : 0.5));
        }
}

TEST_CASE("H7: protect keeps a sung note on a harmonic", "[hum]") {
    // hum 50 Hz with fundamental + 2nd harmonic only; a sung D3 (146.8 Hz, vibrato +-3 % = +-half a semitone at 5.5 Hz,
    // changing level) sits on the 3rd harmonic: the vibrato sweeps it right through the 150 Hz notch
    for (bool protect : { true, false }) {
        HumEngine e; e.prepare(fs, 512, 1); Params p; p.protect = protect; e.setParams(p); e.reset();
        const double sec = 10; const int n = int(sec * fs); Vec clean(static_cast<size_t>(n)), x(static_cast<size_t>(n)); double ph = 0;
        for (int i = 0; i < n; ++i) {
            const double t = i / fs; ph += 2 * kPi * 146.83 * (1 + 0.03 * std::sin(2 * kPi * 5.5 * t)) / fs;
            clean[size_t(i)] = 0.2 * std::sin(ph) * (0.7 + 0.3 * std::sin(2 * kPi * 0.4 * t));
            x[size_t(i)] = clean[size_t(i)] + 0.02 * std::sin(2 * kPi * 50 * t) + 0.012 * std::sin(2 * kPi * 100 * t);
        }
        const auto y = run(e, x);
        const size_t a = size_t(3 * fs);
        double e0 = 0, e1 = 0;   // energy of the note (band 140..160 Hz via projection on the clean note)
        for (size_t i = a; i < y.size(); ++i) { e0 += clean[i] * clean[i]; e1 += y[i] * clean[i]; }
        const double changeDb = 20 * std::log10(e1 / e0);
        std::printf("protect %d: note at 150 Hz changed %.2f dB, applied reduction at harmonic 3: %.1f dB\n", int(protect), changeDb, e.status().appliedDb[2]);
        if (protect) CHECK(std::abs(changeDb) < 1.0);
        else CHECK(changeDb < -1.0);
    }
}

TEST_CASE("H8: hum-only output; H6: latency; stability; CPU", "[hum]") {
    {   // delta contains (almost) only the hum
        HumEngine e; e.prepare(fs, 512, 1); Params p; p.deltaOnly = true; p.protect = false; e.setParams(p); e.reset();
        const auto clean = music(fs, 10); const auto h = makeHum(50, 0, 10, -26, 12);
        Vec x(clean); for (size_t i = 0; i < x.size(); ++i) x[i] += h.x[i];
        const auto y = run(e, x); const size_t a = size_t(3 * fs);
        double err = 0; for (size_t i = a; i < y.size(); ++i) err += (y[i] - h.x[i]) * (y[i] - h.x[i]);
        const double ratio = err / energy(clean, a, clean.size());
        // bound: the signal any notch bank removes with the hum (same notches applied statically to the clean signal)
        HumEngine st; st.prepare(fs, 512, 1); Params ps; ps.base = Base::Manual; ps.manualHz = 50; ps.protect = false; st.setParams(ps); st.reset();
        const auto nc = run(st, clean); double dmg = 0; for (size_t i = a; i < nc.size(); ++i) dmg += (nc[i] - clean[i]) * (nc[i] - clean[i]);
        const double bound = dmg / energy(clean, a, clean.size());
        std::printf("delta: error vs. true hum %.2f %% of the clean energy (notch bound %.2f %%)\n", 100 * ratio, 100 * bound);
        CHECK(ratio < 1.3 * bound + 0.002);
    }
    for (double rate : { 44100.0, 48000.0, 96000.0 }) {   // linear phase: latency exact, hum removed as well
        HumEngine e; e.prepare(rate, 512, 1); Params p; p.linearPhase = true; p.protect = false; e.setParams(p); e.reset();
        CHECK(e.latencySamples() > 0);
        Vec imp(size_t(e.latencySamples() + 4096), 0.0); imp[100] = 1.0;
        const auto y = run(e, imp);
        size_t pk = 0; for (size_t i = 0; i < y.size(); ++i) if (std::abs(y[i]) > std::abs(y[pk])) pk = i;
        std::printf("linear phase @%.0f: latency %d samples (%.0f ms), impulse peak at %zu (expected %d)\n", rate, e.latencySamples(), 1000.0 * e.latencySamples() / rate, pk, 100 + e.latencySamples());
        CHECK(int(pk) == 100 + e.latencySamples());
    }
    {   // linear phase removes hum too (after the designer has produced a kernel)
        HumEngine e; e.prepare(fs, 512, 1); Params p; p.linearPhase = true; p.protect = false; e.setParams(p); e.reset();
        const double sec = 12; const auto clean = music(fs, sec); const auto h = makeHum(50, 0.0, sec, -26, 12);
        Vec x(clean); for (size_t i = 0; i < x.size(); ++i) x[i] += h.x[i];
        Vec y(x); for (size_t s = 0; s < y.size(); s += 512) { double* ch[1] = { y.data() + s }; e.process(ch, 1, 512); if (s % 8192 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
        const int L = e.latencySamples(); Vec d(y.size(), 0.0); for (size_t i = size_t(L); i < y.size(); ++i) d[i] = y[i] - clean[i - size_t(L)];
        Hum hd { Vec(h.x.size()), Vec(h.phase.size()) }; for (size_t i = size_t(L); i < y.size(); ++i) { hd.phase[i] = h.phase[i - size_t(L)]; hd.x[i] = h.x[i - size_t(L)]; }
        const size_t a = size_t(6 * fs) + size_t(L);
        Vec cd(y.size(), 0.0); for (size_t i = size_t(L); i < y.size(); ++i) cd[i] = clean[i - size_t(L)];
        const double red = humResidualDb(hd.x, hd, cd, 12, a, y.size()) - humResidualDb(d, hd, cd, 12, a, y.size());
        std::printf("linear phase: hum reduced by %.1f dB\n", red);
        CHECK(red > 25.0);
    }
    {   // silence, DC, full-scale noise
        HumEngine e; e.prepare(fs, 512, 2); e.setParams(Params {}); e.reset();
        std::mt19937 rng(3); std::uniform_real_distribution<double> U(-1, 1);
        Vec L(size_t(4 * fs)), R(L.size()); bool finite = true; double peak = 0;
        for (size_t i = 0; i < L.size(); ++i) { L[i] = i < L.size() / 3 ? 0.0 : (i < 2 * L.size() / 3 ? 0.5 : U(rng)); R[i] = L[i]; }
        for (size_t s = 0; s < L.size(); s += 256) { double* ch[2] = { L.data() + s, R.data() + s }; e.process(ch, 2, 256); }
        for (size_t i = 0; i < L.size(); ++i) { finite &= std::isfinite(L[i]); peak = std::max(peak, std::abs(L[i])); }
        CHECK(finite); CHECK(peak < 4.0);
        CHECK(std::abs(L[L.size() / 2] - 0.5) < 1e-3);   // DC passes
    }
    {   // CPU: 40 harmonics, stereo, minimum phase
        HumEngine e; e.prepare(fs, 512, 2); Params p; p.harmonics = 40; p.protect = false; e.setParams(p); e.reset();
        auto x = music(fs, 10); const auto h = makeHum(50, 0, 10, -30, 40); for (size_t i = 0; i < x.size(); ++i) x[i] += h.x[i];
        Vec R(x); const auto t0 = std::chrono::steady_clock::now();
        for (size_t s = 0; s < x.size(); s += 512) { double* ch[2] = { x.data() + s, R.data() + s }; e.process(ch, 2, int(std::min<size_t>(512, x.size() - s))); }
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("CPU: 40 harmonics stereo: %.2f %% of one core\n", 100 * sec / 10.0);
        CHECK(sec / 10.0 < 0.05);
    }
}
