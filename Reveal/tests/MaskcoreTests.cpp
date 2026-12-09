// maskcore unit tests (fast checks; the literature comparison with plots is tools/validate_model.py)
#include "maskcore/MaskEngine.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
#include <random>

using namespace maskcore;

namespace {
std::vector<float> sine(double fs, double f, double dbSpl, int n, const MaskTuning& t = defaultTuning()) {
    const double a = std::pow(10.0, (dbSpl - t.fullScaleSineDbSpl) / 20.0);
    std::vector<float> x(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) x[size_t(i)] = float(a * std::sin(2 * std::numbers::pi * f * i / fs));
    return x;
}
// band-limited noise with the given overall SPL (periodic, FFT synthesis with random phases)
std::vector<float> noiseBand(double fs, double f1, double f2, double dbSpl, int n, unsigned seed = 1) {
    const int order = 17, N = 1 << order;
    std::mt19937 rng(seed); std::uniform_real_distribution<double> ph(0, 2 * std::numbers::pi);
    std::vector<double> re(static_cast<size_t>(N), 0.0), im(static_cast<size_t>(N), 0.0);
    for (int k = 1; k < N / 2; ++k) {
        const double f = k * fs / N;
        if (f >= f1 && f <= f2) {   // conjugated spectrum: forward FFT of conj(X) = N conj(x) = N x (x real)
            const double p = ph(rng);
            re[size_t(k)] = std::cos(p); im[size_t(k)] = -std::sin(p);
            re[size_t(N - k)] = std::cos(p); im[size_t(N - k)] = std::sin(p);
        }
    }
    Fft fft(order); fft.forward(re.data(), im.data());
    double ms = 0; for (double v : re) ms += v * v; ms /= N;
    const double a = std::pow(10.0, (dbSpl - defaultTuning().fullScaleSineDbSpl - 3.0103) / 20.0) / std::sqrt(ms);
    std::vector<float> y(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) y[size_t(i)] = float(a * re[size_t(i % N)]);
    return y;
}
struct RunOut { std::vector<EvalFrame> f; };
RunOut run(double fs, const std::vector<float>& tg, const std::vector<float>* mk, const MaskTuning& t = defaultTuning()) {
    ExcitationAnalyzer at, am; at.prepare(fs, t); am.prepare(fs, t);
    MaskingEvaluator ev; ev.prepare(t, fs, at.hopSamples());
    RunOut r; std::vector<AnalysisFrame> ft(64), fm(64); EvalFrame e;
    std::vector<float> zero(512, 0.0f);
    for (size_t p = 0; p < tg.size(); p += 512) {
        const int len = int(std::min<size_t>(512, tg.size() - p));
        const int a = at.process(tg.data() + p, len, ft.data(), 64);
        const int b = am.process(mk ? mk->data() + p : zero.data(), len, fm.data(), 64);
        REQUIRE(a == b);
        for (int k = 0; k < a; ++k) { const AnalysisFrame* m = &fm[size_t(k)]; if (ev.push(ft[size_t(k)], &m, mk ? 1 : 0, e)) r.f.push_back(e); }
    }
    return r;
}
double meanStl(const RunOut& r, size_t from, bool partial) {
    double s = 0; size_t n = 0;
    for (size_t i = from; i < r.f.size(); ++i) { s += partial ? r.f[i].stlPartial : r.f[i].stlAlone; ++n; }
    return n ? s / double(n) : 0.0;
}
} // namespace

TEST_CASE("steady model reproduces ANSI S3.4-2007 Table 7 (1 kHz tones)", "[loudness]") {
    MaskTuning t; ExcitationBank b; b.init(t, 24000);
    const double lv[] = {0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100};
    const double ref[] = {0.0011, 0.029, 0.142, 0.422, 0.997, 2.098, 4.166, 8.102, 15.980, 33.216, 70.362};
    std::vector<Component> c;
    for (int i = 0; i < 11; ++i) {
        const double f = 1000; freeFieldToCochlea(&f, &lv[i], nullptr, 1, c);
        const double s = steadyLoudness(b, t, c);
        std::printf("1 kHz %3.0f dB: %.4f sone (ANSI %.4f)\n", lv[i], s, ref[i]);
        CHECK(s == Catch::Approx(ref[i]).epsilon(0.05));
    }
}

TEST_CASE("specific loudness inverse and partial-loudness limits", "[loudness]") {
    MaskTuning t; ExcitationBank b; b.init(t, 24000);
    for (int i = 0; i < b.channels(); i += 7) {
        const auto& law = b.law(i);
        for (double db : {-5.0, 2.0, 20.0, 60.0, 105.0}) {
            const double e = dbToPow(db), n = law.specific(e, t);
            CHECK(10 * std::log10(law.inverseSpecific(n, t)) == Catch::Approx(db).margin(0.01));
            // no masker: partial loudness = loudness in quiet
            CHECK(law.partial(e, 0.0, law.eThrq, t) == Catch::Approx(n).epsilon(1e-3));   // MGB97 eq. 19 vs. the high-level law: 1e-4
            // a strong masker removes nearly all of a weak signal
            CHECK(law.partial(e, dbToPow(db + 40), law.K * dbToPow(db + 40) + law.eThrq, t) < 0.05 * n + 1e-9);
        }
    }
}

