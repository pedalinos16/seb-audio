#include "ClickEngine.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace fixclick {
namespace {
constexpr double kSustainRatio = 0.25;
constexpr double kSilentCtx = 1e-3;        // -60 dBFS: surroundings this quiet count as silence (straight-line repair allowed)
constexpr double kPeriodicRatio = 0.5;    // periodic protection: peaks one period away on both sides at least this large
constexpr double kInterpReg = 1e-3;      // white-noise floor of the interpolation models (relative)
constexpr double kMouthFullDb = 16.0;    // mouth mode: above this power ratio to the surrounding high band the residual limit tightens ...
constexpr double kMouthMinLim = 0.25;    // ... down to this share of the detection threshold   // after the gap the high band must have fallen below this share of the gap's (else: a hit, not a click)
constexpr double kMouthOnsetRatio = 16.0, kMouthSustainRatio = 0.6;   // mouth mode: the voice goes on in the high band
constexpr double kMouthLsarRatio = 30.0; // fallback interpolation of the high band only for a click >= 20 dB above its surroundings (a pause)
// Levinson-Durbin on autocorrelation r[0..p] -> a[0..p] (a[0] = 1, prediction error e[n] = sum a_k x[n-k])
bool levinson(const double* r, int p, double* a, double* tmp) {
    if (!(r[0] > 1e-20)) return false;
    double err = r[0] * (1.0 + 1e-9);   // white-noise correction keeps the model stable
    for (int i = 0; i <= p; ++i) a[i] = 0;
    a[0] = 1;
    for (int i = 1; i <= p; ++i) {
        double acc = r[i]; for (int j = 1; j < i; ++j) acc += a[j] * r[i - j];
        const double k = -acc / err;
        for (int j = 0; j <= i; ++j) tmp[j] = a[j];
        for (int j = 1; j < i; ++j) a[j] = tmp[j] + k * tmp[i - j];
        a[i] = k;
        err *= (1 - k * k);
        if (!(err > 0)) return false;
    }
    return true;
}
}

double ClickEngine::thresholdFor(double s) const noexcept { return 20.0 * std::pow(3.5 / 20.0, std::clamp(s, 0.0, 10.0) / 10.0); }

void ClickEngine::prepare(double sampleRate, int, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, kMaxCh);
    const int mul = fs <= 50000 ? 1 : (fs <= 100000 ? 2 : 4);
    p = mul == 1 ? 32 : (mul == 2 ? 42 : 53);
    hop = 256 * mul; frameExt = 512 * mul; dil = int(std::ceil(0.002 * fs)) + 2;   // dil: largest widening (2 ms), sizes buffers
    maxLenMax = int(std::ceil(0.008 * fs));
    look = hop + maxLenMax + std::max(300 * mul, int(0.010 * fs)) + p + 2 * dil + 16;   // right context incl. the onset check window
    delay = look + hop;
    int64_t size = 1; while (size < int64_t(delay + 2 * frameExt + 4096 * mul + maxLenMax)) size <<= 1;
    mask = size - 1;
    for (int c = 0; c < kMaxCh; ++c) {
        ring[c].assign(size_t(size), 0.0); hp[c].assign(size_t(size), 0.0); orig[c].assign(size_t(size), 0.0); det[c].assign(size_t(size), 0.0);
        score[c].assign(size_t(hop + maxLenMax + 64), 0.0f);
    }
    const size_t fr = size_t(hop + 2 * frameExt + maxLenMax + 64);
    win.resize(fr); frame.resize(fr); ef.resize(fr); eb.resize(fr); mag.resize(fr);
    a.resize(size_t(p + 1)); a2.resize(size_t(p + 1));
    const size_t gmax = size_t(maxLenMax + 2 * dil + 64);
    band.resize(gmax * size_t(p + 1)); rhs.resize(gmax); cvec.resize(gmax + size_t(p)); saved.resize(gmax);
    // 2nd-order Butterworth high-pass at 1.5 kHz (mouth-click detection)
    const double w = std::tan(std::numbers::pi * 1500.0 / fs), q = std::numbers::sqrt2 / 2, n0 = 1 / (1 + w / q + w * w);
    hb0 = n0; hb1 = -2 * n0; hb2 = n0; ha1 = 2 * (w * w - 1) * n0; ha2 = (1 - w / q + w * w) * n0;
    { const double wl = std::tan(std::numbers::pi * 2000.0 / fs), m0 = 1 / (1 + wl / q + wl * wl);
      lb0 = wl * wl * m0; lb1 = 2 * lb0; lb2 = lb0; la1 = 2 * (wl * wl - 1) * m0; la2 = (1 - wl / q + wl * wl) * m0; }
    reset();
}

