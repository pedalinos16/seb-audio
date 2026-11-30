#include "EqBand.h"
#include <algorithm>
#include <cmath>

namespace peq {

void BandChain::configure(const BandParams& structure, double internalFs) {
    st = structure;
    if (fs != internalFs || grid.fs != internalFs) { fs = internalFs; grid.compute(fs); }
    AnalogSection s[kMaxSections];
    numSections = st.enabled ? designAnalog(st, s) : 0;
    dirty = true; cacheF = cacheQ = -1; stableUpdates = 0;
    reset();
}

void BandChain::reset() {
    for (auto& c : ic1) std::fill(std::begin(c), std::end(c), 0.0);
    for (auto& c : ic2) std::fill(std::begin(c), std::end(c), 0.0);
}

void BandChain::enableGainCache(double stepDb) {
    cacheStep = stepDb; cacheN = int(std::lround(60.0 / stepDb)) + 1;
    cache.assign(size_t(cacheN), {}); cacheOk.assign(size_t(cacheN), 0); cacheF = cacheQ = -1;
}

void BandChain::designInto(std::array<SvfCoeffs, kMaxSections>& dst, double freq, double gainDb, double q) const {
    BandParams p = st; p.freq = freq; p.gainDb = gainDb; p.q = q;
    AnalogSection s[kMaxSections];
    const int n = designAnalog(p, s);
    for (int i = 0; i < n && i < numSections; ++i) dst[size_t(i)] = designSection(s[i], grid);
}

void BandChain::updateCoeffs(double freq, double gainDb, double q, bool snap) {
    if (numSections == 0) return;
    if (!dirty && freq == lastF && gainDb == lastG && q == lastQ) { from = to; return; }
    const bool fqSame = !dirty && freq == lastF && q == lastQ;
    dirty = false; lastF = freq; lastG = gainDb; lastQ = q;
    from = to;
    if (cacheStep > 0) {
        // only cache once frequency/Q have settled (while they move, design directly: one design instead of two)
        stableUpdates = fqSame ? stableUpdates + 1 : 0;
        if (stableUpdates >= 2) {
            if (freq != cacheF || q != cacheQ) { std::fill(cacheOk.begin(), cacheOk.end(), 0); cacheF = freq; cacheQ = q; }
            const double x = (std::clamp(gainDb, -30.0, 30.0) + 30.0) / cacheStep;
            const int i0 = std::clamp(int(std::floor(x)), 0, cacheN - 1), i1 = std::min(i0 + 1, cacheN - 1);
            const double t = x - i0;
            for (int i : { i0, i1 }) if (!cacheOk[size_t(i)]) { designInto(cache[size_t(i)], freq, -30.0 + i * cacheStep, q); cacheOk[size_t(i)] = 1; }
            const auto& a = cache[size_t(i0)]; const auto& b = cache[size_t(i1)];
            for (int s = 0; s < numSections; ++s) {
                auto& o = to[size_t(s)]; const auto& u = a[size_t(s)]; const auto& v = b[size_t(s)];
                o = u;
                if (t > 0) { o.g += t * (v.g - u.g); o.k += t * (v.k - u.k); o.m0 += t * (v.m0 - u.m0); o.m1 += t * (v.m1 - u.m1); o.m2 += t * (v.m2 - u.m2); }
            }
            if (snap) from = to;
            return;
        }
    }
    designInto(to, freq, gainDb, q);
    if (snap) from = to;
}

void BandChain::runSections(double* x, int n, int ch) noexcept {
    const double inv = 1.0 / n;
    for (int s = 0; s < numSections; ++s) {
        const SvfCoeffs& a = from[s]; const SvfCoeffs& b = to[s];
        double g = a.g, k = a.k, m0 = a.m0, m1 = a.m1, m2 = a.m2;
        const double dg = (b.g - a.g) * inv, dk = (b.k - a.k) * inv, d0 = (b.m0 - a.m0) * inv,
                     d1 = (b.m1 - a.m1) * inv, d2 = (b.m2 - a.m2) * inv;
        double i1 = ic1[ch][s], i2 = ic2[ch][s];
        if (b.order == 2) {
            for (int j = 0; j < n; ++j) {
                g += dg; k += dk; m0 += d0; m1 += d1; m2 += d2;
                const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
                const double v0 = x[j], v3 = v0 - i2;
                const double v1 = a1 * i1 + a2 * v3, v2 = i2 + a2 * i1 + a3 * v3;
                i1 = 2.0 * v1 - i1; i2 = 2.0 * v2 - i2;
                x[j] = m0 * v0 + m1 * v1 + m2 * v2;
            }
        } else {
            for (int j = 0; j < n; ++j) {
                g += dg; m0 += d0; m1 += d1;
                const double G = g / (1.0 + g), v0 = x[j];
                const double v = (v0 - i1) * G, lp = v + i1;
                i1 = lp + v;
                x[j] = m0 * v0 + m1 * lp;
            }
        }
        ic1[ch][s] = i1; ic2[ch][s] = i2;
    }
}

void BandChain::process(double* L, double* R, int n, bool stereo) noexcept {
    if (numSections == 0) return;
    if (!stereo) { runSections(L, n, 0); return; }
    switch (st.placement) {
    case StereoPlacement::Stereo: runSections(L, n, 0); runSections(R, n, 1); break;
    case StereoPlacement::Left: runSections(L, n, 0); break;
    case StereoPlacement::Right: runSections(R, n, 0); break;
    case StereoPlacement::Mid:
    case StereoPlacement::Side: {
        for (int j = 0; j < n; ++j) { tmpM[j] = 0.5 * (L[j] + R[j]); tmpS[j] = 0.5 * (L[j] - R[j]); }
        runSections(st.placement == StereoPlacement::Mid ? tmpM.data() : tmpS.data(), n, 0);
        for (int j = 0; j < n; ++j) { L[j] = tmpM[j] + tmpS[j]; R[j] = tmpM[j] - tmpS[j]; }
        break;
    }
    }
}

void EqBand::prepare(double internalFs, double baseFs) {
    fsInt = internalFs;
    rampSteps = std::max(1, int(std::ceil(0.02 * baseFs / kSubBlock)));
    fadeLen = rampSteps;
    first = true; fading = false; active = 0;
    chains[0].configure(BandParams::off(), fsInt);
    chains[1].configure(BandParams::off(), fsInt);
}

void EqBand::reset() { chains[0].reset(); chains[1].reset(); first = true; fading = false; }

void EqBand::process(double* L, double* R, int n, bool stereo) noexcept {
    const BandParams p = pending;
    const double lf = std::log(std::clamp(p.freq, 10.0, 30000.0)), lq = std::log(std::clamp(p.q, 0.025, 40.0));
    const double gd = std::clamp(p.gainDb, -30.0, 30.0);
    if (first) {
        logF.reset(lf); gain.reset(gd); logQ.reset(lq);
        chains[active].configure(p, fsInt);
        chains[active].updateCoeffs(p.freq, gd, p.q, true);
        first = false;
    } else {
        logF.setTarget(lf, rampSteps); gain.setTarget(gd, rampSteps); logQ.setTarget(lq, rampSteps);
    }
    // structural change -> crossfade to a freshly configured chain (only when not already fading)
    if (!fading && !sameStructure(p, chains[active].structure())) {
        const int nxt = 1 - active;
        chains[nxt].configure(p, fsInt);
        chains[nxt].updateCoeffs(std::exp(logF.cur), gain.cur, std::exp(logQ.cur), true);
        fading = true; fadePos = 0;
    }
    const bool dynMoving = std::abs(dynOffset - lastDynOffset) > 0.0;
    lastDynOffset = dynOffset;
    const bool moving = (logF.advance() | gain.advance() | logQ.advance()) || dynMoving;
    const double f = std::exp(logF.cur), q = std::exp(logQ.cur);
    const double gEff = hasGain(p.type) ? std::clamp(gain.cur + dynOffset, -30.0, 30.0) : gain.cur;
    chains[active].updateCoeffs(f, gEff, q, !moving);
    if (!fading) { chains[active].process(L, R, n, stereo); return; }

    const int nxt = 1 - active;
    chains[nxt].updateCoeffs(f, gEff, q, !moving);
    std::copy(L, L + n, aL.begin()); std::copy(R, R + n, aR.begin());
    chains[active].process(aL.data(), aR.data(), n, stereo);
    chains[nxt].process(L, R, n, stereo);
    const double t0 = double(fadePos) / fadeLen, t1 = double(fadePos + 1) / fadeLen;
    for (int j = 0; j < n; ++j) {
        // equal-gain linear crossfade (both chains are coherent copies of the same signal)
        const double t = t0 + (t1 - t0) * (j + 1) / n;
        L[j] = aL[j] + t * (L[j] - aL[j]);
        R[j] = aR[j] + t * (R[j] - aR[j]);
    }
    if (++fadePos >= fadeLen) { fading = false; active = nxt; }
}

} // namespace peq
