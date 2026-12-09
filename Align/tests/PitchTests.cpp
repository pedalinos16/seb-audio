// Phase C: pitch tracking, pitch alignment (C1-C4) and level alignment (C5) on synthetic singing.
#include "dsp/FFT.h"
#include <complex>
#include "AlignTestUtil.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>

using namespace aligntest;

namespace {
struct Pair { Singing guide, dubBase; std::vector<double> offMs; align::Audio dub; };
Pair singPair(unsigned seed, double secs, double detune, double gVib, double dVib, double warpMs = 40, double formShift = 1.08) {
    Pair p;
    p.guide = makeSinging(seed, secs, 0, gVib, 5.0);
    p.dubBase = makeSinging(seed, secs, detune, dVib, 5.8, seed + 7, formShift, 0.25);
    p.offMs = randomOffsetMs(seed + 3, secs, warpMs);
    p.dub = align::renderAligned(mono(p.dubBase.x), inverseMap(p.offMs, 0.001), p.dubBase.x.size());
    return p;
}
// pitch of a rendered signal vs a reference contour (both cents per 5 ms frame), frames voiced in both
std::vector<double> centsErr(const std::vector<float>& a, const std::vector<float>& b) {
    std::vector<double> e;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        if (a[i] != align::kUnvoiced && b[i] != align::kUnvoiced) e.push_back(std::fabs(a[i] - b[i]));
    return e;
}
align::PitchTrack track(const std::vector<float>& x) { return align::trackPitch(x, kFs, int(x.size() / 240) + 1, 0.005); }
// vibrato depth: contour minus its 240 ms running median, RMS x sqrt 2, over voiced runs
double vibratoDepth(const std::vector<float>& c) {
    double s = 0; int n = 0;
    for (size_t i = 0; i < c.size();) {
        if (c[i] == align::kUnvoiced) { ++i; continue; }
        size_t j = i; while (j < c.size() && c[j] != align::kUnvoiced) ++j;
        if (j - i > 60)
            for (size_t k = i + 24; k + 24 < j; ++k) {
                std::vector<float> w(c.begin() + long(k - 24), c.begin() + long(k + 25));
                std::nth_element(w.begin(), w.begin() + 24, w.end());
                s += double(c[k] - w[24]) * (c[k] - w[24]); ++n;
            }
        i = j;
    }
    return n ? std::sqrt(2.0 * s / n) : 0.0;
}
}

TEST_CASE("pitch tracker on synthetic singing", "[pitchtrack]") {
    const Singing s = makeSinging(71, 8.0, 0, 30, 5.5);
    const auto pt = track(s.x);
    const auto e = centsErr(pt.cents, s.truthCents);
    int agree = 0, total = 0;
    for (size_t i = 0; i < s.truthCents.size() && i < pt.cents.size(); ++i)
        if (s.truthCents[i] != align::kUnvoiced) { ++total; agree += pt.cents[i] != align::kUnvoiced; }
    INFO("median error " << median(e) << " ct, p95 " << pct(e, 0.95) << ", voiced recall " << double(agree) / total);
    CHECK(median(e) < 5.0);
    CHECK(pct(e, 0.95) < 25.0);
    CHECK(double(agree) / total > 0.9);
}

TEST_CASE("C1 pitch amount 100 %: dub contour within 10 cents of the guide", "[pitch]") {
    const Pair p = singPair(72, 10.0, 60, 25, 45);
    align::Aligner al; al.setGuide(mono(p.guide.x));
    align::AlignParams ap; ap.pitch = align::AlignParams::Pitch::Contour; ap.pitchAmount = 100; ap.flexibility = 70;
    const auto r = al.align(p.dub, ap);
    const auto before = centsErr(r.dubPitchMapped, al.guidePitch().cents);
    const auto out = track(r.aligned.ch[0]);
    const auto after = centsErr(out.cents, al.guidePitch().cents);
    INFO("before: median " << median(before) << " ct; after: median " << median(after) << " ct, p90 " << pct(after, 0.9));
    CHECK(median(before) > 25.0);
    CHECK(median(after) < 10.0);
}