void ClickEngine::reset() noexcept {
    for (int c = 0; c < kMaxCh; ++c) {
        std::fill(ring[c].begin(), ring[c].end(), 0.0); std::fill(hp[c].begin(), hp[c].end(), 0.0); std::fill(orig[c].begin(), orig[c].end(), 0.0); std::fill(det[c].begin(), det[c].end(), 0.0);
        hz1[c] = hz2[c] = 0; lz1[c] = lz2[c] = 0;
    }
    written = 0; nextHop = 0; repairsWindow = 0; windowStart = 0; cur = pending; gain = std::pow(10.0, cur.outGainDb / 20);
}

bool ClickEngine::arModel(const double* x0, int len0, const double* x1, int len1, double* out, double reg) noexcept {
    double r[64] {}; double tmp[64];
    auto acc = [&](const double* x, int len) {
        if (len <= p) return;
        for (int i = 0; i < len; ++i) win[size_t(i)] = x[i] * (0.5 - 0.5 * std::cos(2 * std::numbers::pi * (i + 0.5) / len));
        for (int k = 0; k <= p; ++k) { double s = 0; for (int i = k; i < len; ++i) s += win[size_t(i)] * win[size_t(i - k)]; r[k] += s; }
    };
    acc(x0, len0); if (x1) acc(x1, len1); r[0] *= 1 + reg;   // interpolation: -30 dB floor (band-limited material leaves the model ill-conditioned); detection: none
    return levinson(r, p, out, tmp);
}

bool ClickEngine::lsar(int c, int64_t g0, int64_t g1, bool onHp) noexcept {
    const int m = int(g1 - g0); if (m <= 0) return false;
    auto X = [&](int64_t i) -> double& { return onHp ? atHp(c, i) : at(c, i); };
    const int mul = fs <= 50000 ? 1 : (fs <= 100000 ? 2 : 4);
    // AR model from clean context on both sides of the gap
    const int L0 = 1024 * mul, L1 = 256 * mul;
    for (int i = 0; i < L0; ++i) frame[size_t(i)] = X(g0 - L0 + i);
    for (int i = 0; i < L1; ++i) mag[size_t(i)] = X(g1 + i);
    if (!arModel(frame.data(), L0, mag.data(), L1, a2.data(), kInterpReg)) return false;
    const double* ar = a2.data();
    double Ra[64]; for (int d = 0; d <= p; ++d) { double s = 0; for (int k = 0; k + d <= p; ++k) s += ar[k] * ar[k + d]; Ra[d] = s; }
    for (int j = 0; j < m + p; ++j) {   // known part of the prediction errors that involve the gap
        const int64_t n = g0 + j; double s = 0;
        for (int k = 0; k <= p; ++k) { const int64_t idx = n - k; if (idx < g0 || idx >= g1) s += ar[k] * X(idx); }
        cvec[size_t(j)] = s;
    }
    for (int i = 0; i < m; ++i) { double s = 0; for (int k = 0; k <= p; ++k) s += ar[k] * cvec[size_t(i + k)]; rhs[size_t(i)] = -s; }
    // banded Cholesky of the Toeplitz band matrix M_ij = Ra(|i-j|), half bandwidth p
    const int W = p + 1;
    auto L = [&](int i, int j) -> double& { return band[size_t(i) * size_t(W) + size_t(j - i + p)]; };
    const double reg = 1e-9 * Ra[0];
    for (int i = 0; i < m; ++i)
        for (int j = std::max(0, i - p); j <= i; ++j) {
            double s = (i - j <= p ? Ra[i - j] : 0.0) + (i == j ? reg : 0.0);
            for (int k = std::max({ 0, i - p, j - p }); k < j; ++k) s -= L(i, k) * L(j, k);
            if (i == j) { if (!(s > 0)) return false; L(i, i) = std::sqrt(s); }
            else L(i, j) = s / L(j, j);
        }
    for (int i = 0; i < m; ++i) { double s = rhs[size_t(i)]; for (int k = std::max(0, i - p); k < i; ++k) s -= L(i, k) * rhs[size_t(k)]; rhs[size_t(i)] = s / L(i, i); }
    for (int i = m - 1; i >= 0; --i) { double s = rhs[size_t(i)]; for (int k = i + 1; k <= std::min(m - 1, i + p); ++k) s -= L(k, i) * rhs[size_t(k)]; rhs[size_t(i)] = s / L(i, i); }
    return true;   // result in rhs[0..m)
}

