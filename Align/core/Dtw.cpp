// Dynamic time warping between guide and dub features.
// Guide-indexed step pattern: every guide frame i is matched to exactly one dub frame j(i); steps from row i-1:
//   diagonal (j-1)  : no penalty
//   skip     (j-2)  : penalty  (dub runs up to 2x faster)
//   flat     (j)    : penalty, never twice in a row (dub runs at least 0.5x)
// so every path has exactly n cost terms (open begin / open end within the band are comparable).
// Band: |j - i| <= Max shift. Long files: coarse pass on 4x decimated features, then a fine pass in a narrow corridor
// around the projected coarse path (intersected with the band).
#include "AlignCore.h"
#include "AlignTuning.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace align {
using namespace tune;

double frameDistance(const Features& g, int i, const Features& d, int j) noexcept {
    const float* a = &g.mfcc[size_t(i) * kNumMfcc];
    const float* b = &d.mfcc[size_t(j) * kNumMfcc];
    const float* da = &g.delta[size_t(i) * kNumMfcc];
    const float* db = &d.delta[size_t(j) * kNumMfcc];
    double sm = 0, sd = 0;
    for (int c = 0; c < kNumMfcc; ++c) {
        const double x = a[c] - b[c], y = da[c] - db[c];
        sm += x * x; sd += y * y;
    }
    const double feat = kWMfcc * std::sqrt(sm / kNumMfcc) + kWDelta * std::sqrt(sd / kNumMfcc)
                      + kWFlux * std::fabs(g.flux[size_t(i)] - d.flux[size_t(j)])
                      + kWOnset * std::fabs(g.onset[size_t(i)] - d.onset[size_t(j)]);
    const double vg = g.voiced[size_t(i)], vd = d.voiced[size_t(j)];
    return vg * vd * feat + (vg * (1 - vd) + vd * (1 - vg)) * kMismatchCost + (1 - vg) * (1 - vd) * kSilenceCost;
}

namespace {
constexpr double kInf = std::numeric_limits<double>::infinity();

// silent padding frames appended to the dub so the path never runs out of dub (guide longer than dub)
Features padded(const Features& d, int m) {
    Features p = d;
    if (m <= d.n) return p;
    p.mfcc.resize(size_t(m) * kNumMfcc, 0.0f); p.delta.resize(size_t(m) * kNumMfcc, 0.0f);
    p.flux.resize(size_t(m), 0.0f); p.onset.resize(size_t(m), 0.0f); p.voiced.resize(size_t(m), 0.0f);
    p.levelDb.resize(size_t(m), -120.0f); p.vadMask.resize(size_t(m), 0);
    p.n = m;
    return p;
}

Features decimate(const Features& f, int F) {
    Features c;
    c.rate = f.rate; c.hopSamples = f.hopSamples * F;
    c.n = (f.n + F - 1) / F;
    c.mfcc.assign(size_t(c.n) * kNumMfcc, 0.0f); c.delta.assign(size_t(c.n) * kNumMfcc, 0.0f);
    c.flux.assign(size_t(c.n), 0.0f); c.onset.assign(size_t(c.n), 0.0f); c.voiced.assign(size_t(c.n), 0.0f);
    for (int k = 0; k < c.n; ++k) {
        const int a = k * F, b = std::min(f.n, a + F), cnt = b - a;
        for (int i = a; i < b; ++i) {
            for (int q = 0; q < kNumMfcc; ++q) {
                c.mfcc[size_t(k) * kNumMfcc + size_t(q)] += f.mfcc[size_t(i) * kNumMfcc + size_t(q)] / float(cnt);
                c.delta[size_t(k) * kNumMfcc + size_t(q)] += f.delta[size_t(i) * kNumMfcc + size_t(q)] / float(cnt);
            }
            c.flux[size_t(k)] = std::max(c.flux[size_t(k)], f.flux[size_t(i)]);
            c.onset[size_t(k)] = std::max(c.onset[size_t(k)], f.onset[size_t(i)]);
            c.voiced[size_t(k)] += f.voiced[size_t(i)] / float(cnt);
        }
    }
    return c;
}

// core DTW over per-row column windows [lo[i], hi[i]]
std::vector<int> runDtw(const Features& g, const Features& d, const std::vector<int>& lo, const std::vector<int>& hi,
                        double pen, double offCost, double& totalCost, const Progress& progress) {
    const int n = g.n;
    std::vector<size_t> off(size_t(n) + 1, 0);
    for (int i = 0; i < n; ++i) off[size_t(i) + 1] = off[size_t(i)] + size_t(std::max(0, hi[size_t(i)] - lo[size_t(i)] + 1));
    // back pointer of the "moved" state: bit0 = previous state (0 flat, 1 moved), bit1 = skip step
    std::vector<uint8_t> backMove(off.back(), 0);
    std::vector<double> pf, pm, cf, cm;   // previous / current row: flat, moved
    auto prevAt = [&](const std::vector<double>& v, int i, int j) {
        if (i < 0 || j < lo[size_t(i)] || j > hi[size_t(i)]) return kInf;
        return v[size_t(j - lo[size_t(i)])];
    };
    for (int i = 0; i < n; ++i) {
        if (progress && (i & 255) == 0 && !progress(double(i) / n)) throw Cancelled();
        const int a = lo[size_t(i)], b = hi[size_t(i)], w = std::max(0, b - a + 1);
        cf.assign(size_t(w), kInf); cm.assign(size_t(w), kInf);
        for (int j = a; j <= b; ++j) {
            const double dist = frameDistance(g, i, d, j) + offCost * std::abs(j - i);
            const size_t c = size_t(j - a);
            if (i == 0) { cm[c] = dist; continue; }   // open begin
            // moved: diagonal or skip, from either state
            const double df = prevAt(pf, i - 1, j - 1), dm = prevAt(pm, i - 1, j - 1);
            const double sf = prevAt(pf, i - 1, j - 2) + pen, sm = prevAt(pm, i - 1, j - 2) + pen;
            double best = df; uint8_t bp = 0;
            if (dm < best) { best = dm; bp = 1; }
            if (sf < best) { best = sf; bp = 2; }
            if (sm < best) { best = sm; bp = 3; }
            cm[c] = best + dist;
            backMove[off[size_t(i)] + c] = bp;
            // flat: only from the moved state
            cf[c] = prevAt(pm, i - 1, j) + pen + dist;
        }
        std::swap(pf, cf); std::swap(pm, cm);
    }
    // open end
    int j = lo[size_t(n - 1)]; bool flat = false; double best = kInf;
    for (int q = lo[size_t(n - 1)]; q <= hi[size_t(n - 1)]; ++q) {
        const size_t c = size_t(q - lo[size_t(n - 1)]);
        if (pf[c] < best) { best = pf[c]; j = q; flat = true; }
        if (pm[c] < best) { best = pm[c]; j = q; flat = false; }
    }
    totalCost = best;
    std::vector<int> path(static_cast<size_t>(n));
    for (int i = n - 1; i >= 0; --i) {
        path[size_t(i)] = j;
        if (i == 0) break;
        if (flat) { flat = false; continue; }                 // flat came from moved at the same j
        const uint8_t bp = backMove[off[size_t(i)] + size_t(j - lo[size_t(i)])];
        j -= (bp & 2) ? 2 : 1;
        flat = (bp & 1) == 0;
    }
    return path;
}
} // namespace

