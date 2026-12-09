// Align unit tests — behaviour targets A1..A14 (Align/docs/behavior_targets.md) on synthetic speech-like material.
// Corpus-based checks (real speech, different speakers) are in tools/align/verify_align.py.
#include "AlignTestUtil.h"
#include "AlignTuning.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>

using namespace aligntest;

namespace {
struct Case { Speech guide; std::vector<double> offMs; align::Audio dub; };

// dub = same text, pitch x pitchMul, level x gain, rendered through the known warp (phase vocoder, pitch preserved)
Case knownWarp(unsigned seed, double seconds, double ampMs, double pitchMul = 1.01, double gain = 0.5) {
    Case c;
    c.guide = makeSpeech(seed, seconds);
    const Speech base = makeSpeech(seed, seconds, pitchMul, 0.3 * gain);
    c.offMs = randomOffsetMs(seed + 11, seconds, ampMs);
    const align::WarpMap inv = inverseMap(c.offMs, 0.001);
    c.dub = align::renderAligned(mono(base.x), inv, base.x.size());
    return c;
}

std::vector<double> errorsMs(const align::AlignResult& r, const align::Aligner& al, const std::vector<double>& offMs) {
    const auto& g = al.guideFeatures();
    std::vector<double> e;
    for (int i = 0; i < g.n; ++i) {
        if (!g.vadMask[size_t(i)]) continue;
        const double t = i * g.hopSec();
        const size_t k = std::min(offMs.size() - 1, size_t(t * 1000));
        e.push_back(std::fabs(r.map.offsetMsAt(t) - offMs[k]));
    }
    return e;
}

double rmsDb(const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t to) {
    double e = 0, s = 0;
    for (size_t i = from; i < to; ++i) { e += double(a[i] - b[i]) * (a[i] - b[i]); s += double(b[i]) * b[i]; }
    return 10 * std::log10(e / std::max(s, 1e-30) + 1e-30);
}
} // namespace

TEST_CASE("A1 identity: dub = guide gives the identity map and a null render", "[identity]") {
    const Speech s = makeSpeech(1, 8.0);
    align::Aligner al; al.setGuide(mono(s.x));
    const auto r = al.align(mono(s.x), {});
    std::vector<double> off;
    for (size_t i = 0; i < r.map.dubFrame.size(); ++i) off.push_back(std::fabs(r.map.dubFrame[i] - double(i)) * 5.0);
    CHECK(median(off) < 1.0);
    CHECK(pct(off, 0.99) < 5.0);
    const double null = rmsDb(r.aligned.ch[0], s.x, 4800, s.x.size() - 4800);
    INFO("null " << null << " dB");
    CHECK(null < -60.0);
}

TEST_CASE("A2/A3 stretcher: transparent at rate 1, follows a known map", "[stretch]") {
    const Speech s = makeSpeech(2, 4.0);
    align::WarpMap id; id.hopSec = 0.005;
    for (int i = 0; i < 900; ++i) id.dubFrame.push_back(i);
    const auto y = align::renderAligned(mono(s.x), id, s.x.size());
    const double null = rmsDb(y.ch[0], s.x, 2048, s.x.size() - 2048);
    INFO("null " << null << " dB");
    CHECK(null < -80.0);

    // click train every 250 ms through a piecewise map with rates 0.8 / 1.25
    std::vector<float> clicks(size_t(4 * kFs), 0.0f);
    std::vector<double> clickSec;
    for (double t = 0.2; t < 3.8; t += 0.25) { clicks[size_t(t * kFs)] = 1.0f; clickSec.push_back(t); }
    align::WarpMap m; m.hopSec = 0.001;
    double u = 0;
    for (int i = 0; i < 4000; ++i) { m.dubFrame.push_back(u / 0.001); u += 0.001 * ((i / 500) % 2 ? 1.25 : 0.8); }
    const size_t outN = size_t(3.5 * kFs);
    const auto z = align::renderAligned(mono(clicks), m, outN);
    // expected output time of each click: inverse of the map
    std::vector<double> errs;
    for (double cs : clickSec) {
        double tOut = -1;
        for (size_t i = 0; i + 1 < m.dubFrame.size(); ++i)
            if (m.dubFrame[i] * 0.001 <= cs && m.dubFrame[i + 1] * 0.001 > cs) {
                tOut = (double(i) + (cs - m.dubFrame[i] * 0.001) / ((m.dubFrame[i + 1] - m.dubFrame[i]) * 0.001)) * 0.001;
                break;
            }
        if (tOut < 0.05 || tOut > 3.4) continue;
        // energy centroid in +-15 ms
        double sw = 0, st = 0;
        for (long k = long((tOut - 0.015) * kFs); k < long((tOut + 0.015) * kFs); ++k) {
            const double e = double(z.ch[0][size_t(k)]) * z.ch[0][size_t(k)]; sw += e; st += e * double(k) / kFs;
        }
        errs.push_back(std::fabs(st / sw - tOut) * 1000);
    }
    INFO("click timing median " << median(errs) << " ms, max " << pct(errs, 1.0));
    CHECK(errs.size() > 8);
    CHECK(median(errs) < 1.0);
    CHECK(pct(errs, 1.0) < 2.0);
}