bool ClickEngine::residualClip(int c, int64_t g0, int64_t g1, double lim) noexcept {
    // AR model of the high band around the gap; inside the gap the prediction error is limited to the level it has
    // in the surroundings, then the signal is re-synthesised: predictable voice structure stays, the click goes.
    const int m = int(g1 - g0);
    const int mul = fs <= 50000 ? 1 : (fs <= 100000 ? 2 : 4);
    const int L0 = 1024 * mul, L1 = 256 * mul;
    for (int i = 0; i < L0; ++i) frame[size_t(i)] = atHp(c, g0 - L0 + i);
    for (int i = 0; i < L1; ++i) mag[size_t(i)] = atHp(c, g1 + i);
    if (!arModel(frame.data(), L0, mag.data(), L1, a2.data(), 0.0 /* residual clipping keeps the voice: unregularised model */)) return false;
    const double* ar = a2.data();
    for (int i = 0; i < m; ++i) {
        const int64_t n = g0 + i;
        double pred = 0;
        for (int k = 1; k <= p; ++k) { const int64_t q = n - k; pred -= ar[k] * (q >= g0 ? rhs[size_t(q - g0)] : atHp(c, q)); }
        // a sample that is predictable from the future (backward error small) is voice structure (e.g. a glottal pulse): keep it
        double eBack = 0; for (int k = 0; k <= p; ++k) eBack += ar[k] * atHp(c, n + k);
        const double e = atHp(c, n) - pred;
        rhs[size_t(i)] = std::abs(eBack) < lim ? pred + e : pred + std::clamp(e, -lim, lim);
    }
    // safety: a repair must remove energy, never add it (guards against an unstable re-synthesis)
    double eNew = 0, eOld = 0;
    for (int i = 0; i < m; ++i) { eNew += rhs[size_t(i)] * rhs[size_t(i)]; eOld += atHp(c, g0 + i) * atHp(c, g0 + i); }
    return eNew < eOld;
}