DtwResult dtwAlign(const Features& guide, const Features& dubIn, int band, double pen, bool multiscale, const Progress& progress) {
    const int n = guide.n;
    const Features d = padded(dubIn, std::max(dubIn.n, n + band + 4));
    const int m = d.n;
    band = std::max(band, 2);
    // offset prior per frame of offset, weaker for a large band (Max shift)
    const double offCost = kOffsetCostPer100Ms * (kHopMs / 100.0) * (250.0 / kHopMs) / double(band);
    DtwResult r; r.multiscale = multiscale;
    std::vector<int> lo(static_cast<size_t>(n)), hi(static_cast<size_t>(n));
    if (!multiscale) {
        for (int i = 0; i < n; ++i) { lo[size_t(i)] = std::max(0, i - band); hi[size_t(i)] = std::min(m - 1, i + band); }
        r.path = runDtw(guide, d, lo, hi, pen, offCost, r.cost, progress);
        return r;
    }
    const int F = kCoarseFactor;
    const Features gc = decimate(guide, F), dc = decimate(d, F);
    const int cb = band / F + 2;
    std::vector<int> clo(static_cast<size_t>(gc.n)), chi(static_cast<size_t>(gc.n));
    for (int i = 0; i < gc.n; ++i) { clo[size_t(i)] = std::max(0, i - cb); chi[size_t(i)] = std::min(dc.n - 1, i + cb); }
    double cc = 0;
    // coarse steps cover F frames: the step penalty is scaled so the coarse path is not more rigid than the fine one
    const std::vector<int> cp = runDtw(gc, dc, clo, chi, pen * F, offCost * F, cc, subProgress(progress, 0.0, 0.3));
    const double half = 0.5 * (F - 1);
    for (int i = 0; i < n; ++i) {
        const double ci = (i - half) / F;
        const int k0 = std::clamp(int(std::floor(ci)), 0, gc.n - 1), k1 = std::min(gc.n - 1, k0 + 1);
        const double t = std::clamp(ci - k0, 0.0, 1.0);
        const double c = F * ((1 - t) * cp[size_t(k0)] + t * cp[size_t(k1)]) + half;
        int a = std::max({ 0, int(std::floor(c)) - kFineRadius, i - band });
        int b = std::min({ m - 1, int(std::ceil(c)) + kFineRadius, i + band });
        if (i > 0) { a = std::min(a, hi[size_t(i - 1)]); b = std::max(b, lo[size_t(i - 1)] + 1); }
        a = std::clamp(a, 0, m - 1); b = std::clamp(b, a, m - 1);
        lo[size_t(i)] = a; hi[size_t(i)] = b;
    }
    r.path = runDtw(guide, d, lo, hi, pen, offCost, r.cost, subProgress(progress, 0.3, 1.0));
    return r;
}
} // namespace align
