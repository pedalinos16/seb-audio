#include "EssTestUtil.h"
#include "../tools/test_signals/Signals.h"
#include <catch2/catch_test_macros.hpp>
#include <cstdio>

using namespace esstest;

namespace {
struct SegStats { double sibDb = 0, voicedDb = 0, voicedMaxDb = 0; };
// per-segment level change (output vs. input, latency compensated), excluding transitions
SegStats segmentChange(const esssig::Segmented& s, const std::vector<double>& out, int lat) {
    double eiS = 0, eoS = 0, eiV = 0, eoV = 0; double vmax = 0;
    // per-voiced-segment max change
    int i0 = -1; double ei = 0, eo = 0;
    const int n = int(s.x.size());
    for (int i = 0; i + lat < n; ++i) {
        const double a = s.x[size_t(i)], b = out[size_t(i + lat)];
        if (s.isSib[size_t(i)] == 1) { eiS += a * a; eoS += b * b; }
        if (s.isSib[size_t(i)] == 0) {
            eiV += a * a; eoV += b * b;
            if (i0 < 0) { i0 = i; ei = eo = 0; }
            ei += a * a; eo += b * b;
        } else if (i0 >= 0) { vmax = std::max(vmax, std::abs(10 * std::log10(eo / ei))); i0 = -1; }
    }
    return { 10 * std::log10(eoS / eiS), 10 * std::log10(eoV / eiV), vmax };
}
}

TEST_CASE("T12 Single Vocal: sibilant bursts reduced >= 6 dB, voiced parts < 0.5 dB", "[vocal]") {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        const auto s = esssig::vowelWithSibilants(fs);
        EssParams p; p.mode = DetectMode::SingleVocal; p.thresholdDb = -40; p.rangeDb = 12; p.hpHz = 4500; p.lpHz = 20000; p.lookaheadMs = 2;
        const auto out = run(fs, p, Stereo{s.x, s.x});
        EssEngine probe; probe.prepare(fs, 256, 2); const int lat = probe.latencyFor(p);
        const auto st = segmentChange(s, out.L, lat);
        std::printf("Single Vocal fs %g (latency %d): sibilants %.2f dB, voiced %.3f dB (worst segment %.3f dB)\n", fs, lat, st.sibDb, st.voicedDb, st.voicedMaxDb);
        CHECK(st.sibDb <= -6.0);
        CHECK(st.voicedMaxDb < 0.5);
        // Allround at the same settings for comparison (reduces the voiced HF as well)
        p.mode = DetectMode::Allround;
        const auto outA = run(fs, p, Stereo{s.x, s.x});
        EssEngine probeA; probeA.prepare(fs, 256, 2);
        const auto sa = segmentChange(s, outA.L, probeA.latencyFor(p));
        std::printf("  Allround same settings: sibilants %.2f dB, voiced %.3f dB\n", sa.sibDb, sa.voicedDb);
    }
}

TEST_CASE("T13 bright voiced tone: Single Vocal < 1 dB, Allround may reduce", "[vocal]") {
    const double fs = 48000; const int n = int(fs * 1.5);
    const auto x = esssig::brightVoiced(fs, n);
    EssParams p; p.mode = DetectMode::SingleVocal; p.thresholdDb = -46; p.rangeDb = 12; p.hpHz = 4500;   // acts like -40
    const auto outV = run(fs, p, Stereo{x, x});
    p.mode = DetectMode::Allround;
    const auto outA = run(fs, p, Stereo{x, x});
    const double rV = rmsDb(x, n / 3, n - 2000) - rmsDb(outV.L, n / 3, n - 2000);
    const double rA = rmsDb(x, n / 3, n - 2000) - rmsDb(outA.L, n / 3, n - 2000);
    std::printf("bright voiced: Single Vocal reduces %.2f dB, Allround reduces %.2f dB\n", rV, rA);
    CHECK(rV < 1.0);
    CHECK(rA > 1.0);
}

