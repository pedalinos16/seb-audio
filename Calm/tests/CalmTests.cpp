#include "CalmTestUtil.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <cstdio>

using namespace calmtest;

TEST_CASE("C1/C2 depth 0 and mix 0 reconstruct the delayed input; latency = FFT size", "[null][latency]") {
    for (double fs : {44100.0, 48000.0, 96000.0})
        for (int res = 0; res < 3; ++res) {
            auto p = lin(); p.depth = 0; p.resolution = res;
            const int n = int(fs);
            auto x = add(pink(n, 0.1), sine(fs, 3000, 0.3, n));
            const auto out = run(fs, p, St{x, x});
            CalmEngine e; e.prepare(fs, 256, 2); e.setParams(p);
            const int lat = e.latencySamples();
            CHECK(lat == CalmEngine::fftSizeFor(fs, res));
            const double err = maxAbsDiffDb(out.L, delayed(x, lat), 2 * lat, n);
            auto p2 = lin(); p2.depth = 15; p2.mix = 0; p2.resolution = res;
            const auto out2 = run(fs, p2, St{x, x});
            const double err2 = maxAbsDiffDb(out2.L, delayed(x, lat), 2 * lat, n);
            std::printf("fs %g res %d: latency %d, depth-0 null %.1f dB, mix-0 null %.1f dB\n", fs, res, lat, err, err2);
            CHECK(err < -100.0); CHECK(err2 < -100.0);
        }
}

TEST_CASE("C3 pink noise: tonal balance intact", "[pink]") {
    const double fs = 48000; const int n = int(fs * 4);
    const auto x = pink(n, 0.1);
    const auto out = run(fs, lin(), St{x, x});
    const int lat = CalmEngine::fftSizeFor(fs, 1);
    std::vector<double> fc;
    const auto a = thirdOctaves(x, int(fs), n - lat, fs, &fc), b = thirdOctaves(out.L, int(fs) + lat, n, fs);
    double worst = 0, overall = 0;
    for (size_t i = 0; i < a.size(); ++i) { const double d = b[i] - a[i]; overall += d; if (fc[i] >= 60 && std::abs(d) > std::abs(worst)) worst = d; }
    std::printf("pink noise: worst 1/3-oct change %.2f dB, mean %.2f dB\n", worst, overall / a.size());
    CHECK(std::abs(worst) < 1.0);
    CHECK(std::abs(overall / a.size()) < 0.5);
}

TEST_CASE("C4 narrow resonance on pink noise is reduced, neighbours untouched", "[resonance]") {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        const int n = int(fs * 3);
        const auto noise = pink(n, 0.05);
        const auto x = add(noise, sine(fs, 3000, 0.25, n));
        const auto out = run(fs, lin(), St{x, x});
        const int lat = CalmEngine::fftSizeFor(fs, 1);
        const double before = toneDb(x, 3000, fs, n / 2 - lat, n - lat), after = toneDb(out.L, 3000, fs, n / 2, n);
        std::vector<double> fc;
        const auto a = thirdOctaves(x, n / 3, n - lat, fs, &fc), b = thirdOctaves(out.L, n / 3 + lat, n, fs);
        double worstFar = 0;
        for (size_t i = 0; i < a.size(); ++i) if (fc[i] >= 60 && (fc[i] < 1500 || fc[i] > 6000)) worstFar = std::max(worstFar, std::abs(b[i] - a[i]));
        std::printf("fs %g: 3 kHz resonance reduced %.2f dB, bands >= 1 oct away worst %.2f dB\n", fs, before - after, worstFar);
        CHECK(before - after >= 6.0);
        CHECK(worstFar < 1.0);
    }
}

TEST_CASE("C5 depth monotonic, max cut caps", "[depth]") {
    const double fs = 48000; const int n = int(fs * 2);
    const auto x = add(pink(n, 0.05), sine(fs, 2500, 0.25, n));
    double prev = -1;
    for (double d : {2.0, 5.0, 10.0, 15.0}) {
        auto p = lin(); p.depth = d;
        const auto out = run(fs, p, St{x, x});
        const double red = toneDb(x, 2500, fs, n / 2 - 2048, n - 2048) - toneDb(out.L, 2500, fs, n / 2, n);
        std::printf("depth %.0f: %.2f dB\n", d, red);
        CHECK(red > prev); prev = red;
    }
    auto p = lin(); p.depth = 20; p.mode = Mode::Hard; p.maxCutDb = 6;
    CalmEngine e; e.prepare(fs, 256, 2); e.setParams(p);
    auto L = x, R = x;
    for (int s = 0; s < n; s += 256) { double* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, 256); }
    double mx = 0; for (double v : e.lastReduction(0)) mx = std::max(mx, v);
    CHECK(mx <= 6.0 + 1e-9);
}

