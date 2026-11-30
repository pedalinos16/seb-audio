#include "NaturalPhase.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace peq {
namespace {
double besselI0(double x) {
    double s = 1, t = 1; for (int k = 1; k < 60; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; if (t < 1e-17 * s) break; }
    return s;
}
}

Mat2 NaturalPhaseCorrector::analogMatrix(const EqSnapshot& s, double f) {
    Mat2 m;
    for (int i = 0; i < kNumBandsMax; ++i) {
        const auto& b = s.bands[size_t(i)];
        if (!b.enabled) continue;
        const auto p = effectiveBand(b, s.dynDb[size_t(i)]);
        m = placementMatrix(evalBandAnalog(p, f), p.placement, s.stereo) * m;
    }
    return m;
}

Mat2 NaturalPhaseCorrector::digitalMatrix(const EqSnapshot& s, double f, const DesignGrid& g) {
    Mat2 m;
    for (int i = 0; i < kNumBandsMax; ++i) {
        const auto& b = s.bands[size_t(i)];
        if (!b.enabled) continue;
        const auto p = effectiveBand(b, s.dynDb[size_t(i)]);
        AnalogSection sec[kMaxSections];
        const int n = designAnalog(p, sec);
        cplx h = 1.0;
        for (int k = 0; k < n; ++k) h *= evalSvf(designSection(sec[k], g), f, g.fs);
        m = placementMatrix(h, p.placement, s.stereo) * m;
    }
    return m;
}

void NaturalPhaseCorrector::prepare(double baseRate, double internalRate, double resamplerLatency) {
    fs = baseRate; fsInt = internalRate;
    ntaps = fs <= 50000 ? 128 : (fs <= 100000 ? 256 : 512);
    lat = int(std::ceil(resamplerLatency + ntaps / 2.0));
    delayC = lat - resamplerLatency;
    nfft = 4 * ntaps;
    int order = 0; while ((1 << order) < nfft) ++order;
    fft = std::make_unique<FFT>(order);
    for (auto& sp : spec) sp.assign(size_t(nfft), cplx{});
    for (auto& sl : slots) for (auto& k : sl.k) k.assign(size_t(ntaps), 0.0);
    window.resize(size_t(ntaps));
    const double beta = 4.0;
    for (int n = 0; n < ntaps; ++n) {
        const double r = (n - delayC) / (ntaps / 2.0);
        window[size_t(n)] = besselI0(beta * std::sqrt(std::max(0.0, 1 - r * r))) / besselI0(beta);
    }
    grid.compute(fsInt);
    hist[0].assign(size_t(2 * ntaps), 0.0); hist[1].assign(size_t(2 * ntaps), 0.0);
    fadeLen = int(0.02 * fs);
    ex.reset(); cur = from = -1;
    EqSnapshot empty; for (auto& b : empty.bands) b.enabled = false;
    design(empty); // identity (pure delay) so the path has the right latency from the start
    adopt();
    if (from >= 0) { from = -1; ex.setInUse(cur, -1); }
    reset();
}

void NaturalPhaseCorrector::reset() noexcept {
    std::fill(hist[0].begin(), hist[0].end(), 0.0); std::fill(hist[1].begin(), hist[1].end(), 0.0); pos = 0;
}