TEST_CASE("E1 auto threshold: same treatment for quiet and loud passages", "[auto]") {
    const double fs = 48000;
    const auto s = esssig::vowelWithSibilants(fs);
    auto measure = [&](bool autoThr, double gain) {
        EssParams p; p.mode = DetectMode::SingleVocal; p.rangeDb = 12; p.hpHz = 4500;
        p.autoThreshold = autoThr; p.thresholdDb = autoThr ? -14.0 : -35.0;
        auto x = s.x; for (auto& v : x) v *= gain;
        const auto out = run(fs, p, Stereo{x, x});
        EssEngine probe; probe.prepare(fs, 256, 2); const int lat = probe.latencyFor(p);
        double ei = 0, eo = 0;
        for (size_t i = 0; i + size_t(lat) < x.size(); ++i) if (s.isSib[i] == 1 && i > size_t(fs)) { ei += x[i] * x[i]; eo += out.L[i + size_t(lat)] * out.L[i + size_t(lat)]; }
        return 10 * std::log10(eo / ei);
    };
    const double m0 = measure(false, 1.0), m1 = measure(false, 0.1), a0 = measure(true, 1.0), a1 = measure(true, 0.1);
    std::printf("fixed threshold: loud %.2f dB, quiet (-20 dB) %.2f dB | auto threshold: loud %.2f dB, quiet %.2f dB\n", m0, m1, a0, a1);
    CHECK(std::abs(m0 - m1) > 4.0);   // fixed threshold depends on level
    CHECK(std::abs(a0 - a1) < 1.0);   // auto threshold does not
    CHECK(a0 < -4.0);
}

TEST_CASE("E4 separate S and SH amounts", "[ssh]") {
    const double fs = 48000;
    const auto s = esssig::vowelWithSAndSH(fs);
    auto measure = [&](double sAmt, double shAmt, int label) {
        EssParams p; p.mode = DetectMode::SingleVocal; p.thresholdDb = -40; p.rangeDb = 12; p.hpHz = 2000; p.sAmount = sAmt; p.shAmount = shAmt;
        const auto out = run(fs, p, Stereo{s.x, s.x});
        EssEngine probe; probe.prepare(fs, 256, 2); const int lat = probe.latencyFor(p);
        double ei = 0, eo = 0;
        for (size_t i = 0; i + size_t(lat) < s.x.size(); ++i) if (s.isSib[i] == label) { ei += s.x[i] * s.x[i]; eo += out.L[i + size_t(lat)] * out.L[i + size_t(lat)]; }
        return 10 * std::log10(eo / ei);
    };
    const double sOnly_S = measure(1, 0, 1), sOnly_SH = measure(1, 0, 2), shOnly_S = measure(0, 1, 1), shOnly_SH = measure(0, 1, 2), both_S = measure(1, 1, 1), both_SH = measure(1, 1, 2);
    std::printf("S only: S %.2f dB, SH %.2f dB | SH only: S %.2f dB, SH %.2f dB | both: S %.2f, SH %.2f dB\n", sOnly_S, sOnly_SH, shOnly_S, shOnly_SH, both_S, both_SH);
    CHECK(sOnly_S < -6.0); CHECK(sOnly_SH > -1.5);
    CHECK(shOnly_SH < -6.0); CHECK(shOnly_S > -1.5);
    CHECK(both_S < -6.0); CHECK(both_SH < -6.0);
}