TEST_CASE("C6 detail: broad bump vs narrow peak", "[detail]") {
    const double fs = 48000; const int n = int(fs * 2);
    // broad bump: band noise 2-4 kHz (+12 dB) on pink; narrow peak: sine at 8 kHz
    auto bump = pink(n, 0.05, 9);
    { // crude broad bump: add band-limited content by summing sines 2..4 kHz with random phases
        std::mt19937 r(4); std::uniform_real_distribution<double> u(0, 2 * kPi);
        for (int k = 0; k < 60; ++k) { const double f = 2000 + 2000.0 * k / 60, ph = u(r); for (int i = 0; i < n; ++i) bump[size_t(i)] += 0.02 * std::sin(2 * kPi * f * i / fs + ph); }
    }
    const auto x = add(bump, sine(fs, 8000, 0.15, n));
    auto measure = [&](double detail, double& broad, double& narrow) {
        auto p = lin(); p.detail = detail;
        const auto out = run(fs, p, St{x, x});
        std::vector<double> fc; const auto a = thirdOctaves(x, n / 3, n - 2048, fs, &fc), b = thirdOctaves(out.L, n / 3 + 2048, n, fs);
        broad = 0; int cnt = 0;
        for (size_t i = 0; i < a.size(); ++i) if (fc[i] > 2300 && fc[i] < 3500) { broad += a[i] - b[i]; ++cnt; }
        broad /= std::max(1, cnt);
        narrow = toneDb(x, 8000, fs, n / 2 - 2048, n - 2048) - toneDb(out.L, 8000, fs, n / 2, n);
    };
    double b0, n0, b10, n10; measure(0, b0, n0); measure(10, b10, n10);
    std::printf("detail 0: broad %.2f dB narrow %.2f dB | detail 10: broad %.2f dB narrow %.2f dB\n", b0, n0, b10, n10);
    CHECK(b10 < b0);           // more detail -> broad bump left alone
    CHECK(n10 >= 3.0);         // narrow peak still reduced
}

TEST_CASE("C7 delta + wet = delayed dry; mix 50 % in between", "[delta]") {
    const double fs = 48000; const int n = int(fs * 2);
    const auto x = add(pink(n, 0.05), sine(fs, 3000, 0.25, n));
    auto p = lin();
    const auto wet = run(fs, p, St{x, x});
    p.delta = true; const auto del = run(fs, p, St{x, x});
    auto sum = wet.L; for (size_t i = 0; i < sum.size(); ++i) sum[i] += del.L[i];
    const double err = maxAbsDiffDb(sum, delayed(x, 2048), 4096, n);
    std::printf("delta + wet null: %.1f dB\n", err);
    CHECK(err < -100.0);
    p.delta = false; p.mix = 0.5; const auto half = run(fs, p, St{x, x});
    const double rFull = toneDb(x, 3000, fs, n / 2 - 2048, n - 2048) - toneDb(wet.L, 3000, fs, n / 2, n);
    const double rHalf = toneDb(x, 3000, fs, n / 2 - 2048, n - 2048) - toneDb(half.L, 3000, fs, n / 2, n);
    CHECK(rHalf > 0.3); CHECK(rHalf < rFull);
}

TEST_CASE("C8 weighting curve: cut region untouched, boosted region reduced more", "[weight]") {
    const double fs = 48000; const int n = int(fs * 2);
    const auto x = add(pink(n, 0.05), sine(fs, 3000, 0.25, n));
    auto p = lin();
    p.bands[2].enabled = true; p.bands[2].type = peq::BandType::Notch; p.bands[2].freq = 3000; p.bands[2].q = 2;  // ~ -inf at 3k
    auto out = run(fs, p, St{x, x});
    const double rCut = toneDb(x, 3000, fs, n / 2 - 2048, n - 2048) - toneDb(out.L, 3000, fs, n / 2, n);
    auto q = lin(); q.bands[2].enabled = true; q.bands[2].type = peq::BandType::Bell; q.bands[2].freq = 3000; q.bands[2].gainDb = 12;
    out = run(fs, q, St{x, x});
    const double rBoost = toneDb(x, 3000, fs, n / 2 - 2048, n - 2048) - toneDb(out.L, 3000, fs, n / 2, n);
    const double rDef = toneDb(x, 3000, fs, n / 2 - 2048, n - 2048) - toneDb(run(fs, lin(), St{x, x}).L, 3000, fs, n / 2, n);
    std::printf("weighting: cut %.2f dB, default %.2f dB, boosted %.2f dB\n", rCut, rDef, rBoost);
    CHECK(std::abs(rCut) < 0.3); CHECK(rBoost > rDef);
}