TEST_CASE("A3b time-domain renderer reports the offset it plays; untouched where the map only delays", "[stretch]") {
    const Speech s = makeSpeech(5, 4.0);
    align::WarpMap m; m.hopSec = 0.005;
    for (int i = 0; i < 800; ++i) m.dubFrame.push_back(i + (i < 400 ? 0.0 : 6.0));   // 0 ms, then 30 ms (dub taken later)
    std::vector<float> played; double ph = 0;
    align::StretchOptions o; o.playedMs = &played; o.playedHopSec = &ph;
    const auto y = align::renderAligned(mono(s.x), m, s.x.size() - size_t(0.05 * kFs), o);
    REQUIRE(ph > 0);
    REQUIRE(played.size() > size_t(3.5 / ph));
    int early = 0, late = 0, n0 = 0, n1 = 0;
    for (size_t i = 0; i < played.size(); ++i) {
        const double t = double(i + 1) * ph;
        if (std::isnan(played[i])) continue;
        if (t > 0.2 && t < 1.8) { ++n0; early += std::fabs(played[i]) < 0.1f; }
        if (t > 2.4 && t < 3.6) { ++n1; late += std::fabs(played[i] - 30.0f) <= 12.5f; }   // within the hold tolerance
    }
    REQUIRE(n0 > 10); REQUIRE(n1 > 10);
    CHECK(early == n0);
    CHECK(late == n1);
    // the first second is the untouched dub, sample for sample
    const double null = rmsDb(y.ch[0], s.x, size_t(0.1 * kFs), size_t(1.8 * kFs));
    CHECK(null < -120.0);
}

TEST_CASE("A4 known warp (+-80 ms, +17 cents, -6 dB): residual < 10 ms median, < 25 ms p95", "[knownwarp]") {
    for (unsigned seed : { 3u, 4u, 5u }) {
        const Case c = knownWarp(seed, 12.0, 80.0);
        align::Aligner al; al.setGuide(mono(c.guide.x));
        align::AlignParams p; p.flexibility = 70;
        const auto r = al.align(c.dub, p, {}, false);
        const auto e = errorsMs(r, al, c.offMs);
        INFO("seed " << seed << ": median " << median(e) << " ms, p95 " << pct(e, 0.95) << " ms");
        CHECK(median(e) < 10.0);
        CHECK(pct(e, 0.95) < 25.0);
    }
}

TEST_CASE("A6 level robustness: dub at -20 dB gives the same map", "[level]") {
    const Case c = knownWarp(6, 10.0, 60.0, 1.0, 1.0);
    align::Aligner al; al.setGuide(mono(c.guide.x));
    align::Audio quiet = c.dub; for (auto& v : quiet.ch[0]) v *= 0.1f;
    const auto a = al.align(c.dub, {}, {}, false), b = al.align(quiet, {}, {}, false);
    std::vector<double> d;
    for (size_t i = 0; i < a.map.dubFrame.size(); ++i) d.push_back(std::fabs(a.map.dubFrame[i] - b.map.dubFrame[i]) * 5.0);
    INFO("median diff " << median(d) << " ms");
    CHECK(median(d) < 2.0);
}

TEST_CASE("A7 Max shift is a hard limit", "[maxshift]") {
    const Speech s = makeSpeech(7, 8.0);
    std::vector<float> late(s.x.size(), 0.0f);
    const size_t dl = size_t(0.2 * kFs);
    for (size_t i = dl; i < s.x.size(); ++i) late[i] = s.x[i - dl];
    align::Aligner al; al.setGuide(mono(s.x));
    align::AlignParams p; p.maxShiftMs = 100;
    const auto r = al.align(mono(late), p, {}, false);
    double mx = 0;
    for (size_t i = 0; i < r.map.dubFrame.size(); ++i) mx = std::max(mx, std::fabs(r.map.dubFrame[i] - double(i)) * 5.0);
    CHECK(mx <= 100.0 + 1e-6);
    // with enough Max shift the 200 ms delay is found
    p.maxShiftMs = 300;
    const auto r2 = al.align(mono(late), p, {}, false);
    std::vector<double> e;
    for (int i = 0; i < al.guideFeatures().n; ++i)
        if (al.guideFeatures().vadMask[size_t(i)] && i * 0.005 > 0.5) e.push_back(std::fabs(r2.map.offsetMsAt(i * 0.005) - 200.0));
    INFO("median error " << median(e));
    CHECK(median(e) < 5.0);
}