TEST_CASE("frequency reassignment puts a tone at its true frequency", "[analyzer]") {
    const double fs = 48000; MaskTuning t;
    ExcitationAnalyzer a; a.prepare(fs, t);
    for (double f : {97.0, 1003.0, 3170.0, 7777.0}) {
        a.reset();
        auto x = sine(fs, f, 60, 24000);
        std::vector<AnalysisFrame> fr(400);
        a.process(x.data(), int(x.size()), fr.data(), 400);
        double best = 0, bf = 0;
        for (auto& c : a.lastComponents()) if (c.I > best) { best = c.I; bf = c.f; }
        std::printf("tone %.0f Hz -> strongest component %.2f Hz\n", f, bf);
        CHECK(std::abs(bf - f) < 0.01 * f);
    }
}

TEST_CASE("streaming loudness of steady tones matches the steady model", "[analyzer][loudness]") {
    const double fs = 48000; MaskTuning t; ExcitationBank b; b.init(t, 24000);
    for (double f : {100.0, 1000.0, 3000.0}) for (double db : {40.0, 70.0}) {
        auto x = sine(fs, f, db, int(fs));
        const auto r = run(fs, x, nullptr);
        std::vector<Component> c; freeFieldToCochlea(&f, &db, nullptr, 1, c);
        const double ref = steadyLoudness(b, t, c), got = meanStl(r, r.f.size() / 2, false);
        std::printf("%5.0f Hz %2.0f dB: streaming %.3f sone, steady %.3f sone\n", f, db, got, ref);
        CHECK(got == Catch::Approx(ref).epsilon(0.05));
    }
}

TEST_CASE("tonality: tones are tonal, noise is not", "[analyzer][tonality]") {
    const double fs = 48000; MaskTuning t;
    ExcitationAnalyzer a; a.prepare(fs, t);
    std::vector<AnalysisFrame> fr(800);
    auto x = sine(fs, 1000, 60, int(fs));
    int k = a.process(x.data(), int(x.size()), fr.data(), 800);
    const int ch = int(std::lround((hzToCam(1000) - t.camLo) / t.camStep));
    const double tt = fr[size_t(k - 1)].tonality[ch];
    a.reset();
    auto y = noiseBand(fs, 900, 1100, 60, int(fs));
    k = a.process(y.data(), int(y.size()), fr.data(), 800);
    double tn = 0; for (int i = k / 2; i < k; ++i) tn += fr[size_t(i)].tonality[ch]; tn /= (k - k / 2);
    std::printf("tonality at 1 kHz: tone %.2f, noise %.2f\n", tt, tn);
    CHECK(tt > 0.8); CHECK(tn < 0.3);
}

TEST_CASE("masking: noise masks a tone, loudness loss grows with masker level", "[masking]") {
    const double fs = 48000; const int n = int(fs);
    auto tone = sine(fs, 1000, 50, n);
    double prev = -1;
    for (double ml : {30.0, 50.0, 70.0}) {
        auto noise = noiseBand(fs, 920, 1080, ml, n);
        const auto r = run(fs, tone, &noise);
        double loss = 0; for (size_t i = r.f.size() / 2; i < r.f.size(); ++i) loss += r.f[i].lossPercent;
        loss /= double(r.f.size() - r.f.size() / 2);
        std::printf("tone 50 dB in noise %.0f dB: loudness loss %.1f %%\n", ml, loss);
        CHECK(loss > prev);
        prev = loss;
    }
    CHECK(prev > 90.0);
}

TEST_CASE("forward masking decays within ~200 ms after masker offset", "[masking][temporal]") {
    const double fs = 48000; MaskTuning t;
    const int n = int(fs * 0.8), off = int(fs * 0.4);
    auto noise = noiseBand(fs, 800, 1250, 80, n);
    for (int i = off; i < n; ++i) noise[size_t(i)] = 0;
    std::vector<float> silence(size_t(n), 0.0f);
    const auto r = run(fs, silence, &noise);
    const int ch = int(std::lround((hzToCam(1000) - t.camLo) / t.camStep));
    auto thrAt = [&](double ms) {
        const int64_t p = off + int64_t(ms * fs / 1000);
        for (auto& f : r.f) if (f.pos >= p) return double(f.thresholdDb[ch]);
        return 0.0;
    };
    const double t10 = thrAt(10), t50 = thrAt(50), t100 = thrAt(100), t250 = thrAt(250);
    std::printf("threshold after offset: 10 ms %.1f, 50 ms %.1f, 100 ms %.1f, 250 ms %.1f dB\n", t10, t50, t100, t250);
    CHECK(t10 > t50); CHECK(t50 > t100); CHECK(t100 > t250);
    CHECK(t250 < t.eThrqDbHigh + 0.5);
}
