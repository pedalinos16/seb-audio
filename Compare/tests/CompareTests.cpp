#include "dsp/CompareEngine.h"
#include "dsp/SendRing.h"
#include "dsp/FFT.h"
#include <complex>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <vector>
#include <functional>

using namespace compare;
namespace {
constexpr double kPi = std::numbers::pi;
std::vector<float> sineF(double fs, double f, double a, int64_t n) { std::vector<float> x(static_cast<size_t>(n)); for (int64_t i = 0; i < n; ++i) x[size_t(i)] = float(a * std::sin(2 * kPi * f * double(i) / fs)); return x; }
std::vector<float> music(double fs, double sec, unsigned seed) {   // band-limited noise + tones with a slow envelope: "a song"
    std::mt19937 r(seed); std::normal_distribution<double> g(0, 1); const int64_t n = int64_t(sec * fs);
    std::vector<float> x(static_cast<size_t>(n)); double lp = 0;
    std::uniform_real_distribution<double> u(0.8, 1.25); const double f1 = 110 * u(r), f2 = 660 * u(r), m1 = 0.3 * u(r), m2 = 0.07 * u(r);
    for (int64_t i = 0; i < n; ++i) { lp += 0.2 * (g(r) - lp); const double t = double(i) / fs;
        x[size_t(i)] = float((0.15 * lp + 0.2 * std::sin(2 * kPi * f1 * t) * (0.6 + 0.4 * std::sin(2 * kPi * m1 * t)) + 0.1 * std::sin(2 * kPi * f2 * t + std::sin(t))) * (0.7 + 0.3 * std::sin(2 * kPi * m2 * t))); }
    return x;
}
struct Run { std::vector<double> L, R; };
// feeds `orig` (mono on both channels) through the engine with the host playing from hostStart
Run runEngine(CompareEngine& e, const std::vector<float>& orig, int64_t hostStart = 0, int block = 512, std::function<void(int64_t)> each = {}) {
    Run o; const int64_t n = int64_t(orig.size()); o.L.resize(size_t(n)); o.R.resize(size_t(n));
    std::vector<double> L(static_cast<size_t>(block)), R(static_cast<size_t>(block));
    for (int64_t s = 0; s < n; s += block) {
        const int m = int(std::min<int64_t>(block, n - s));
        if (each) each(s);
        for (int i = 0; i < m; ++i) L[size_t(i)] = R[size_t(i)] = orig[size_t(s + i)];
        double* ch[2] = { L.data(), R.data() }; e.process(ch, 2, m, true, hostStart + s);
        for (int i = 0; i < m; ++i) { o.L[size_t(s + i)] = L[size_t(i)]; o.R[size_t(s + i)] = R[size_t(i)]; }
    }
    return o;
}
} // namespace

TEST_CASE("C1 loading: resampling accuracy and anti-aliasing, track loudness", "[load]") {
    const auto x = sineF(44100, 1000, 0.5, 44100 * 2);
    const auto y = resample(x.data(), int64_t(x.size()), 44100, 48000);
    double err = 0; for (int64_t i = 4800; i < int64_t(y.size()) - 4800; ++i) err = std::max(err, std::abs(double(y[size_t(i)]) - 0.5 * std::sin(2 * kPi * 1000 * double(i) / 48000)));
    const auto hf = sineF(96000, 30000, 0.5, 96000);   // above the 48 kHz Nyquist: must vanish
    const auto z = resample(hf.data(), int64_t(hf.size()), 96000, 48000);
    double zr = 0; for (int64_t i = 4800; i < int64_t(z.size()) - 4800; ++i) zr = std::max(zr, double(std::abs(z[size_t(i)])));
    const auto s = sineF(48000, 1000, std::pow(10.0, -23.0 / 20), 48000 * 20);
    const auto t = makeTrack("t", "", s.data(), s.data(), int64_t(s.size()), 48000, 48000);
    std::printf("resample 44.1->48 kHz error %.1f dB; 30 kHz tone 96->48 kHz %.1f dB; track loudness %.2f LUFS (expected -23)\n",
                20 * std::log10(err / 0.5), 20 * std::log10(zr / 0.5 + 1e-30), t->loudness());
    CHECK(20 * std::log10(err / 0.5) < -100); CHECK(20 * std::log10(zr / 0.5 + 1e-30) < -90); CHECK(std::abs(t->loudness() + 23) < 0.1);
}