TEST_CASE("C9 attack: reduction builds up quickly, faster at HF", "[timing]") {
    const double fs = 48000;
    auto p = lin(); p.attackMs = 10; p.releaseMs = 100;
    auto riseFrames = [&](double f) {
        CalmEngine e; e.prepare(fs, 256, 2); e.setParams(p);
        const int n = int(fs * 1.5), on = int(fs * 0.5);
        auto x = pink(n, 0.05); const auto s = sine(fs, f, 0.25, n); for (int i = on; i < n; ++i) x[size_t(i)] += s[size_t(i)];
        auto L = x, R = x; int k = int(f * e.fftSize() / fs + 0.5);
        double final = 0; std::vector<double> trace;
        for (int st = 0; st < n; st += 256) { double* ch[2] = {L.data() + st, R.data() + st}; e.process(ch, 2, std::min(256, n - st)); trace.push_back(e.lastReduction(0)[size_t(k)]); }
        final = trace.back();
        int t90 = -1; for (size_t i = size_t(on / 256); i < trace.size(); ++i) if (trace[i] >= 0.9 * final) { t90 = int(i) - on / 256; break; }
        return std::pair<double, double>(final, t90 * 256.0 / fs * 1000.0);
    };
    const auto lo = riseFrames(500), hi = riseFrames(8000);
    std::printf("attack 10 ms: 500 Hz reaches 90%% of %.1f dB after %.0f ms, 8 kHz %.1f dB after %.0f ms\n", lo.first, lo.second, hi.first, hi.second);
    CHECK(hi.second <= lo.second);
    CHECK(hi.second < 4 * 10.0 + 2048.0 / fs * 1000.0); // within 4x attack plus one FFT frame
}

TEST_CASE("C10 stereo link and M/S", "[stereo]") {
    const double fs = 48000; const int n = int(fs * 2);
    const auto noiseL = pink(n, 0.05, 1), noiseR = pink(n, 0.05, 2);
    const auto L = add(noiseL, sine(fs, 3000, 0.25, n));
    for (double link : {1.0, 0.0}) {
        auto p = lin(); p.link = link;
        const auto out = run(fs, p, St{L, noiseR});
        std::vector<double> fc; const auto a = thirdOctaves(noiseR, n / 3, n - 2048, fs, &fc), b = thirdOctaves(out.R, n / 3 + 2048, n, fs);
        double rR = 0; for (size_t i = 0; i < a.size(); ++i) if (fc[i] > 2500 && fc[i] < 3600) rR = std::max(rR, a[i] - b[i]);
        const double rL = toneDb(L, 3000, fs, n / 2 - 2048, n - 2048) - toneDb(out.L, 3000, fs, n / 2, n);
        std::printf("link %.0f%%: L tone reduced %.2f dB, R noise around 3 kHz reduced %.2f dB\n", link * 100, rL, rR);
        CHECK(rL > 3.0);
        if (link < 0.5) CHECK(rR < 0.5); else CHECK(rR > 0.5);   // unlinked: R only gets its own (small) smoothing
    }
    // M/S: a side-only resonance is reduced in M/S mode
    auto Rn = noiseR; const auto s = sine(fs, 3000, 0.25, n); auto Ls = add(noiseL, s); for (int i = 0; i < n; ++i) Rn[size_t(i)] -= s[size_t(i)];
    auto p = lin(); p.stereoMode = StereoMode::MidSide; p.link = 0;
    const auto out = run(fs, p, St{Ls, Rn});
    std::vector<double> side(static_cast<size_t>(n)), sideOut(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) { side[size_t(i)] = 0.5 * (Ls[size_t(i)] - Rn[size_t(i)]); sideOut[size_t(i)] = 0.5 * (out.L[size_t(i)] - out.R[size_t(i)]); }
    const double rS = toneDb(side, 3000, fs, n / 2 - 2048, n - 2048) - toneDb(sideOut, 3000, fs, n / 2, n);
    std::printf("M/S: side resonance reduced %.2f dB\n", rS);
    CHECK(rS > 3.0);
}