TEST_CASE("E2 spectral mode: only the sibilant's bins are reduced", "[spectral]") {
    const double fs = 48000;
    auto s = esssig::vowelWithSibilants(fs);
    const int n = int(s.x.size());
    // add a constant 'air' partial at 14 kHz and a 3 kHz partial (both must survive the de-essing)
    for (int i = 0; i < n; ++i) s.x[size_t(i)] += 0.02 * std::sin(2 * kPi * 14000 * i / fs) + 0.02 * std::sin(2 * kPi * 3000 * i / fs);
    auto measure = [&](Processing proc, double& sib, double& air) {
        EssParams p; p.mode = DetectMode::SingleVocal; p.thresholdDb = -46; p.rangeDb = 12; p.hpHz = 4500; p.processing = proc;   // acts like -40 (threshold law)
        const auto out = run(fs, p, Stereo{s.x, s.x});
        EssEngine probe; probe.prepare(fs, 256, 2); const int lat = probe.latencyFor(p);
        // burst segments: total level change and the 14 kHz partial (correlation) inside them
        double ei = 0, eo = 0, ai = 0, ao = 0, bi = 0, bo = 0;
        for (int i = 0; i + lat < n; ++i) {
            if (s.isSib[size_t(i)] != 1) continue;
            const double a = s.x[size_t(i)], b = out.L[size_t(i + lat)];
            ei += a * a; eo += b * b;
            const double c = std::cos(2 * kPi * 14000 * i / fs), sn = std::sin(2 * kPi * 14000 * i / fs);
            ai += a * c; bi += a * sn; ao += b * c; bo += b * sn;
        }
        sib = 10 * std::log10(eo / ei); air = 10 * std::log10((ao * ao + bo * bo) / (ai * ai + bi * bi));
    };
    double sS, aS, sP, aP; measure(Processing::Spectral, sS, aS); measure(Processing::Split, sP, aP);
    std::printf("spectral: sibilants %.2f dB, 14 kHz air %.2f dB | split: sibilants %.2f dB, air %.2f dB\n", sS, aS, sP, aP);
    CHECK(sS < -6.0);
    CHECK(aS > -1.0);   // air kept
    CHECK(aP < -3.0);   // split band would have reduced it
    // exact reconstruction when nothing is reduced
    EssParams z; z.processing = Processing::Spectral; z.thresholdDb = 0; z.mode = DetectMode::Allround;
    const auto o = run(fs, z, Stereo{s.x, s.x});
    EssEngine pr; pr.prepare(fs, 256, 2);
    CHECK(maxAbsDiffDb(o.L, delayed(s.x, pr.latencyFor(z)), 4000) < -100.0);
}

TEST_CASE("E3 learn suggests detection band and threshold", "[learn]") {
    const double fs = 48000;
    const auto s = esssig::vowelWithSibilants(fs, 8);
    EssParams p; p.mode = DetectMode::SingleVocal; p.hpHz = 3000; p.lpHz = 20000;
    EssEngine e; e.prepare(fs, 256, 2); e.setParams(p);
    auto L = s.x, R = s.x; const int n = int(L.size());
    e.requestLearn(double(n) / fs - 0.1);
    for (int st = 0; st < n; st += 256) { double* ch[2] = {L.data() + st, R.data() + st}; e.process(ch, 2, std::min(256, n - st)); }
    REQUIRE(e.learnReadyCount.load() == 1);
    const auto sug = e.learnSuggestion();
    std::printf("learn: HP %.0f Hz, LP %.0f Hz, threshold %.1f dB (%ld frames)\n", sug.hpHz, sug.lpHz, sug.thresholdDb, sug.frames);
    CHECK(sug.valid);
    CHECK(sug.hpHz > 4000); CHECK(sug.hpHz < 5600);
    CHECK(sug.lpHz > 8500); CHECK(sug.lpHz < 11500);
    CHECK(sug.thresholdDb > -45); CHECK(sug.thresholdDb < -12);
}

TEST_CASE("E6 statistics: one event per sibilant", "[stats]") {
    const double fs = 48000;
    const auto s = esssig::vowelWithSibilants(fs);   // 6 bursts
    EssParams p; p.mode = DetectMode::SingleVocal; p.thresholdDb = -46; p.rangeDb = 12; p.hpHz = 4500;   // acts like -40
    EssEngine e; e.prepare(fs, 256, 2); e.setParams(p);
    auto L = s.x, R = s.x; const int n = int(L.size()); int framesWithEvent = 0; float maxEv = 0; ess::DisplayFrame f;
    for (int st = 0; st < n; st += 256) {
        double* ch[2] = {L.data() + st, R.data() + st}; e.process(ch, 2, std::min(256, n - st));
        while (e.display.pop(f)) if (f.eventDb > 0) { ++framesWithEvent; maxEv = std::max(maxEv, f.eventDb); }
    }
    std::printf("events: %d (frames with event marker %d), max event reduction %.1f dB\n", e.eventCount.load(), framesWithEvent, maxEv);
    CHECK(e.eventCount.load() == 6);
    CHECK(framesWithEvent == 6);
    CHECK(maxEv > 10.0f);
}