TEST_CASE("C2/C3 A/B crossfade, Mirror, Free, loops", "[ab][transport]") {
    const double fs = 48000;
    const auto song = music(fs, 10, 3);
    auto tr = makeTrack("ref", "", song.data(), song.data(), int64_t(song.size()), fs, fs);
    CompareEngine e; e.prepare(fs, 512, 2); e.slots[0].track = tr.get(); e.selected = 0;
    // Mirror: listen to the reference, original silent; output == track at host position + align
    e.mirror = true; e.listenRef = true; e.slots[0].align = 4800;
    std::vector<float> silent(static_cast<size_t>(fs * 2), 0.0f);
    e.reset();
    const auto o = runEngine(e, silent, 24000);
    double m = 0; for (int64_t i = 2400; i < int64_t(silent.size()); ++i) m = std::max(m, std::abs(o.L[size_t(i)] - double(tr->L[size_t(24000 + i + 4800)])));
    // Free + loop: positions wrap exactly inside the loop
    CompareEngine f; f.prepare(fs, 512, 2); f.slots[0].track = tr.get(); f.listenRef = true; f.reset();
    f.slots[0].loopStart = 10000; f.slots[0].loopEnd = 20000; f.seekTo = 10000;
    const auto lp = runEngine(f, silent);
    double lm = 0; for (int64_t i = 2400; i < int64_t(silent.size()); ++i) lm = std::max(lm, std::abs(lp.L[size_t(i)] - double(tr->L[size_t(10000 + i % 10000)])));
    // A/B switching every 0.25 s on two different signals: no step larger than the signals' own
    CompareEngine g; g.prepare(fs, 256, 2); g.slots[0].track = tr.get(); g.mirror = true; g.reset();
    const auto other = sineF(fs, 220, 0.3, int64_t(fs * 2));
    double maxStep = 0, prev = 0;
    const auto ab = runEngine(g, other, 0, 256, [&](int64_t s) { g.listenRef = (s / 12000) % 2 == 1; });
    for (double v : ab.L) { maxStep = std::max(maxStep, std::abs(v - prev)); prev = v; }
    double ownStep = 0; prev = 0; for (float v : song) { ownStep = std::max(ownStep, std::abs(double(v) - prev)); prev = v; }
    // host stopped: reference silent
    CompareEngine h; h.prepare(fs, 512, 2); h.slots[0].track = tr.get(); h.listenRef = true; h.reset();
    std::vector<double> L(512, 0.0), R(512, 0.0); double* ch[2] = { L.data(), R.data() };
    for (int k = 0; k < 10; ++k) h.process(ch, 2, 512, false, 0);
    double stopped = 0; for (double v : L) stopped = std::max(stopped, std::abs(v));
    std::printf("mirror error %.2e, loop error %.2e, A/B max step %.3f (signals' own %.3f), stopped host output %.2e\n", m, lm, maxStep, ownStep, stopped);
    CHECK(m < 1e-6); CHECK(lm < 1e-6); CHECK(maxStep < 0.15); CHECK(stopped == 0.0);
}

TEST_CASE("C4 level match within 0.1 LU", "[levelmatch]") {
    const double fs = 48000;
    const auto song = music(fs, 12, 5);
    std::vector<float> loudRef(song), quietOrig(song);
    for (auto& v : loudRef) v *= 2.5f; for (auto& v : quietOrig) v *= 0.6f;
    auto tr = makeTrack("ref", "", loudRef.data(), loudRef.data(), int64_t(loudRef.size()), fs, fs);
    for (Match mode : { Match::ToOriginal, Match::ToQuietest, Match::Minus14 }) {
        CompareEngine e; e.prepare(fs, 512, 2); e.slots[0].track = tr.get(); e.mirror = true; e.reset();
        runEngine(e, quietOrig);   // measure the original
        const double origL = e.origMeter.integratedNow();
        std::array<double, kSlots> refL; refL.fill(-200); refL[0] = tr->loudness();
        const auto g = levelMatch(mode, true, 0, origL, refL, Gains{});
        // listen to both at the matched gains and measure
        CompareEngine m; m.prepare(fs, 512, 2); m.slots[0].track = tr.get(); m.mirror = true; m.origGainDb = float(g.orig); m.slots[0].gainDb = float(g.ref[0]); m.reset();
        runEngine(m, quietOrig);
        const double o = m.origMeter.integratedNow() + g.orig, r = m.refMeter.integratedNow();
        std::printf("mode %d: original %.2f LUFS, reference %.2f LUFS -> gains %+.2f / %+.2f dB -> heard %.2f / %.2f LUFS\n", int(mode), origL, refL[0], g.orig, g.ref[0], o, r);
        CHECK(std::abs(o - r) < 0.1);
        if (mode == Match::Minus14) CHECK(std::abs(r + 14) < 0.1);
        if (mode == Match::ToQuietest) CHECK(std::abs(r - std::min(origL, refL[0])) < 0.1);
    }
}