bool ClickEngine::repair(int c, int64_t g0, int64_t g1, bool hfOnly) noexcept {
    const int m = int(g1 - g0); if (m <= 0) return false;
    if (hfOnly) {   // mouth clicks: replace only the high band (the voice's fundamental and low harmonics stay untouched)
        // only where the click clearly stands out of the surrounding high band (otherwise it is masked by the voice)
        const int E = std::max(8, int(0.001 * fs)), guard = E / 2;
        double ePre = 0, ePost = 0, eObs = 0;
        for (int i = 1; i <= E; ++i) { const double u = atHp(c, g0 - guard - i), v = atHp(c, g1 + guard + i - 1); ePre += u * u; ePost += v * v; }
        for (int i = 0; i < m; ++i) eObs += atHp(c, g0 + i) * atHp(c, g0 + i);
        const double around = 0.5 * (ePre + ePost) / E;
        if (eObs / m < 4.0 * around + 1e-14) return false;
        // limit the unpredictable part (keeps the voice's own structure); the further the click stands out of the
        // surrounding high band, the tighter the limit (down to the surrounding residual level)
        const double out = eObs / m / (around + 1e-20);
        const double lim = thrC[c] * std::clamp(std::sqrt(kMouthFullDb / out), kMouthMinLim, 1.0);
        if (!residualClip(c, g0, g1, lim)) {
            // fallback for a click far above its surroundings (typically in a pause): interpolate the high band across it
            if (out < kMouthLsarRatio || !lsar(c, g0, g1, true)) return false;
            double eNew = 0; for (int i = 0; i < m; ++i) eNew += rhs[size_t(i)] * rhs[size_t(i)];
            if (!std::isfinite(eNew) || eNew >= 0.5 * eObs) return false;
        }
        for (int i = 0; i < m; ++i) { const double d = rhs[size_t(i)] - atHp(c, g0 + i); at(c, g0 + i) += d; atHp(c, g0 + i) = rhs[size_t(i)]; }
        return true;
    }
    if (lsar(c, g0, g1, false)) {
        // plausibility: the interpolation must stay within the level of its surroundings and of the damaged gap itself
        // (an ill-conditioned model can blow up); otherwise fall back to the straight line below
        const int E = std::max(32, 4 * m); double lim = 0;
        for (int i = 1; i <= E; ++i) lim = std::max({ lim, std::abs(at(c, g0 - i)), std::abs(at(c, g1 + i - 1)) });
        bool sane = true; for (int i = 0; i < m && sane; ++i) sane = std::isfinite(rhs[size_t(i)]) && std::abs(rhs[size_t(i)]) <= 1.5 * lim + 1e-9;
        // worth it? the change must clearly exceed what an interpolation of this length gets wrong anyway (about the
        // prediction error per sample); otherwise it would mostly replace music by a guess (crackle on loud, bright music)
        if (sane && cur.minGapGain > 0) { double rem = 0; for (int i = 0; i < m; ++i) rem += std::pow(at(c, g0 + i) - rhs[size_t(i)], 2); if (rem < cur.minGapGain * m * sigC[c] * sigC[c]) return false; }
        if (sane) { for (int i = 0; i < m; ++i) at(c, g0 + i) = rhs[size_t(i)]; return true; }
    }
    // no usable model: a straight line only where the surroundings are (near) silent (a click in digital silence);
    // in music a straight line would do more harm than the click
    { double ctx = 0; for (int i = 1; i <= 64; ++i) ctx = std::max({ ctx, std::abs(at(c, g0 - i)), std::abs(at(c, g1 + i - 1)) }); if (ctx > kSilentCtx) return false; }
    const double v0 = at(c, g0 - 1), v1 = at(c, g1);
    for (int i = 0; i < m; ++i) at(c, g0 + i) = v0 + (v1 - v0) * (i + 1) / (m + 1);
    return true;
}

// The prediction error of a bright periodic sound (brass, a buzzy voice) peaks once per period: a click candidate
// with peaks of similar size one period before AND after it (2-12.5 ms, +-1 sample) belongs to the instrument.
bool ClickEngine::periodicAt(int c, int64_t n, double f, const double* ar, const double* efBuf, int64_t E0, int nE) noexcept {
    auto res = [&](int64_t q) {
        const int64_t i = q - E0; if (i >= 0 && i < nE) return std::abs(efBuf[size_t(i)]);
        double s1 = 0; for (int k = 0; k <= p; ++k) s1 += ar[k] * at(c, q - k); return std::abs(s1);
    };
    const int l0 = int(0.002 * fs), l1 = int(0.0125 * fs);
    for (int L = l0; L <= l1; ++L) {
        double back = 0, fwd = 0;
        for (int j = -1; j <= 1; ++j) { back = std::max(back, res(n - L + j)); fwd = std::max(fwd, res(n + L + j)); }
        if (std::min(back, fwd) >= kPeriodicRatio * f) return true;
    }
    return false;
}