TEST_CASE("C11 sidechain drives the detection", "[sidechain]") {
    const double fs = 48000; const int n = int(fs * 2);
    const auto x = add(pink(n, 0.05, 5), sine(fs, 3000, 0.03, n));   // weak tone: hardly a resonance by itself
    const auto key = add(pink(n, 0.05, 6), sine(fs, 3000, 0.5, n));  // key with a strong 3 kHz resonance
    auto p = lin();
    const auto own = run(fs, p, St{x, x});
    p.sidechain = true; const St k{key, key};
    const auto out = run(fs, p, St{x, x}, 256, &k);
    const double ref = toneDb(x, 3000, fs, n / 2 - 2048, n - 2048);
    const double rOwn = ref - toneDb(own.L, 3000, fs, n / 2, n), rSc = ref - toneDb(out.L, 3000, fs, n / 2, n);
    std::printf("sidechain: weak 3 kHz tone reduced %.2f dB by own detection, %.2f dB with the key\n", rOwn, rSc);
    CHECK(rSc > rOwn + 3.0);
}

TEST_CASE("C12 soft mode ~ level independent, hard mode level dependent", "[mode]") {
    const double fs = 48000; const int n = int(fs * 2);
    const auto x = add(pink(n, 0.05), sine(fs, 3000, 0.25, n));
    auto red = [&](Mode m, double gain) {
        auto p = lin(); p.mode = m; auto y = x; for (auto& v : y) v *= gain;
        const auto out = run(fs, p, St{y, y});
        return toneDb(y, 3000, fs, n / 2 - 2048, n - 2048) - toneDb(out.L, 3000, fs, n / 2, n);
    };
    const double s0 = red(Mode::Soft, 1.0), s1 = red(Mode::Soft, 0.1), h0 = red(Mode::Hard, 1.0), h1 = red(Mode::Hard, 0.1);
    std::printf("soft: %.2f / %.2f dB (0 / -20 dB input); hard: %.2f / %.2f dB\n", s0, s1, h0, h1);
    CHECK(std::abs(s0 - s1) < 1.0);
    CHECK(h0 > h1 + 1.0);   // hard mode reduces more at higher level
}

TEST_CASE("C13 automation stability", "[mod]") {
    const double fs = 48000; const int n = int(fs * 2);
    CalmEngine e; e.prepare(fs, 128, 2);
    auto x = add(pink(n, 0.1), sine(fs, 1234, 0.3, n)); auto L = x, R = x;
    auto p = lin();
    for (int s = 0; s < n; s += 128) {
        p.depth = 10 + 10 * std::sin(s * 0.001); p.detail = 5 + 5 * std::sin(s * 0.0013); p.mix = 0.5 + 0.5 * std::sin(s * 0.0007);
        p.bands[3].enabled = true; p.bands[3].freq = 1000 + 800 * std::sin(s * 0.0002); p.bands[3].gainDb = 10 * std::sin(s * 0.0005);
        e.setParams(p); double* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, 128);
    }
    for (double v : L) { REQUIRE(std::isfinite(v)); REQUIRE(std::abs(v) < 4.0); }
}

TEST_CASE("C14 ringing tone in a burst is tamed", "[ring]") {
    const double fs = 48000; const int n = int(fs * 2);
    std::vector<double> x(static_cast<size_t>(n), 0.0);
    const auto nz = pink(n, 0.1, 12);
    for (int b = 0; b < 4; ++b) {              // 4 hits: noise burst + decaying 1.8 kHz ring
        const int s0 = int(fs * (0.1 + 0.45 * b));
        for (int i = 0; i < int(0.3 * fs) && s0 + i < n; ++i) {
            const double t = i / fs;
            x[size_t(s0 + i)] += nz[size_t(s0 + i)] * std::exp(-t / 0.02) * 3 + 0.4 * std::exp(-t / 0.12) * std::sin(2 * kPi * 1800 * t);
        }
    }
    auto p = lin(); p.depth = 10;
    const auto out = run(fs, p, St{x, x});
    const int hit = int(fs * (0.1 + 0.45 * 3));
    const double before = toneDb(x, 1800, fs, hit + int(0.05 * fs), hit + int(0.25 * fs));
    const double after = toneDb(out.L, 1800, fs, hit + 2048 + int(0.05 * fs), hit + 2048 + int(0.25 * fs));
    std::printf("ring decay at 1.8 kHz reduced %.2f dB\n", before - after);
    CHECK(before - after >= 6.0);
}