TEST_CASE("C2 keep vibrato: note pitch follows, own vibrato depth kept within 20 %", "[vibrato]") {
    const Pair p = singPair(73, 10.0, 60, 0, 50, 30);
    align::Aligner al; al.setGuide(mono(p.guide.x));
    align::AlignParams ap; ap.pitch = align::AlignParams::Pitch::Notes; ap.pitchAmount = 100; ap.flexibility = 70;
    const auto r = al.align(p.dub, ap);
    const auto out = track(r.aligned.ch[0]);
    const double dIn = vibratoDepth(r.dubPitchMapped), dOut = vibratoDepth(out.cents), dGuide = vibratoDepth(al.guidePitch().cents);
    // note pitch: running means over two vibrato periods (345 ms) compared, fully voiced windows only
    std::vector<double> noteErr;
    const auto& gc = al.guidePitch().cents;
    for (size_t k = 34; k + 34 < std::min(out.cents.size(), gc.size()); ++k) {
        bool ok = true; double sa = 0, sb = 0;
        for (size_t q = k - 34; q <= k + 34 && ok; ++q) { ok = out.cents[q] != align::kUnvoiced && gc[q] != align::kUnvoiced; sa += out.cents[q]; sb += gc[q]; }
        if (ok) noteErr.push_back(std::fabs(sa - sb) / 69.0);
    }
    INFO("vibrato depth: dub " << dIn << " ct, output " << dOut << " ct, guide " << dGuide << " ct; note error median " << median(noteErr));
    CHECK(std::fabs(dOut - dIn) < 0.2 * dIn);
    CHECK(median(noteErr) < 10.0);
    // contour mode instead copies the guide (no vibrato)
    ap.pitch = align::AlignParams::Pitch::Contour;
    const auto r2 = al.align(p.dub, ap);
    const double dC = vibratoDepth(track(r2.aligned.ch[0]).cents);
    INFO("contour mode output vibrato " << dC);
    CHECK(dC < 0.5 * dIn);
}

TEST_CASE("C3 pitch amount 0 % / off: pitch untouched", "[pitch]") {
    const Pair p = singPair(74, 8.0, 60, 0, 30);
    align::Aligner al; al.setGuide(mono(p.guide.x));
    align::AlignParams a0; a0.flexibility = 70;
    align::AlignParams a1 = a0; a1.pitch = align::AlignParams::Pitch::Contour; a1.pitchAmount = 0;
    const auto r0 = al.align(p.dub, a0), r1 = al.align(p.dub, a1);
    const auto e = centsErr(track(r0.aligned.ch[0]).cents, track(r1.aligned.ch[0]).cents);
    INFO("median " << median(e));
    CHECK(median(e) < 1.0);
    double d = 0; for (size_t i = 0; i < r0.aligned.frames(); ++i) d = std::max(d, double(std::fabs(r0.aligned.ch[0][i] - r1.aligned.ch[0][i])));
    CHECK(d < 1e-6);   // amount 0 renders exactly like pitch off
}