TEST_CASE("C5 automatic track align", "[align]") {
    const double fs = 48000;
    const auto song = music(fs, 30, 9);
    auto tr = makeTrack("ref", "", song.data(), song.data(), int64_t(song.size()), fs, fs);
    // the original is another version: 12345 samples later, 3 dB quieter, slightly darker, with a bit of noise
    const int64_t D = 12345; std::vector<float> orig(static_cast<size_t>(fs * 20)); std::mt19937 r(1); std::normal_distribution<double> g(0, 0.002); double lp = 0;
    for (int64_t i = 0; i < int64_t(orig.size()); ++i) { const double v = (i - D >= 0) ? 0.7 * double(song[size_t(i - D)]) : 0.0; lp += 0.6 * (v - lp); orig[size_t(i)] = float(lp + g(r)); }
    CompareEngine e; e.prepare(fs, 512, 2); e.reset();
    runEngine(e, orig, 0);
    std::vector<float> capt; int64_t hp = 0; e.captureSnapshot(capt, hp);
    const auto res = findAlignment(capt.data(), int(capt.size()), hp, *tr);
    // unrelated material scores low
    const auto other = music(fs, 30, 77); auto tr2 = makeTrack("x", "", other.data(), other.data(), int64_t(other.size()), fs, fs);
    const auto res2 = findAlignment(capt.data(), int(capt.size()), hp, *tr2);
    std::printf("align: offset %lld (expected %lld), score %.3f; unrelated track score %.3f\n", (long long)res.offset, (long long)-D, res.score, res2.score);
    CHECK(std::abs(res.offset + D) <= 1); CHECK(res.score > kAlignMinScore); CHECK(res2.score < kAlignMinScore);
}

TEST_CASE("C8 frequency solo band", "[solo]") {
    const double fs = 48000; const int64_t n = int64_t(fs);
    auto tone = [&](double f) {
        CompareEngine e; e.prepare(fs, 512, 2); e.soloOn = true; e.soloLo = 1000; e.soloHi = 2000; e.reset();
        const auto x = sineF(fs, f, 0.5, n); const auto o = runEngine(e, x);
        double s = 0, c = 0; for (int64_t i = n / 2; i < n; ++i) { s += o.L[size_t(i)] * std::sin(2 * kPi * f * double(i) / fs); c += o.L[size_t(i)] * std::cos(2 * kPi * f * double(i) / fs); }
        return 20 * std::log10(2 * std::sqrt(s * s + c * c) / double(n / 2) / 0.5);
    };
    const double in = tone(1414), lo = tone(100), hi = tone(15000);
    std::printf("solo 1-2 kHz: 1.4 kHz %.2f dB, 100 Hz %.1f dB, 15 kHz %.1f dB\n", in, lo, hi);
    CHECK(std::abs(in) < 1.0); CHECK(lo < -40); CHECK(hi < -30);
}

// ------------------------------------------------------------------ phase B: Analysis analysis
namespace {
// pink-ish noise (stereo, correlation adjustable), optional spectral tilt / shelf via FFT
std::vector<AnalysisFrame> analyse(const std::vector<float>& L, const std::vector<float>& R, double fs) {
    Analyzer a; a.prepare(fs); std::vector<AnalysisFrame> f; a.push(L.data(), R.data(), int(L.size()), f); return f;
}
std::vector<float> pink(int n, unsigned seed, double shelfDbAbove3k = 0, double fs = 48000) {
    std::mt19937 r(seed); std::normal_distribution<double> g(0, 1);
    int o = 0; while ((1 << o) < n) ++o; const int N = 1 << o; peq::FFT f(o);
    std::vector<std::complex<double>> X(static_cast<size_t>(N)); for (int i = 0; i < N; ++i) X[size_t(i)] = g(r);
    f.forward(X.data());
    for (int k = 1; k < N; ++k) { const double fr = std::min(k, N - k) * fs / N; double gain = 1.0 / std::sqrt(std::max(fr, 10.0));
        gain *= std::pow(10.0, shelfDbAbove3k / 20.0 * (0.5 + 0.5 * std::tanh(4 * std::log2(std::max(fr, 1.0) / 3000.0)))); X[size_t(k)] *= gain; }
    X[0] = 0; f.inverse(X.data());
    std::vector<float> x(static_cast<size_t>(n)); double m = 0; for (int i = 0; i < n; ++i) m = std::max(m, std::abs(X[size_t(i)].real()));
    for (int i = 0; i < n; ++i) x[size_t(i)] = float(0.3 * X[size_t(i)].real() / m);
    return x;
}
}