TEST_CASE("D zero-latency mode: 0 latency, exact at depth 0, causal (no pre-ringing), still reduces", "[zerolat]") {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        auto p = defaultParams(); p.lowLatency = true; p.depth = 10;
        CalmEngine probe; probe.prepare(fs, 256, 2); probe.setParams(p);
        CHECK(probe.latencySamples() == 0);
        const int n = int(fs * 3);
        const auto noise = pink(n, 0.05);
        const auto x = add(noise, sine(fs, 3000, 0.25, n));
        // depth 0 -> identity
        auto p0 = p; p0.depth = 0;
        const auto id = run(fs, p0, St{x, x});
        CHECK(maxAbsDiffDb(id.L, x, 0, n) < -100.0);
        // resonance reduction and pink balance
        const auto out = run(fs, p, St{x, x});
        const double red = toneDb(x, 3000, fs, n / 2, n) - toneDb(out.L, 3000, fs, n / 2, n);
        std::vector<double> fc; const auto a = thirdOctaves(x, n / 3, n, fs, &fc), b = thirdOctaves(out.L, n / 3, n, fs);
        double far = 0; for (size_t i = 0; i < a.size(); ++i) if (fc[i] >= 60 && (fc[i] < 1500 || fc[i] > 6000)) far = std::max(far, std::abs(b[i] - a[i]));
        // causality: an impulse after silence (with the filter adapted to the resonance) produces nothing before it
        const int M = probe.minPhaseTaps();
        auto y = x; for (int i = n / 2; i < n / 2 + M + 1500; ++i) y[size_t(i)] = 0; y[size_t(n / 2 + M + 1000)] = 1.0;
        const auto o2 = run(fs, p, St{y, y});
        double pre = 0; for (int i = n / 2 + M + 50; i < n / 2 + M + 1000; ++i) pre = std::max(pre, std::abs(o2.L[size_t(i)]));
        std::printf("zero-latency fs %g: resonance -%.2f dB, far bands %.2f dB, max |out| before an impulse (after the kernel tail) %.2e\n", fs, red, far, pre);
        CHECK(red >= 6.0);
        CHECK(far < 1.0);
        CHECK(pre < 1e-3);
    }
}

TEST_CASE("Default minimum-phase mode: latency N/2, exact at depth 0, reduces, no pre-ringing", "[minphase]") {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        auto p = defaultParams(); p.depth = 10;   // phase = Minimum
        CalmEngine probe; probe.prepare(fs, 256, 2); probe.setParams(p);
        const int lat = probe.latencySamples();
        CHECK(lat == CalmEngine::fftSizeFor(fs, 1) / 2);
        const int n = int(fs * 3);
        const auto x = add(pink(n, 0.05), sine(fs, 3000, 0.25, n));
        auto p0 = p; p0.depth = 0;
        CHECK(maxAbsDiffDb(run(fs, p0, St{x, x}).L, delayed(x, lat), lat, n) < -100.0);
        const auto out = run(fs, p, St{x, x});
        const double red = toneDb(x, 3000, fs, n / 2 - lat, n - lat) - toneDb(out.L, 3000, fs, n / 2, n);
        std::vector<double> fc; const auto a = thirdOctaves(x, n / 3, n - lat, fs, &fc), b = thirdOctaves(out.L, n / 3 + lat, n, fs);
        double far = 0; for (size_t i = 0; i < a.size(); ++i) if (fc[i] >= 60 && (fc[i] < 1500 || fc[i] > 6000)) far = std::max(far, std::abs(b[i] - a[i]));
        const int M = probe.minPhaseTaps();
        auto y = x; for (int i = n / 2; i < n / 2 + M + 1500; ++i) y[size_t(i)] = 0; y[size_t(n / 2 + M + 1000)] = 1.0;
        const auto o2 = run(fs, p, St{y, y});
        double pre = 0; for (int i = n / 2 + M + 50 + lat; i < n / 2 + M + 1000 + lat; ++i) pre = std::max(pre, std::abs(o2.L[size_t(i)]));
        std::printf("minimum phase fs %g: latency %d, resonance -%.2f dB, far bands %.2f dB, pre-impulse max %.1e\n", fs, lat, red, far, pre);
        CHECK(red >= 6.0); CHECK(far < 1.0); CHECK(pre < 1e-3);
    }
}