TEST_CASE("C4 formant preservation: spectral LPC envelope stays within 2 dB for +-3 semitones", "[formant]") {
    const Singing s = makeSinging(75, 6.0, 0, 0, 5.0);
    align::WarpMap id; id.hopSec = 0.005; for (int i = 0; i < 1300; ++i) id.dubFrame.push_back(i);
    // average LPC envelope (order 48, Levinson) of voiced 40 ms frames on a 300 Hz .. 4 kHz grid, in dB
    auto ltas = [](const std::vector<float>& x) {
        const int W = 1920, order = 48;
        std::vector<double> acc(60, 0.0); int nfr = 0;
        for (size_t s0 = 0; s0 + W < x.size(); s0 += W / 2) {
            std::vector<double> f(W); double e = 0;
            for (int k = 0; k < W; ++k) { f[size_t(k)] = (x[s0 + size_t(k)] - (k ? 0.97 * x[s0 + size_t(k) - 1] : 0.0)) * (0.5 - 0.5 * std::cos(2 * M_PI * k / W)); e += f[size_t(k)] * f[size_t(k)]; }
            if (e < 1e-4) continue;
            std::vector<double> r(order + 1, 0.0), a(order + 1, 0.0), tmp(order + 1);
            for (int l = 0; l <= order; ++l) for (int k = l; k < W; ++k) r[size_t(l)] += f[size_t(k)] * f[size_t(k - l)];
            r[0] *= 1.0001; a[0] = 1; double err = r[0];
            for (int i = 1; i <= order; ++i) {
                double acc2 = r[size_t(i)]; for (int j = 1; j < i; ++j) acc2 += a[size_t(j)] * r[size_t(i - j)];
                const double kk = -acc2 / err; tmp = a;
                for (int j = 1; j < i; ++j) a[size_t(j)] = tmp[size_t(j)] + kk * tmp[size_t(i - j)];
                a[size_t(i)] = kk; err *= (1 - kk * kk);
            }
            for (int g = 0; g < 60; ++g) {
                const double fr = 300.0 * std::pow(4000.0 / 300.0, g / 59.0), w = 2 * M_PI * fr / kFs;
                std::complex<double> A(0, 0); for (int j = 0; j <= order; ++j) A += a[size_t(j)] * std::polar(1.0, -w * j);
                acc[size_t(g)] += 10 * std::log10(err / std::norm(A));
            }
            ++nfr;
        }
        for (auto& v : acc) v /= std::max(1, nfr);
        return acc;
    };
    const auto ref = ltas(s.x);
    for (double st : { 3.0, -3.0 }) {
        const std::vector<float> pc(1300, float(100 * st));
        align::StretchOptions o; o.pitchCents = &pc;
        const auto y = align::renderAligned(mono(s.x), id, s.x.size(), o);
        // naive shift (resampling, formants move) for comparison
        std::vector<float> naive(s.x.size(), 0.0f); const double r = std::pow(2.0, st / 12);
        for (size_t i = 0; i < naive.size(); ++i) { const double xx = double(i) * r; const size_t k = size_t(xx); if (k + 1 < s.x.size()) naive[i] = float(s.x[k] + (xx - double(k)) * (s.x[k + 1] - s.x[k])); }
        const auto a = ltas(y.ch[0]), b = ltas(naive);
        // compare shapes (level-normalised)
        double ma = 0, mb = 0, mr = 0; for (size_t k = 0; k < ref.size(); ++k) { ma += a[k]; mb += b[k]; mr += ref[k]; }
        std::vector<double> da, db;
        for (size_t k = 0; k < ref.size(); ++k) { da.push_back(std::fabs((a[k] - ma / a.size()) - (ref[k] - mr / ref.size()))); db.push_back(std::fabs((b[k] - mb / b.size()) - (ref[k] - mr / ref.size()))); }
        double sa = 0, sb = 0; for (size_t k = 0; k < da.size(); ++k) { sa += da[k]; sb += db[k]; }
        INFO(st << " st: envelope deviation " << sa / da.size() << " dB (naive resampling " << sb / db.size() << " dB)");
        CHECK(sa / da.size() < 2.0);
        CHECK(sb / db.size() > sa / da.size());
        // and the pitch really moved
        const auto e = centsErr(track(y.ch[0]).cents, [&] { auto t = s.truthCents; for (auto& v : t) if (v != align::kUnvoiced) v += float(100 * st); return t; }());
        INFO("pitch error after shift " << median(e));
        CHECK(median(e) < 10.0);
    }
}

TEST_CASE("C5 level match: loudness contour follows the guide", "[levelmatch]") {
    const Pair p = singPair(76, 8.0, 0, 0, 0, 30);
    // dub: -8 dB and a slow +-6 dB tremolo
    align::Audio dub = p.dub;
    for (size_t i = 0; i < dub.frames(); ++i) dub.ch[0][i] *= float(std::pow(10.0, (-8.0 + 6.0 * std::sin(2 * M_PI * 0.4 * double(i) / kFs)) / 20.0));
    align::Aligner al; al.setGuide(mono(p.guide.x));
    align::AlignParams a; a.flexibility = 70;
    auto err = [&](const align::AlignResult& r) {
        const auto gd = align::rmsContourDb(p.guide.x, kFs, al.guideFeatures().n, 0.005);
        const auto ad = align::rmsContourDb(r.aligned.ch[0], kFs, al.guideFeatures().n, 0.005);
        std::vector<double> e;
        for (int i = 0; i < al.guideFeatures().n; ++i) if (al.guideFeatures().vadMask[size_t(i)] && gd[size_t(i)] > -40) e.push_back(std::fabs(gd[size_t(i)] - ad[size_t(i)]));
        return median(e);
    };
    const double e0 = err(al.align(dub, a));
    a.levelMatch = 100;
    const double e1 = err(al.align(dub, a));
    INFO("level error: off " << e0 << " dB, match 100 % " << e1 << " dB");
    CHECK(e0 > 4.0);
    CHECK(e1 < 1.0);
}