bool NaturalPhaseCorrector::design(const EqSnapshot& s) {
    const int slot = ex.acquireFreeSlot();
    if (slot < 0) return false;
    const double fA = std::min(20000.0, 0.45 * fs), fB = 0.5 * fs;
    // per-band caches: analog prototype params + digital sections
    struct BandCache { BandParams p; int n = 0; SvfCoeffs c[kMaxSections]; };
    BandCache cache[kNumBandsMax]; int nb = 0;
    for (int i = 0; i < kNumBandsMax; ++i) {
        const auto& b = s.bands[size_t(i)];
        if (!b.enabled) continue;
        auto& bc = cache[nb++];
        bc.p = effectiveBand(b, s.dynDb[size_t(i)]);
        AnalogSection sec[kMaxSections];
        bc.n = designAnalog(bc.p, sec);
        for (int k = 0; k < bc.n; ++k) bc.c[k] = designSection(sec[k], grid);
    }
    bool diagonal = true;
    for (int k = 0; k <= nfft / 2; ++k) {
        const double f = std::max(1.0, k * fs / nfft);
        Mat2 c;
        if (f < fB) {
            Mat2 A, D;
            for (int i = 0; i < nb; ++i) {
                cplx hd = 1.0;
                for (int q = 0; q < cache[i].n; ++q) hd *= evalSvf(cache[i].c[q], f, fsInt);
                A = placementMatrix(evalBandAnalog(cache[i].p, f), cache[i].p.placement, s.stereo) * A;
                D = placementMatrix(hd, cache[i].p.placement, s.stereo) * D;
            }
            Mat2 r = A * D.inverse();
            // weight: full correction in the band of interest, fade to identity towards Nyquist and in deep stopbands
            double w = f <= fA ? 1.0 : 0.5 + 0.5 * std::cos(std::numbers::pi * (f - fA) / (fB - fA));
            const double adb = 20 * std::log10(std::max(A.norm() / std::sqrt(2.0), 1e-12));
            w *= std::clamp((adb + 90.0) / 30.0, 0.0, 1.0);
            if (!std::isfinite(std::abs(r.a)) || !std::isfinite(std::abs(r.d))) { r = Mat2{}; w = 0; }
            c = Mat2{ 1.0 + w * (r.a - 1.0), w * r.b, w * r.c, 1.0 + w * (r.d - 1.0) };
        }
        if (std::abs(c.b) > 1e-12 || std::abs(c.c) > 1e-12 || std::abs(c.a - c.d) > 1e-12) diagonal = false;
        const cplx delay = std::polar(1.0, -2 * std::numbers::pi * k * delayC / nfft);
        const cplx v[4] = { c.a * delay, c.b * delay, c.c * delay, c.d * delay };
        for (int e = 0; e < 4; ++e) {
            spec[e][size_t(k)] = v[e];
            if (k > 0 && k < nfft / 2) spec[e][size_t(nfft - k)] = std::conj(v[e]);
        }
    }
    for (int e = 0; e < (diagonal ? 1 : 4); ++e) {
        auto& sp = spec[e];
        sp[size_t(nfft / 2)] = cplx(sp[size_t(nfft / 2)].real(), 0.0);
        fft->inverse(sp.data());
        for (int n = 0; n < ntaps; ++n) slots[slot].k[e][size_t(n)] = sp[size_t(n)].real() * window[size_t(n)];
    }
    slots[slot].diagonal = diagonal;
    ex.publish(slot);
    return true;
}

void NaturalPhaseCorrector::adopt() noexcept {
    const int l = ex.getLatest();
    if (l < 0 || l == cur || from >= 0) return;
    from = cur; cur = l; fadePos = 0;
    ex.setInUse(cur, from);
}

void NaturalPhaseCorrector::process(double* L, double* R, int n, bool stereo) noexcept {
    adopt();
    if (cur < 0) return;
    const int N = ntaps;
    auto conv = [&](const Slot& s, const double* xl, const double* xr, double& yl, double& yr) {
        double a = 0, b = 0, c = 0, d = 0;
        const double* k0 = s.k[0].data();
        if (s.diagonal || !stereo) {
            for (int i = 0; i < N; ++i) { a += k0[i] * xl[i]; }
            if (stereo) for (int i = 0; i < N; ++i) d += k0[i] * xr[i];
            yl = a; yr = d; return;
        }
        const double *k1 = s.k[1].data(), *k2 = s.k[2].data(), *k3 = s.k[3].data();
        for (int i = 0; i < N; ++i) { a += k0[i] * xl[i]; b += k1[i] * xr[i]; c += k2[i] * xl[i]; d += k3[i] * xr[i]; }
        yl = a + b; yr = c + d;
    };
    for (int j = 0; j < n; ++j) {
        pos = (pos == 0 ? N : pos) - 1;
        hist[0][size_t(pos)] = hist[0][size_t(pos + N)] = L[j];
        hist[1][size_t(pos)] = hist[1][size_t(pos + N)] = stereo ? R[j] : 0.0;
        const double* xl = hist[0].data() + pos; const double* xr = hist[1].data() + pos;
        double yl, yr;
        conv(slots[cur], xl, xr, yl, yr);
        if (from >= 0) {
            double ol, orr; conv(slots[from], xl, xr, ol, orr);
            const double t = double(++fadePos) / fadeLen;
            yl = ol + t * (yl - ol); yr = orr + t * (yr - orr);
            if (fadePos >= fadeLen) { from = -1; ex.setInUse(cur, -1); }
        }
        L[j] = yl; if (stereo) R[j] = yr;
    }
}
} // namespace peq