TEST_CASE("Quality (time resolution) keeps perfect reconstruction", "[quality]") {
    const double fs = 48000; const int n = int(fs * 2);
    const auto x = add(pink(n, 0.1), sine(fs, 3000, 0.3, n));
    for (int q = 0; q < 3; ++q) {
        auto p = lin(); p.depth = 0; p.quality = q;
        CHECK(maxAbsDiffDb(run(fs, p, St{x, x}).L, delayed(x, 2048), 4096, n) < -100.0);
        auto r = lin(); r.quality = q;
        const auto out = run(fs, r, St{x, x});
        const double red = toneDb(x, 3000, fs, n / 2 - 2048, n - 2048) - toneDb(out.L, 3000, fs, n / 2, n);
        std::printf("quality %d: resonance -%.2f dB\n", q, red);
        CHECK(red >= 5.0);
    }
}

TEST_CASE("Tilt section, focus, parallel band-pass, wet trim / out gain", "[side]") {
    const double fs = 48000; const int n = int(fs * 2);
    // low resonance at 200 Hz + high resonance at 6 kHz; detail tilt low -1 widens the low cuts (less selective)
    const auto x = add(add(pink(n, 0.05), sine(fs, 200, 0.25, n)), sine(fs, 6000, 0.25, n));
    auto red = [&](const CalmParams& p, double f) { const auto o = run(fs, p, St{x, x}); return toneDb(x, f, fs, n / 2 - 2048, n - 2048) - toneDb(o.L, f, fs, n / 2, n); };
    auto p = lin(); p.attackTiltHigh = 1.0;  // much slower attack in the highs -> still converges in steady state
    CHECK(red(p, 6000) > 3.0);
    // focus: +1 -> only R/S processed
    auto f = lin(); f.focus = 1.0; f.link = 0;
    const auto o = run(fs, f, St{x, x});
    CHECK(std::abs(toneDb(x, 6000, fs, n / 2 - 2048, n - 2048) - toneDb(o.L, 6000, fs, n / 2, n)) < 0.2);
    CHECK(toneDb(x, 6000, fs, n / 2 - 2048, n - 2048) - toneDb(o.R, 6000, fs, n / 2, n) > 3.0);
    // band-pass bands in parallel: two band-pass nodes at 200 Hz and 6 kHz both keep their regions processed
    auto b = lin(); b.bands[0].enabled = false;
    b.bands[2].enabled = true; b.bands[2].type = peq::BandType::BandPass; b.bands[2].freq = 200; b.bands[2].q = 2;
    b.bands[5].enabled = true; b.bands[5].type = peq::BandType::BandPass; b.bands[5].freq = 6000; b.bands[5].q = 2;
    CHECK(std::abs(CalmEngine::depthCurveDb(b, 200)) < 0.5);
    CHECK(std::abs(CalmEngine::depthCurveDb(b, 6000)) < 0.5);
    CHECK(CalmEngine::depthCurveDb(b, 1100) < -6.0);
    CHECK(red(b, 200) > 3.0); CHECK(red(b, 6000) > 3.0);
    // wet trim before mix vs out gain after mix
    auto t = lin(); t.depth = 0; t.mix = 0; t.trimDb = -12;   // mix 0 -> wet trim has no effect
    CHECK(maxAbsDiffDb(run(fs, t, St{x, x}).L, delayed(x, 2048), 4096, n) < -100.0);
    auto g = lin(); g.depth = 0; g.outDb = -6;
    const auto og = run(fs, g, St{x, x});
    CHECK(std::abs(rmsDb(og.L, 4096, n) - rmsDb(delayed(x, 2048), 4096, n) + 6.0) < 0.05);
}