void ClickEngine::analyse() noexcept {
    const int64_t s = nextHop;
    const bool mouth = cur.mode == Mode::Mouth;
    const double T = thresholdFor(cur.sensitivity) * (1 - 0.35 * std::clamp(-cur.skew, 0.0, 1.0));   // negative skew: low clicks leave a small residual
    // negative skew: wide, low clicks (vinyl) - longer clicks allowed and a wider repair area around each
    const double neg = std::clamp(-cur.skew, 0.0, 1.0);
    const int maxLen = std::clamp(int(std::lround(cur.maxLenMs * (1 + 2 * neg) * 0.001 * fs)), 1, maxLenMax);
    const int64_t F0 = s - frameExt, F1 = s + hop + frameExt, R0 = s - 16, R1 = s + hop + maxLenMax + 16;
    const int nR = int(R1 - R0);
    bool any = false;
    for (int c = 0; c < nch; ++c) {
        auto x = [&](int64_t i) { return mouth ? atHp(c, i) : atDet(c, i); };
        std::fill(score[c].begin(), score[c].end(), 0.0f);
        const int nF = int(F1 - F0);
        for (int i = 0; i < nF; ++i) frame[size_t(i)] = x(F0 + i);
        if (!arModel(frame.data(), nF, nullptr, 0, a.data())) {   // (near) digital silence: any isolated non-zero sample is a click
            for (int i = 0; i < nR; ++i) if (std::abs(x(R0 + i)) > 1e-6) { score[c][size_t(i)] = 2.0f; any = true; }
            continue;
        }
        const int64_t E0 = std::min(F0, R0), E1 = std::max(F1, R1);
        const int nE = int(E1 - E0);
        for (int i = 0; i < nE; ++i) { const int64_t n = E0 + i; double s1 = 0; for (int k = 0; k <= p; ++k) s1 += a[size_t(k)] * x(n - k); ef[size_t(i)] = s1; }
        for (int i = 0; i < nF; ++i) mag[size_t(i)] = std::abs(ef[size_t(F0 - E0 + i)]);
        std::nth_element(mag.begin(), mag.begin() + nF / 2, mag.begin() + nF);
        const double thr = std::max(T * (1.4826 * mag[size_t(nF / 2)] + 1e-12), 1e-6);
        thrC[c] = thr; sigC[c] = thr / T;
        for (int i = 0; i < nR; ++i) {
            const int64_t n = R0 + i;
            const double f = std::abs(ef[size_t(n - E0)]);
            if (f <= 0.3 * thr) continue;
            double s2 = 0; for (int k = 0; k <= p; ++k) s2 += a[size_t(k)] * x(n + k);
            score[c][size_t(i)] = float(std::min(f, std::abs(s2)) / thr);
            if (score[c][size_t(i)] > 1.0f && !mouth && periodicAt(c, n, f, a.data(), ef.data(), E0, nE)) score[c][size_t(i)] = 0.0f;   // brass, buzzy voices: a residual peak every period is the instrument
            if (score[c][size_t(i)] > 1.0f) any = true;
        }
    }
    if (!any) return;
    const int mul = fs <= 50000 ? 1 : (fs <= 100000 ? 2 : 4);
    const int bridge = 8 * mul, onsetWin = int(0.004 * fs), backMax = 16 * mul;
    for (int c = 0; c < nch; ++c) {
        if (cur.link && c > 0) break;   // linked: one pass over the strongest score of all channels
        auto sc = [&](int i) { if (cur.link) { float m = 0; for (int k = 0; k < nch; ++k) m = std::max(m, score[k][size_t(i)]); return m; } return score[c][size_t(i)]; };
        int i = 0;
        while (i < nR) {
            if (sc(i) <= 1.0f) { ++i; continue; }
            int first = i, last = i, gapRun = 0;
            for (int j = i + 1; j < nR; ++j) { if (sc(j) > 1.0f) { last = j; gapRun = 0; } else if (++gapRun > bridge) break; }
            i = last + 1;
            const int64_t f = R0 + first;
            if (f < s || f >= s + hop) continue;               // runs are owned by the hop they start in
            // hysteresis: include the decaying edges of the click
            // backwards only a little (a click starts abruptly; the budget is needed for its decaying tail)
            for (int j = first - 1, miss = 0, f0 = first; j >= 0 && last - j < maxLen && f0 - j <= backMax; --j) { if (sc(j) > 0.3f) { first = j; miss = 0; } else if (++miss > bridge) break; }
            for (int j = last + 1, miss = 0; j < nR && j - first < maxLen; ++j) { if (sc(j) > 0.3f) { last = j; miss = 0; } else if (++miss > bridge) break; }
            i = std::max(i, last + 1);
            const int wid = std::clamp(int(std::lround((cur.widenMs + 0.5 * neg) * 1e-3 * fs)) + 2, 2, dil);
            const int64_t g0 = R0 + first - wid, g1 = R0 + last + 1 + wid;
            if (g1 - g0 > maxLen + 2 * wid) continue;          // too long for a click: leave it alone
            // a transient that starts a new, louder event (drum hit, consonant) is not a click
            bool onset = false;
            for (int k = 0; k < nch && !onset; ++k) {
                if (!cur.link && k != c) continue;
                double e0 = 0, e1 = 0;
                const int gapGuard = int(0.001 * fs);   // keep the click's own edges out of the comparison
                // sample-to-sample difference: a high-band measure without filter ringing, bass hardly counts
                for (int q = 1; q <= onsetWin; ++q) {
                    const int64_t a0 = g0 - gapGuard - q, b0 = g1 + gapGuard + q;
                    const double u = mouth ? atHp(k, a0) : at(k, a0) - at(k, a0 - 1), v = mouth ? atHp(k, b0) : at(k, b0) - at(k, b0 - 1); e0 += u * u; e1 += v * v;   // mouth: the high band (the voice goes on below it)
                }
                if (e1 > (mouth ? kMouthOnsetRatio : 4.0) * e0 + 1e-10 * onsetWin) onset = true;   // mouth: lip smacks sit right before words
                // a click is over when the gap ends; a hit / noise burst goes on: compare the high band right after the
                // gap with the gap itself (per sample)
                double eg = 0; for (int64_t q = g0; q < g1; ++q) { const double u = mouth ? atHp(k, q) : at(k, q) - at(k, q - 1); eg += u * u; }
                const double ePost = e1 / onsetWin, eGap = eg / double(g1 - g0);
                if (ePost > (mouth ? kMouthSustainRatio : kSustainRatio) * eGap) onset = true;
            }
            if (onset) continue;
            bool done = false;
            if (cur.link) { for (int k = 0; k < nch; ++k) done |= repair(k, g0, g1, mouth); }
            else done = repair(c, g0, g1, mouth);
            if (!done) continue;
            totalRepairs.fetch_add(1, std::memory_order_relaxed); ++repairsWindow;
            const int w = eventWrite.load(std::memory_order_relaxed);
            events[w % kEvents] = { g0, int(g1 - g0), cur.link ? -1 : c };
            eventWrite.store(w + 1, std::memory_order_release);
        }
    }
}