TEST_CASE("C7 Analysis: level line, width, punch", "[analysis]") {
    const double fs = 48000; const int n = int(fs * 12);
    const auto a = pink(n, 1), b = pink(n, 2), shelved = pink(n, 3, 6.0);
    // level line: same spectrum -> flat; reference with +6 dB above 3 kHz -> highs ~6 dB above lows
    const auto sa = summarize(analyse(a, a, fs).data(), int(analyse(a, a, fs).size()));
    const auto fb = analyse(b, b, fs); const auto sb = summarize(fb.data(), int(fb.size()));
    const auto fs3 = analyse(shelved, shelved, fs); const auto ss = summarize(fs3.data(), int(fs3.size()));
    const auto flat = levelLine(sa, sb), shelf = levelLine(sa, ss);
    double flatMax = 0; for (int k = 0; k < kLineBands; ++k) if (lineBandFreq(k) > 40) flatMax = std::max(flatMax, std::abs(flat[size_t(k)]));
    auto at = [&](const std::array<double, kLineBands>& l, double f) { int best = 0; for (int k = 0; k < kLineBands; ++k) if (std::abs(std::log(lineBandFreq(k) / f)) < std::abs(std::log(lineBandFreq(best) / f))) best = k; return l[size_t(best)]; };
    const double step = at(shelf, 12000) - at(shelf, 150);
    // width: mono vs. independent channels
    const auto fm = analyse(a, a, fs), fw = analyse(a, b, fs);
    const auto wm = summarize(fm.data(), int(fm.size())), ww = summarize(fw.data(), int(fw.size()));
    double wMono = 0, wWide = 0; for (int k = 10; k < 55; ++k) { wMono = std::max(wMono, wm.width[size_t(k)]); wWide += ww.width[size_t(k)] / 45; }
    // punch: decaying hits vs. the same hits with a flattened (compressed) envelope
    std::vector<float> hits(static_cast<size_t>(n)), comp(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) { const double t = std::fmod(i / fs, 0.25), env = std::exp(-t * 30); hits[size_t(i)] = float(a[size_t(i)] * env * 3); comp[size_t(i)] = float(a[size_t(i)] * std::pow(env, 0.3) * 1.2); }
    const auto fh = analyse(hits, hits, fs), fc = analyse(comp, comp, fs);
    const auto pd = punchDiff(summarize(fh.data(), int(fh.size())), summarize(fc.data(), int(fc.size())));
    const auto same = punchDiff(summarize(fh.data(), int(fh.size())), summarize(fh.data(), int(fh.size())));
    double pMin = 99, pMinHi = 99, sMax = 0;
    for (int k = 0; k < kPunchBands; ++k) { pMin = std::min(pMin, pd[size_t(k)]); if (punchBandFreq(k) >= 250) pMinHi = std::min(pMinHi, pd[size_t(k)]); sMax = std::max(sMax, std::abs(same[size_t(k)])); }
    for (int k = 0; k < kPunchBands; ++k) std::printf("  punch band %5.0f Hz: %+.2f dB\n", punchBandFreq(k), pd[size_t(k)]);
    std::printf("level line: same spectrum max |%.2f| dB; +6 dB shelf above 3 kHz: 12 kHz minus 150 Hz = %.2f dB\n", flatMax, step);
    std::printf("width: mono max %.3f, independent channels mean %.3f; punch: hits vs compressed min %+.2f dB, identical max %.2f dB\n", wMono, wWide, pMin, sMax);
    CHECK(flatMax < 1.0); CHECK(std::abs(step - 6.0) < 0.7);
    CHECK(wMono < 0.01); CHECK(std::abs(wWide - 0.5) < 0.1);
    CHECK(pMin > 1.0); CHECK(pMinHi > 2.5); CHECK(sMax < 1e-9);   // low bands: band-pass ringing smears the envelope
}

TEST_CASE("send companion: shared-memory hand-over by host position", "[send]") {
    SendRing w, r; REQUIRE(w.open()); REQUIRE(r.open());
    std::vector<float> L(512), R(512), oL(512), oR(512);
    for (int i = 0; i < 512; ++i) { L[size_t(i)] = float(i) * 1e-3f; R[size_t(i)] = -float(i) * 1e-3f; }
    w.write(L.data(), R.data(), 512, 96000);
    const bool ok = r.read(oL.data(), oR.data(), 512, 96000), early = r.read(oL.data(), oR.data(), 512, 96256);   // second: not written yet
    r.read(oL.data(), oR.data(), 512, 96000);
    double m = 0; for (int i = 0; i < 512; ++i) m = std::max(m, double(std::abs(oL[size_t(i)] - L[size_t(i)]) + std::abs(oR[size_t(i)] - R[size_t(i)])));
    std::printf("send ring: read %d, future positions refused %d, max error %.1e, connected %d\n", int(ok), int(!early), m, int(r.connected()));
    CHECK(ok); CHECK(!early); CHECK(m == 0.0); CHECK(r.connected());
}