TEST_CASE("C1 harmonic protect: moving harmonics kept, stationary resonance still cut", "[harmonic]") {
    const double fs = 48000; const int n = int(fs * 8);
    // voice-like source: f0 glides 170..260 Hz (period 2 s), harmonics 1/h with a formant envelope, plus a fixed 3.2 kHz ring
    std::vector<double> v(static_cast<size_t>(n)); double ph = 0;
    for (int i = 0; i < n; ++i) {
        const double f0 = 215 + 45 * std::sin(2 * kPi * i / (2.0 * fs));
        ph += 2 * kPi * f0 / fs; double s = 0;
        for (int h = 1; h * f0 < 9000; ++h) { const double f = h * f0; const double fm = 1.0 / (1 + std::pow((f - 2500) / 1500, 2)); s += (1.0 / h + 0.4 * fm) * std::sin(h * ph); }
        v[size_t(i)] = 0.05 * s;
    }
    const auto x = add(add(v, sine(fs, 3200, 0.08, n)), pink(n, 0.003));
    auto bandLoss = [&](const std::vector<double>& y) {
        // harmonic energy 1.2-6 kHz excluding 3.1-3.3 kHz, from 1/3-oct bands minus the tone region
        std::vector<double> fc; const auto a = thirdOctaves(x, n / 2, n - 2048, fs, &fc), b = thirdOctaves(y, n / 2 + 2048, n, fs);
        double ea = 0, eb = 0; for (size_t i = 0; i < a.size(); ++i) if (fc[i] > 1200 && fc[i] < 6000 && (fc[i] < 2800 || fc[i] > 3700)) { ea += std::pow(10, a[i] / 10); eb += std::pow(10, b[i] / 10); }
        return 10 * std::log10(ea / eb);
    };
    auto runP = [&](double prot) { auto p = lin(); p.depth = 10; p.harmonicProtect = prot; return run(fs, p, St{x, x}); };
    const auto o0 = runP(0.0), o1 = runP(1.0);
    const double h0 = bandLoss(o0.L), h1 = bandLoss(o1.L);
    const double r0 = toneDb(x, 3200, fs, n / 2 - 2048, n - 2048) - toneDb(o0.L, 3200, fs, n / 2, n);
    const double r1 = toneDb(x, 3200, fs, n / 2 - 2048, n - 2048) - toneDb(o1.L, 3200, fs, n / 2, n);
    std::printf("harmonic protect 0%%: harmonics -%.2f dB, fixed ring -%.2f dB | 100%%: harmonics -%.2f dB, fixed ring -%.2f dB\n", h0, r0, h1, r1);
    CHECK(h1 < h0 - 0.5);   // less damage to the moving harmonics (calibrated wide envelope: ~0.7 dB at Depth 10)
    CHECK(r1 > 4.0);        // the stationary resonance is still reduced
}

TEST_CASE("C6 auto gain compensates the level loss", "[autogain]") {
    const double fs = 48000; const int n = int(fs * 8);
    const auto x = add(add(pink(n, 0.05), sine(fs, 3000, 0.3, n)), sine(fs, 700, 0.3, n));
    auto p = lin(); p.depth = 10;   // (auto gain is limited to +-12 dB on purpose)
    const auto off = run(fs, p, St{x, x});
    p.autoGain = true; const auto on = run(fs, p, St{x, x});
    const double dIn = rmsDb(x, n / 2 - 2048, n - 2048), dOff = rmsDb(off.L, n / 2, n), dOn = rmsDb(on.L, n / 2, n);
    std::printf("auto gain: input %.2f dB, processed %.2f dB, with auto gain %.2f dB\n", dIn, dOff, dOn);
    CHECK(dIn - dOff > 1.0);
    CHECK(std::abs(dOn - dIn) < 0.3);
}

TEST_CASE("C9 assistant meters", "[meters]") {
    const double fs = 48000; const int n = int(fs * 3);
    auto meters = [&](const std::vector<double>& x, const CalmParams& p) {
        CalmEngine e; e.prepare(fs, 256, 2); e.setParams(p); auto L = x, R = x;
        for (int s = 0; s < n; s += 256) { double* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, std::min(256, n - s)); }
        return std::array<float, 3> { e.meterHarshDb.load(), e.meterAvgRedDb.load(), e.meterMaxRedHz.load() };
    };
    const auto pk = meters(pink(n, 0.1), lin());
    const auto rs = meters(add(pink(n, 0.05), sine(fs, 4000, 0.3, n)), lin());
    std::printf("meters pink: harsh %.2f avgRed %.2f | resonance: harsh %.2f avgRed %.2f maxAt %.0f Hz\n", pk[0], pk[1], rs[0], rs[1], rs[2]);
    CHECK(pk[1] < 0.3);
    CHECK(rs[0] > pk[0]);
    CHECK(rs[1] > 0.5);
    CHECK(std::abs(rs[2] - 4000.0f) < 150.0f);
}