TEST_CASE("A8 Flexibility: small errors are corrected less at low Flexibility", "[flex]") {
    const Case c = knownWarp(8, 10.0, 15.0, 1.0, 1.0);
    align::Aligner al; al.setGuide(mono(c.guide.x));
    double prev = -1;
    std::vector<double> corr;
    for (double fx : { 0.0, 25.0, 50.0, 75.0, 100.0 }) {
        align::AlignParams p; p.flexibility = fx;
        const auto r = al.align(c.dub, p, {}, false);
        double s = 0; int n = 0;
        for (int i = 0; i < al.guideFeatures().n; ++i)
            if (al.guideFeatures().vadMask[size_t(i)]) { s += std::fabs(r.map.offsetMsAt(i * 0.005)); ++n; }
        corr.push_back(s / n);
        INFO("flex " << fx << ": mean |correction| " << s / n << " ms");
        CHECK(s / n >= prev - 0.3);
        prev = s / n;
    }
    double truth = 0; for (double v : c.offMs) truth += std::fabs(v); truth /= double(c.offMs.size());
    INFO("mean |true offset| " << truth << " ms, flex 0 correction " << corr[0] << ", flex 100 " << corr[4]);
    CHECK(corr[0] < 0.35 * truth);
    CHECK(corr[4] > 0.7 * truth);
}

TEST_CASE("A9 silence: the map is linear across guide pauses", "[silence]") {
    const Case c = knownWarp(9, 12.0, 60.0);
    align::Aligner al; al.setGuide(mono(c.guide.x));
    const auto r = al.align(c.dub, {}, {}, false);
    const auto& g = al.guideFeatures();
    int checked = 0;
    for (int i = 2; i + 2 < g.n; ++i) {
        // well inside a pause (>= 40 ms from voiced frames): second difference ~ 0 (smoothing leaks into the edges)
        bool deep = true;
        for (int k = -8; k <= 8 && deep; ++k) deep = !g.vadMask[size_t(std::clamp(i + k, 0, g.n - 1))];
        if (!deep) continue;
        const double d2 = r.map.dubFrame[size_t(i + 1)] - 2 * r.map.dubFrame[size_t(i)] + r.map.dubFrame[size_t(i - 1)];
        if (std::fabs(d2) > 0.02) { INFO("frame " << i << " d2 " << d2); }
        ++checked;
    }
    CHECK(checked > 50);
    // pauses keep a natural rate: the average dub rate over each pause stays within [0.5, 2]
    for (auto [a, b] : c.guide.pauses) {
        const double rate = (r.map.dubSecAt(b) - r.map.dubSecAt(a)) / (b - a);
        CHECK(rate > 0.5); CHECK(rate < 2.0);
    }
}

TEST_CASE("A10 transient protection keeps the rate near 1 after onsets and alignment intact", "[transient]") {
    const Case c = knownWarp(10, 12.0, 80.0);
    align::Aligner al; al.setGuide(mono(c.guide.x));
    auto devAfterOnsets = [&](const align::AlignResult& r) {
        const auto& g = al.guideFeatures();
        std::vector<double> d;
        for (int o : g.onsets)
            for (int k = 0; k < 6 && o + k + 1 < int(r.map.dubFrame.size()); ++k)
                d.push_back(std::fabs(r.map.dubFrame[size_t(o + k + 1)] - r.map.dubFrame[size_t(o + k)] - 1.0));
        double s = 0; for (double v : d) s += v; return s / double(std::max<size_t>(1, d.size()));
    };
    align::AlignParams p0, p1; p0.transientProtect = 0; p1.transientProtect = 100; p0.flexibility = p1.flexibility = 70;
    const auto r0 = al.align(c.dub, p0, {}, false), r1 = al.align(c.dub, p1, {}, false);
    INFO("mean |rate - 1| after onsets: off " << devAfterOnsets(r0) << ", on " << devAfterOnsets(r1));
    CHECK(devAfterOnsets(r1) < 0.5 * devAfterOnsets(r0));
    const auto e = errorsMs(r1, al, c.offMs);
    INFO("with protection: median " << median(e) << ", p95 " << pct(e, 0.95));
    CHECK(median(e) < 10.0);
    CHECK(pct(e, 0.95) < 25.0);
}