template <typename T>
void ClickEngine::processT(T* const* io, int numCh, int n) noexcept {
    const int nc = std::min(numCh, nch);
    double pin = 0, pout = 0;
    const double gTarget = std::pow(10.0, pending.outGainDb / 20);
    for (int j = 0; j < n; ++j) {
        if (written == nextHop + look) { cur = pending; if (!cur.bypass) analyse(); nextHop += hop; }   // bypassed: no analysis (CPU)
        for (int c = 0; c < nch; ++c) {
            const double v = c < nc ? double(io[c][j]) : 0.0;
            at(c, written) = v; atOrig(c, written) = v;
            const double h = hb0 * v + hz1[c]; hz1[c] = hb1 * v - ha1 * h + hz2[c]; hz2[c] = hb2 * v - ha2 * h; atHp(c, written) = h;
            const double l = lb0 * v + lz1[c]; lz1[c] = lb1 * v - la1 * l + lz2[c]; lz2[c] = lb2 * v - la2 * l;
            const double sk = std::clamp(pending.skew, 0.0, 1.0);   // positive skew: more weight on the high band (a whitened
            atDet(c, written) = (1 - 0.6 * sk) * v + 0.6 * sk * h;     // signal suits AR detection; a low-passed one would not)
            (void) l;
            pin = std::max(pin, std::abs(v));
        }
        const int64_t o = written - delay;
        gain += (gTarget - gain) * 0.001;
        for (int c = 0; c < nc; ++c) {
            const double clean = at(c, o), raw = atOrig(c, o);
            double y = cur.bypass ? raw : (cur.listen == Listen::Clicks ? raw - clean : clean);
            if (!cur.bypass) y *= gain;
            io[c][j] = T(y); pout = std::max(pout, std::abs(y));
        }
        ++written;
    }
    processedSamples.store(written, std::memory_order_relaxed);
    if (written - windowStart >= int64_t(fs)) { repairsPerSecond.store(float(repairsWindow * fs / double(written - windowStart))); repairsWindow = 0; windowStart = written; }
    inPeakDb.store(float(20 * std::log10(pin + 1e-12))); outPeakDb.store(float(20 * std::log10(pout + 1e-12)));
}

template void ClickEngine::processT<float>(float* const*, int, int) noexcept;
template void ClickEngine::processT<double>(double* const*, int, int) noexcept;
} // namespace fixclick