TEST_CASE("C7 band listen: hear the removed part of one band", "[listen]") {
    const double fs = 48000; const int n = int(fs * 3);
    const auto x = add(add(pink(n, 0.03), sine(fs, 3000, 0.3, n)), sine(fs, 700, 0.3, n));
    auto p = lin(); p.depth = 10;
    p.bands[4].enabled = true; p.bands[4].type = peq::BandType::Bell; p.bands[4].freq = 3000; p.bands[4].q = 2; p.bands[4].gainDb = 0;
    p.listenBand = 5;
    const auto out = run(fs, p, St{x, x});
    const double t3 = toneDb(out.L, 3000, fs, n / 2, n), t7 = toneDb(out.L, 700, fs, n / 2, n);
    p.listenBand = 0; p.delta = true;
    const auto del = run(fs, p, St{x, x});
    const double d3 = toneDb(del.L, 3000, fs, n / 2, n), d7 = toneDb(del.L, 700, fs, n / 2, n);
    std::printf("band listen @3 kHz: 3k %.1f dB, 700 Hz %.1f dB | full delta: 3k %.1f dB, 700 Hz %.1f dB\n", t3, t7, d3, d7);
    CHECK(std::abs(t3 - d3) < 0.5);       // the band's removed part is fully audible
    CHECK(t3 - t7 > 15.0);                // other regions are filtered out
}

TEST_CASE("C2 learn finds the resonances", "[learn]") {
    const double fs = 48000; const int n = int(fs * 5);
    const auto x = add(add(pink(n, 0.05), sine(fs, 400, 0.15, n)), sine(fs, 3200, 0.15, n));
    CalmEngine e; e.prepare(fs, 256, 2); e.setParams(lin());
    auto L = x, R = x; e.requestLearn(3.0);
    for (int s = 0; s < n; s += 256) { double* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, std::min(256, n - s)); }
    REQUIRE(e.learnReadyCount.load() == 1);
    const auto peaks = findCurvePeaks(e.learnResult().data(), e.bins(), fs, e.fftSize(), 6, 1.5);
    bool f400 = false, f3200 = false;
    for (const auto& p : peaks) { std::printf("learn peak %.0f Hz  %.1f dB  Q %.1f\n", p.freq, p.valueDb, p.q); if (std::abs(p.freq / 400 - 1) < 0.1) f400 = true; if (std::abs(p.freq / 3200 - 1) < 0.1) f3200 = true; }
    CHECK(f400); CHECK(f3200);
    CHECK(peaks.size() <= 4);   // no spurious peaks on pink noise
}

TEST_CASE("C3 freeze moves a stationary resonance into a static notch", "[freeze]") {
    const double fs = 48000; const int n = int(fs * 8);
    const auto x = add(pink(n, 0.05), sine(fs, 3200, 0.25, n));
    auto p = lin();
    CalmEngine e; e.prepare(fs, 256, 2); e.setParams(p);
    auto L = x, R = x;
    for (int s = 0; s < n; s += 256) { double* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, std::min(256, n - s)); }
    const auto peaks = findCurvePeaks(e.freezeSource().data(), e.bins(), fs, e.fftSize(), 6, 1.0);
    REQUIRE(!peaks.empty());
    const int kTone = int(3200.0 * e.fftSize() / fs + 0.5);
    const double dynBefore = e.lastReduction(0)[size_t(kTone)];
    const double totBefore = toneDb(x, 3200, fs, n / 2 - 2048, n - 2048) - toneDb(L, 3200, fs, n / 2, n);
    // apply the strongest peak as a frozen notch
    auto q = p; q.freeze[0].enabled = true; q.freeze[0].freq = peaks[0].freq; q.freeze[0].gainDb = -std::min(peaks[0].valueDb, 12.0); q.freeze[0].q = std::max(peaks[0].q, 4.0);
    CalmEngine f; f.prepare(fs, 256, 2); f.setParams(q);
    auto L2 = x, R2 = x;
    for (int s = 0; s < n; s += 256) { double* ch[2] = {L2.data() + s, R2.data() + s}; f.process(ch, 2, std::min(256, n - s)); }
    const double dynAfter = f.lastReduction(0)[size_t(kTone)];
    const double totAfter = toneDb(x, 3200, fs, n / 2 - 2048, n - 2048) - toneDb(L2, 3200, fs, n / 2, n);
    std::printf("freeze: peak %.0f Hz %.1f dB | dynamic cut at the tone %.1f -> %.1f dB, total %.1f -> %.1f dB\n", peaks[0].freq, peaks[0].valueDb, dynBefore, dynAfter, totBefore, totAfter);
    CHECK(std::abs(peaks[0].freq / 3200 - 1) < 0.05);
    CHECK(dynAfter < dynBefore - 2.0);         // the dynamic part has less to do
    CHECK(std::abs(totAfter - totBefore) < 3.0);  // overall treatment similar
}