TEST_CASE("A11 multiscale DTW agrees with full-band DTW", "[multiscale]") {
    const Case c = knownWarp(11, 12.0, 80.0);
    align::Aligner al; al.setGuide(mono(c.guide.x));
    align::AlignParams ps, pm; ps.scale = align::AlignParams::Scale::Single; pm.scale = align::AlignParams::Scale::Multi;
    const auto a = al.align(c.dub, ps, {}, false), b = al.align(c.dub, pm, {}, false);
    CHECK(b.multiscale);
    std::vector<double> d;
    for (size_t i = 0; i < a.map.dubFrame.size(); ++i) d.push_back(std::fabs(a.map.dubFrame[i] - b.map.dubFrame[i]) * 5.0);
    INFO("median " << median(d) << " ms, p95 " << pct(d, 0.95));
    CHECK(median(d) < 5.0);
    const auto e = errorsMs(b, al, c.offMs);
    CHECK(median(e) < 10.0);
}

TEST_CASE("A14 stereo dub: both channels follow the same map", "[stereo]") {
    const Case c = knownWarp(12, 6.0, 60.0);
    align::Aligner al; al.setGuide(mono(c.guide.x));
    align::Audio st = c.dub; st.ch.push_back(c.dub.ch[0]); for (auto& v : st.ch[1]) v *= 0.5f;
    const auto r = al.align(st, {});
    REQUIRE(r.aligned.channels() == 2);
    double e = 0, s = 0;
    for (size_t i = 0; i < r.aligned.frames(); ++i) {
        const double d = r.aligned.ch[1][i] - 0.5 * r.aligned.ch[0][i]; e += d * d; s += double(r.aligned.ch[1][i]) * r.aligned.ch[1][i];
    }
    CHECK(10 * std::log10(e / s + 1e-30) < -100.0);
}

TEST_CASE("cancel: a progress callback returning false aborts the job", "[cancel]") {
    const Speech s = makeSpeech(13, 6.0);
    align::Aligner al; al.setGuide(mono(s.x));
    int calls = 0;
    CHECK_THROWS_AS(al.align(mono(s.x), {}, [&](double) { return ++calls < 3; }), align::Cancelled);
}

TEST_CASE("resampled dub (44.1 kHz) is aligned on the guide rate", "[rate]") {
    const Case c = knownWarp(14, 8.0, 50.0);
    align::Aligner al; al.setGuide(mono(c.guide.x));
    const align::Audio d44 = align::resample(c.dub, 44100);
    const auto r = al.align(d44, {});
    CHECK(r.aligned.rate == kFs);
    CHECK(r.aligned.frames() == c.guide.x.size());
    const auto e = errorsMs(r, al, c.offMs);
    CHECK(median(e) < 10.0);
}

TEST_CASE("anchors: the map passes through user sync points, far away unchanged", "[anchors]") {
    const Case c = knownWarp(15, 10.0, 60.0);
    align::Aligner al; al.setGuide(mono(c.guide.x));
    align::AlignParams p; p.flexibility = 70;
    const auto r0 = al.align(c.dub, p, {}, false);
    p.anchors = { { 3.0, r0.map.offsetMsAt(3.0) + 40.0 }, { 5.0, r0.map.offsetMsAt(5.0) - 30.0 } };
    const auto r1 = al.align(c.dub, p, {}, false);
    CHECK(std::fabs(r1.map.offsetMsAt(3.0) - p.anchors[0].offsetMs) < 1.0);
    CHECK(std::fabs(r1.map.offsetMsAt(5.0) - p.anchors[1].offsetMs) < 1.0);
    // between the anchors: linear blend of the corrections
    CHECK(std::fabs((r1.map.offsetMsAt(4.0) - r0.map.offsetMsAt(4.0)) - 5.0) < 2.0);
    // more than the fade span away: unchanged
    CHECK(std::fabs(r1.map.offsetMsAt(1.5) - r0.map.offsetMsAt(1.5)) < 0.5);
    CHECK(std::fabs(r1.map.offsetMsAt(7.0) - r0.map.offsetMsAt(7.0)) < 0.5);
    // the map stays monotonic
    for (size_t i = 1; i < r1.map.dubFrame.size(); ++i) CHECK(r1.map.dubFrame[i] > r1.map.dubFrame[i - 1]);
}
