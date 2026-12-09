#include "BandsEngine.h"
#include "BandsTuning.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <complex>

namespace bands {
namespace {
constexpr double kPi = std::numbers::pi;
inline double dbToLin(double d) { return std::pow(10.0, d / 20.0); }
inline double linToDb(double v) { return 20.0 * std::log10(std::max(v, 1e-12)); }
constexpr double kQ1 = 0.5411961001461970, kQ2 = 1.3065629648763766;   // 4th-order Butterworth
}

double staticGain(const BandSettings& b, double L) noexcept {
    const double T = b.thresholdDb, W = std::max(0.0, b.kneeDb), Rg = std::max(0.0, b.rangeDb);
    const double R = b.mode == DynMode::Limit ? 1e9 : std::max(1.0, b.ratio);
    auto knee = [&](double x) {   // soft-knee "amount above threshold" (x = L - T)
        if (W > 0 && std::abs(x) <= W / 2) return (x + W / 2) * (x + W / 2) / (2 * W);
        return std::max(0.0, x);
    };
    switch (b.mode) {
    case DynMode::Compress:
    case DynMode::Limit: return std::max(-Rg, -(1.0 - 1.0 / R) * knee(L - T));
    case DynMode::Expand: return std::max(-Rg, -(1.0 - 1.0 / R) * kExpandSlopeMul * knee(T + kExpandThreshOffsetDb - L));
    case DynMode::Gate: { const double u = knee(T - L); return W > 0 ? std::max(-Rg, -Rg * std::min(1.0, u / std::max(W, 1e-9))) : (L < T ? -Rg : 0.0); }
    case DynMode::Upward: return std::min(Rg, (1.0 - 1.0 / R) * knee(T - L));
    }
    return 0.0;
}

void Svf2::set(double fc, double q, double sr) noexcept { g = std::tan(kPi * std::clamp(fc, 5.0, 0.49 * sr) / sr); k = 1.0 / q; }
double Svf2::lp(double x) noexcept {
    const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = x - i2, v1 = a1 * i1 + a2 * v3, v2 = i2 + a2 * i1 + a3 * v3;
    i1 = 2 * v1 - i1; i2 = 2 * v2 - i2; return v2;
}
double Svf2::hp(double x) noexcept {
    const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = x - i2, v1 = a1 * i1 + a2 * v3, v2 = i2 + a2 * i1 + a3 * v3;
    i1 = 2 * v1 - i1; i2 = 2 * v2 - i2; return x - k * v1 - v2;
}

double Svf2::ap(double x) noexcept {
    const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = x - i2, v1 = a1 * i1 + a2 * v3, v2 = i2 + a2 * i1 + a3 * v3;
    i1 = 2 * v1 - i1; i2 = 2 * v2 - i2; return x - 2.0 * k * v1;
}

void LREdge::set(double fc, double fs, int order) noexcept {
    n = order; g = std::tan(kPi * std::clamp(fc, 5.0, 0.49 * fs) / fs);
    if (n == 2) { q[0] = q[1] = 0.7071067811865476; }
    if (n == 4) { q[0] = kQ1; q[1] = kQ2; }
    for (int s = 0; s < 2; ++s) {
        for (int st = 0; st < 2; ++st) { lpS[st][s].g = hpS[st][s].g = g; lpS[st][s].k = hpS[st][s].k = 1.0 / q[s]; }
        apS[s].g = g; apS[s].k = 1.0 / q[s];
    }
}
void LREdge::reset() noexcept {
    for (auto& a : lpS) for (auto& s : a) s.reset();
    for (auto& a : hpS) for (auto& s : a) s.reset();
    for (auto& s : apS) s.reset();
    l1[0] = l1[1] = h1[0] = h1[1] = a1 = 0;
}
namespace {
inline double onePoleLp(double x, double g, double& s) { const double v = (x - s) * g / (1.0 + g), y = v + s; s = y + v; return y; }
}
double LREdge::lp(double x) noexcept {
    if (n == 1) { x = onePoleLp(x, g, l1[0]); return onePoleLp(x, g, l1[1]); }
    const int ns = n == 4 ? 2 : 1;
    for (int st = 0; st < 2; ++st) for (int s = 0; s < ns; ++s) x = lpS[st][s].lp(x);
    return x;
}
double LREdge::hp(double x) noexcept {
    if (n == 1) { x = x - onePoleLp(x, g, h1[0]); return -(x - onePoleLp(x, g, h1[1])); }   // LR2: inverted HP
    const int ns = n == 4 ? 2 : 1;
    for (int st = 0; st < 2; ++st) for (int s = 0; s < ns; ++s) x = hpS[st][s].hp(x);
    return x;
}
double LREdge::ap(double x) noexcept {
    if (n == 1) { const double l = onePoleLp(x, g, a1); return l - (x - l); }
    const int ns = n == 4 ? 2 : 1;
    for (int s = 0; s < ns; ++s) x = apS[s].ap(x);
    return x;
}

void BandDynamics::prepare(int maxLa) {
    win.assign(size_t(maxLa + 4), 0.0); idx.assign(size_t(maxLa + 4), 0); gdelay.assign(size_t(maxLa + 4), 0.0);
    reset();
}
void BandDynamics::reset() noexcept {
    for (auto& f : hp) f.reset();
    for (auto& f : lp) f.reset();
    ms = 0; gain = 0; activity = 0; head = tail = 0; t = 0; gpos = 0;
    std::fill(gdelay.begin(), gdelay.end(), 0.0);
}

double bandResponseDb(const BandSettings& s, double g, double f, PhaseMode mode) noexcept {
    if (!s.enabled || std::abs(g) < 1e-9) return 0.0;
    const double lo = std::clamp(s.loHz, 10.0, 30000.0), hi = std::clamp(std::max(s.hiHz, lo * 1.01), 10.0, 30000.0);
    const int slope = std::clamp(s.slope / 6, 1, 8) * 6;
    const bool openLo = s.loHz <= 20.0, openHi = s.hiHz >= 20000.0;
    const double G = std::pow(10.0, g / 20.0);
    if (mode == PhaseMode::Linear) {   // 1 + (G - 1) * (M_hi - M_lo), zero phase
        const double mh = openHi ? 1.0 : LinPhaseBank::magnitude(f, hi, slope), ml = openLo ? 0.0 : LinPhaseBank::magnitude(f, lo, slope);
        return 20 * std::log10(std::abs(1.0 + (G - 1.0) * (mh - ml)) + 1e-30);
    }
    if (mode == PhaseMode::Minimum) {   // analog LR split: AP_hi LP_lo + G LP_hi HP_lo + HP_hi HP_lo
        using C = std::complex<double>;
        const int n = slope <= 12 ? 1 : slope <= 30 ? 2 : 4;
        auto D = [n](C sn) { if (n == 1) return 1.0 + sn; if (n == 2) return sn * sn + std::sqrt(2.0) * sn + 1.0;
                             return (sn * sn + sn / kQ1 + 1.0) * (sn * sn + sn / kQ2 + 1.0); };
        auto lr = [&](double fc, bool high) { const C sn(0, f / fc); const C d = D(sn);
            if (!high) return 1.0 / (d * d);
            const C h = std::pow(sn, n) / d; return (n == 1 ? -1.0 : 1.0) * h * h; };
        auto ap = [&](double fc) { const C sn(0, f / fc); return D(-sn) / D(sn); };
        C y;
        if (openLo && openHi) y = G;
        else if (openLo) y = G * lr(hi, false) + lr(hi, true);
        else if (openHi) y = lr(lo, false) + G * lr(lo, true);
        else y = ap(hi) * lr(lo, false) + G * lr(hi, false) * lr(lo, true) + lr(hi, true) * lr(lo, true);
        return 20 * std::log10(std::abs(y) + 1e-30);
    }
    double db = 0;
    if (openLo && openHi) return g;
    if (lo > 20.0 && hi >= 20000.0) {
        peq::BandParams a; a.type = peq::BandType::HighShelf; a.freq = lo; a.gainDb = g; a.slopeDbPerOct = slope; a.q = 0.7071;
        return 20 * std::log10(std::abs(peq::evalBandAnalog(a, f)) + 1e-30);
    }
    peq::BandParams z; z.freq = hi; z.slopeDbPerOct = slope; z.q = 0.7071;
    if (lo > 20.0) {
        peq::BandParams a; a.type = peq::BandType::HighShelf; a.freq = lo; a.gainDb = g; a.slopeDbPerOct = slope; a.q = 0.7071;
        db += 20 * std::log10(std::abs(peq::evalBandAnalog(a, f)) + 1e-30);
        z.type = peq::BandType::HighShelf; z.gainDb = -g;
    } else { z.type = peq::BandType::LowShelf; z.gainDb = g; }
    return db + 20 * std::log10(std::abs(peq::evalBandAnalog(z, f)) + 1e-30);
}

int BandsCore::latencyFor(const BandsParams& p) const noexcept {
    double la = 0;
    for (const auto& b : p.bands) if (b.enabled) la = std::max(la, std::clamp(b.lookaheadMs, 0.0, 20.0));
    return int(std::lround(la * 1e-3 * fs / laQuant)) * laQuant + (p.phase == PhaseMode::Linear ? lin.latency() : 0);
}

void BandsCore::prepare(double sampleRate, int, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2);
    const int maxLa = int(std::ceil(0.02 * fs)) + 2;
    for (int b = 0; b < kMaxBands; ++b)
        for (int c = 0; c < 2; ++c) {
            shelfA[b][c].prepare(fs, fs); shelfB[b][c].prepare(fs, fs); dyn[b][c].prepare(maxLa);
            shelfA[b][c].enableGainCache(0.5); shelfB[b][c].enableGainCache(0.5);
        }
    lin.prepare(fs);
    dlen = maxLa + peq::kSubBlock + 2; delayL.assign(size_t(dlen), 0.0); delayR.assign(size_t(dlen), 0.0);
    drlen = maxLa + lin.latency() + 64; dryL.assign(size_t(drlen), 0.0); dryR.assign(size_t(drlen), 0.0);
    gRingLen = lin.latency() + peq::kSubBlock + 4;
    for (auto& a : gRing) for (auto& r : a) r.assign(size_t(gRingLen), 0.0);
    activePhase = pending.phase; modeGate = 1;
    first = true; cur = pending;
    reset();
}

void BandsCore::reset() noexcept {
    for (int b = 0; b < kMaxBands; ++b)
        for (int c = 0; c < 2; ++c) {
            shelfA[b][c].reset(); shelfB[b][c].reset(); dyn[b][c].reset(); gainNow[b][c] = 0;
            for (int s = 0; s < 2; ++s) { soloHp[b][c][s].reset(); soloLp[b][c][s].reset(); }
        }
    std::fill(delayL.begin(), delayL.end(), 0.0); std::fill(delayR.begin(), delayR.end(), 0.0); dpos = 0;
    std::fill(dryL.begin(), dryL.end(), 0.0); std::fill(dryR.begin(), dryR.end(), 0.0); drpos = 0;
    for (int b = 0; b < kMaxBands; ++b) {
        for (int c = 0; c < 2; ++c) { mpLo[b][c].reset(); mpHi[b][c].reset(); std::fill(gRing[b][c].begin(), gRing[b][c].end(), 0.0); }
        mpAct[b] = 0; mpKey[b] = -1; mpLoF[b] = mpHiF[b] = 0;
    }
    gRingPos = 0;
    lin.reset();
}

void BandsCore::configureFilters() noexcept {
    // map each band to shelf targets (frequencies/slopes/placement); the dynamic gain is set per sub-block
    for (int b = 0; b < kMaxBands; ++b) {
        const auto& s = cur.bands[size_t(b)];
        const bool on = s.enabled;
        const double lo = std::clamp(s.loHz, 10.0, 30000.0), hi = std::clamp(std::max(s.hiHz, lo * 1.01), 10.0, 30000.0);
        for (int c = 0; c < 2; ++c) {
            peq::BandParams a = peq::BandParams::off(), z = peq::BandParams::off();
            const bool chOn = on && (s.stereo == StereoMode::Stereo || c == 0);
            peq::StereoPlacement pl = peq::StereoPlacement::Stereo;
            if (s.stereo == StereoMode::Stereo) pl = c == 0 ? peq::StereoPlacement::Left : peq::StereoPlacement::Right;
            else pl = s.stereo == StereoMode::Mid ? peq::StereoPlacement::Mid : peq::StereoPlacement::Side;
            const int slope = std::clamp(s.slope / 6, 1, 8) * 6;
            if (chOn) {
                if (lo > 20.0) { a.enabled = true; a.type = peq::BandType::HighShelf; a.freq = lo; a.slopeDbPerOct = slope; a.q = 0.7071; a.placement = pl; }
                if (hi < 20000.0) {
                    z.enabled = true; z.freq = hi; z.slopeDbPerOct = slope; z.q = 0.7071; z.placement = pl;
                    z.type = lo > 20.0 ? peq::BandType::HighShelf : peq::BandType::LowShelf;   // open below: low shelf (+G)
                }
            }
            shelfA[b][c].setTarget(a); shelfB[b][c].setTarget(z);
        }
    }
}

void BandsCore::process(float* const* ch, int numCh, int n, const float* const* sc, int scCh) noexcept { processT(ch, numCh, n, sc, scCh); }
void BandsCore::process(double* const* ch, int numCh, int n, const double* const* sc, int scCh) noexcept { processT(ch, numCh, n, sc, scCh); }

template <typename T>
void BandsCore::processT(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept {
    cur = pending;
    if (first) { mixS = cur.mix; outS = dbToLin(cur.outDb); bypassMix = cur.bypass ? 1 : 0; first = false; }
    configureFilters();
    const bool stereo = numCh >= 2 && nch >= 2;
    const bool haveSc = sc != nullptr && scCh > 0;
    {   double la = 0; for (const auto& b : cur.bands) if (b.enabled) la = std::max(la, std::clamp(b.lookaheadMs, 0.0, 20.0));
        laMax = int(std::lround(la * 1e-3 * fs / laQuant)) * laQuant; }
    const double gateStep = 1.0 / (0.01 * fs);
    const double sC = 1.0 - std::exp(-1.0 / (0.02 * fs));
    // per band constants
    struct BC { double rmsC, att, rel, actC; int la; bool openAttack; };
    BC bc[kMaxBands];
    for (int b = 0; b < kMaxBands; ++b) {
        const auto& s = cur.bands[size_t(b)];
        const double dlo = s.triggerSeparate ? s.trigLoHz : s.loHz, dhi = s.triggerSeparate ? s.trigHiHz : s.hiHz;
        const double fc = std::sqrt(std::max(dlo, 20.0) * std::min(dhi, 20000.0));
        const double tauRms = std::clamp(4.0 / fc, 0.002, 0.04);
        const double fScale = std::clamp(std::pow(fc / 1000.0, -0.3), 0.4, 2.5);   // faster in the highs, slower in the lows
        bc[b] = { 1.0 - std::exp(-1.0 / (tauRms * fs)),
                  1.0 - std::exp(-1.0 / (std::max(0.05, s.attackMs * fScale) * 1e-3 * fs)),
                  std::max(5.0, s.releaseMs * fScale), 1.0 - std::exp(-1.0 / (2.0 * fs)),
                  std::min(laMax, int(std::lround(std::clamp(s.lookaheadMs, 0.0, 20.0) * 1e-3 * fs))),
                  s.mode == DynMode::Expand || s.mode == DynMode::Gate };
        for (int c = 0; c < 2; ++c) {
            dyn[b][c].hp[0].set(std::max(dlo, 10.0), kQ1, fs); dyn[b][c].hp[1].set(std::max(dlo, 10.0), kQ2, fs);
            dyn[b][c].lp[0].set(std::min(dhi, 0.45 * fs), kQ1, fs); dyn[b][c].lp[1].set(std::min(dhi, 0.45 * fs), kQ2, fs);
        }
    }
    bool anySolo = false; for (const auto& s : cur.bands) anySolo |= s.enabled && s.solo;
    double inPk = 0, outPk = 0;
    double levMax[kMaxBands]; for (auto& v : levMax) v = -200;

    for (int start = 0; start < n; start += peq::kSubBlock) {
        const int m = std::min(peq::kSubBlock, n - start);
        if (cur.phase != activePhase && modeGate <= 0.0) {   // switch processing mode while silent
            activePhase = cur.phase;
            for (int b = 0; b < kMaxBands; ++b)
                for (int c = 0; c < 2; ++c) { shelfA[b][c].reset(); shelfB[b][c].reset(); mpLo[b][c].reset(); mpHi[b][c].reset(); std::fill(gRing[b][c].begin(), gRing[b][c].end(), 0.0); }
            for (int b = 0; b < kMaxBands; ++b) { mpAct[b] = 0; mpKey[b] = -1; }
            lin.reset(); gRingPos = 0;
        }
        const int modeLat = activePhase == PhaseMode::Linear ? lin.latency() : 0;
        for (int j = 0; j < m; ++j) {
            const double x0 = double(io[0][start + j]), x1 = stereo ? double(io[1][start + j]) : 0.0;
            inPk = std::max({inPk, std::abs(x0), std::abs(x1)});
            // dry (for mix / bypass), delayed by the latency
            dryL[size_t(drpos)] = x0; dryR[size_t(drpos)] = x1;
            const int rp = (drpos - laMax - modeLat + 2 * drlen) % drlen; dL[size_t(j)] = dryL[size_t(rp)]; dR[size_t(j)] = dryR[size_t(rp)];
            drpos = (drpos + 1) % drlen;
            // audio delayed by the maximum lookahead
            delayL[size_t(dpos)] = x0; delayR[size_t(dpos)] = x1;
            const int ap = (dpos - laMax + dlen) % dlen; bufL[size_t(j)] = delayL[size_t(ap)]; bufR[size_t(j)] = delayR[size_t(ap)];
            dpos = (dpos + 1) % dlen;
            // detection + dynamics per band
            for (int b = 0; b < kMaxBands; ++b) {
                const auto& s = cur.bands[size_t(b)];
                if (!s.enabled || s.bypass) { gainNow[b][0] = gainNow[b][1] = 0; continue; }
                double src0 = x0, src1 = x1;
                if (s.sidechain && haveSc) { src0 = double(sc[0][start + j]); src1 = double(sc[scCh > 1 ? 1 : 0][start + j]); }
                double d[2];
                const bool ms = stereo && s.stereo != StereoMode::Stereo;
                if (ms) { d[0] = s.stereo == StereoMode::Mid ? 0.5 * (src0 + src1) : 0.5 * (src0 - src1); d[1] = 0; }
                else { d[0] = src0; d[1] = src1; }
                const int wc = (stereo && !ms) ? 2 : 1;
                double lev[2] = {-200, -200};
                for (int c = 0; c < wc; ++c) {
                    auto& D = dyn[b][c];
                    double v = D.hp[1].hp(D.hp[0].hp(d[c]));
                    v = D.lp[1].lp(D.lp[0].lp(v));
                    D.ms += bc[b].rmsC * (v * v - D.ms);
                    lev[c] = linToDb(std::sqrt(2.0 * D.ms));   // a sine reads its peak level
                }
                levMax[b] = std::max({levMax[b], lev[0], lev[1]});
                if (wc == 2) {   // stereo link: towards the louder channel
                    const double mx = std::max(lev[0], lev[1]);
                    for (int c = 0; c < 2; ++c) lev[c] = s.link * mx + (1 - s.link) * lev[c];
                }
                for (int c = 0; c < wc; ++c) {
                    auto& D = dyn[b][c];
                    const double target = staticGain(s, lev[c]);
                    // lookahead: extremum over the next `la` samples (min for downward/upward compression, max for expansion/gate)
                    const int la = bc[b].la; const int cap = int(D.win.size());
                    const double key = bc[b].openAttack ? -target : target;   // we keep the minimum of `key`
                    while (D.tail != D.head) { const int bk = (D.tail - 1 + cap) % cap; if (D.win[size_t(bk)] >= key) D.tail = bk; else break; }
                    D.win[size_t(D.tail)] = key; D.idx[size_t(D.tail)] = D.t; D.tail = (D.tail + 1) % cap;
                    while (D.idx[size_t(D.head)] <= D.t - la - 1) D.head = (D.head + 1) % cap;
                    ++D.t;
                    const double tgt = bc[b].openAttack ? -D.win[size_t(D.head)] : D.win[size_t(D.head)];
                    // ballistics: attack towards more gain change (expansion/gate: attack = opening), program-dependent release
                    const bool towardsMore = std::abs(tgt) > std::abs(D.gain);
                    const bool useAttack = bc[b].openAttack ? !towardsMore : towardsMore;
                    D.activity += bc[b].actC * ((std::abs(D.gain) > 1.0 ? 1.0 : 0.0) - D.activity);
                    const double relMs = bc[b].rel * (1.0 + D.activity);   // sustained gain change -> slower release
                    const double rc = 1.0 - std::exp(-1.0 / (relMs * 1e-3 * fs));
                    D.gain += (useAttack ? bc[b].att : rc) * (tgt - D.gain);
                    // delay the gain so that the band's own lookahead (not the maximum) leads the audio
                    const int gcap = int(D.gdelay.size());
                    D.gdelay[size_t(D.gpos)] = D.gain;
                    gainNow[b][c] = D.gdelay[size_t((D.gpos - (laMax - la) + gcap) % gcap)];
                    D.gpos = (D.gpos + 1) % gcap;
                }
                if (wc == 1) gainNow[b][1] = gainNow[b][0];
            }
            for (int b = 0; b < kMaxBands; ++b) {
                const auto& s = cur.bands[size_t(b)];
                for (int c = 0; c < 2; ++c)
                    gBuf[b][c][j] = !s.enabled ? 0.0 : s.mute ? -200.0 : s.bypass ? 0.0 : std::clamp(gainNow[b][c] + s.gainDb, -60.0, 30.0);
            }
        }
        if (activePhase == PhaseMode::Minimum) processMinimum(m, stereo);
        else if (activePhase == PhaseMode::Linear) processLinear(m, stereo);
        else {
        // full-range bands (both edges open) have no filter: plain per-sample gain (L/R or M/S)
        for (int b = 0; b < kMaxBands; ++b) {
            const auto& s = cur.bands[size_t(b)];
            if (!s.enabled || s.loHz > 20.0 || s.hiHz < 20000.0) continue;
            for (int j = 0; j < m; ++j) {
                const double g0 = std::pow(10.0, std::max(gBuf[b][0][j], -30.0) / 20.0), g1 = std::pow(10.0, std::max(gBuf[b][1][j], -30.0) / 20.0);
                double& L = bufL[size_t(j)]; double& R = bufR[size_t(j)];
                if (!stereo) L *= g0;
                else if (s.stereo == StereoMode::Stereo) { L *= g0; R *= g1; }
                else { double mid = 0.5 * (L + R), side = 0.5 * (L - R); (s.stereo == StereoMode::Mid ? mid : side) *= g0; L = mid + side; R = mid - side; }
            }
        }
        // apply the dynamic filters (gain sampled at the end of the sub-block; coefficients are interpolated per sample)
        for (int b = 0; b < kMaxBands; ++b) {
            const auto& s = cur.bands[size_t(b)];
            for (int c = 0; c < 2; ++c) {
                double g = s.enabled ? (s.mute ? -30.0 : gainNow[b][c] + (s.bypass ? 0.0 : s.gainDb)) : 0.0;
                g = std::clamp(g, -30.0, 30.0);
                shelfA[b][c].setDynOffset(g);
                const bool openBelow = s.loHz <= 20.0;
                shelfB[b][c].setDynOffset(openBelow ? g : -g);
                shelfA[b][c].process(bufL.data(), bufR.data(), m, stereo);
                shelfB[b][c].process(bufL.data(), bufR.data(), m, stereo);
            }
        }
        }
        for (int b = 0; b < kMaxBands; ++b)
            bandGainDb[size_t(b)].store(float(cur.bands[size_t(b)].enabled ? 0.5 * (gainNow[b][0] + gainNow[b][1]) : 0.0), std::memory_order_relaxed);
        // solo: hear only the soloed band regions (of the processed signal)
        if (anySolo) {
            for (int j = 0; j < m; ++j) {
                double sL = 0, sR = 0;
                for (int b = 0; b < kMaxBands; ++b) {
                    const auto& s = cur.bands[size_t(b)];
                    if (!s.enabled || !s.solo) continue;
                    double v[2] = { bufL[size_t(j)], bufR[size_t(j)] };
                    for (int c = 0; c < 2; ++c) {
                        auto& H = soloHp[b][c]; auto& Lp = soloLp[b][c];
                        H[0].set(std::max(s.loHz, 10.0), kQ1, fs); H[1].set(std::max(s.loHz, 10.0), kQ2, fs);
                        Lp[0].set(std::min(s.hiHz, 0.45 * fs), kQ1, fs); Lp[1].set(std::min(s.hiHz, 0.45 * fs), kQ2, fs);
                        double y = v[c];
                        if (s.loHz > 20.0) y = H[1].hp(H[0].hp(y));
                        if (s.hiHz < 20000.0) y = Lp[1].lp(Lp[0].lp(y));
                        v[c] = y;
                    }
                    sL += v[0]; sR += v[1];
                }
                bufL[size_t(j)] = sL; bufR[size_t(j)] = sR;
            }
        }
        // output: mix (0..200 %), output gain, soft bypass
        for (int j = 0; j < m; ++j) {
            mixS += sC * (std::clamp(cur.mix, 0.0, 2.0) - mixS);
            outS += sC * (dbToLin(cur.outDb) - outS);
            const double bT = cur.bypass ? 1.0 : 0.0; bypassMix += std::clamp(bT - bypassMix, -1.0 / (0.02 * fs), 1.0 / (0.02 * fs));
            double y0 = dL[size_t(j)] + mixS * (bufL[size_t(j)] - dL[size_t(j)]), y1 = dR[size_t(j)] + mixS * (bufR[size_t(j)] - dR[size_t(j)]);
            y0 *= outS; y1 *= outS;
            y0 = (1 - bypassMix) * y0 + bypassMix * dL[size_t(j)]; y1 = (1 - bypassMix) * y1 + bypassMix * dR[size_t(j)];
            modeGate = std::clamp(modeGate + (cur.phase == activePhase ? gateStep : -gateStep), 0.0, 1.0);
            y0 *= modeGate; y1 *= modeGate;
            io[0][start + j] = T(y0); if (stereo) io[1][start + j] = T(y1);
            outPk = std::max({outPk, std::abs(y0), std::abs(y1)});
        }
    }
    for (int b = 0; b < kMaxBands; ++b) bandLevelDb[size_t(b)].store(float(std::max(-120.0, levMax[b])), std::memory_order_relaxed);
    inPeakDb.store(float(linToDb(inPk))); outPeakDb.store(float(linToDb(outPk)));
}

namespace { inline double dbLin(double db) { return std::exp(db * 0.11512925464970229); } }

void BandsCore::processMinimum(int m, bool stereo) noexcept {
    const double fsm = 1.0 - std::exp(-peq::kSubBlock / (0.02 * fs)), actStep = 1.0 / (0.02 * fs);
    for (int b = 0; b < kMaxBands; ++b) {
        const auto& s = cur.bands[size_t(b)];
        const int order = s.slope <= 12 ? 1 : s.slope <= 30 ? 2 : 4;
        const bool openLo = s.loHz <= 20.0, openHi = s.hiHz >= 20000.0;
        const int key = s.enabled ? order | (openLo ? 8 : 0) | (openHi ? 16 : 0) | (int(s.stereo) << 5) : -1;
        if (key != mpKey[b] && mpAct[b] <= 0.0) {   // (re)build the structure while faded out
            mpKey[b] = key;
            for (int c = 0; c < 2; ++c) { mpLo[b][c].reset(); mpHi[b][c].reset(); }
            mpLoF[b] = std::log(std::clamp(s.loHz, 10.0, 0.45 * fs)); mpHiF[b] = std::log(std::clamp(s.hiHz, 10.0, 0.45 * fs));
        }
        if (mpKey[b] < 0) continue;
        const double tgt = key == mpKey[b] ? 1.0 : 0.0;
        if (key == mpKey[b]) {   // smooth edge frequencies (log domain, ~20 ms)
            mpLoF[b] += fsm * (std::log(std::clamp(s.loHz, 10.0, 0.45 * fs)) - mpLoF[b]);
            mpHiF[b] += fsm * (std::log(std::clamp(std::max(s.hiHz, s.loHz * 1.01), 10.0, 0.45 * fs)) - mpHiF[b]);
        }
        const int ord = mpKey[b] & 7; const bool oLo = mpKey[b] & 8, oHi = mpKey[b] & 16;
        const auto sm = StereoMode((mpKey[b] >> 5) & 3);
        for (int c = 0; c < 2; ++c) { mpLo[b][c].set(std::exp(mpLoF[b]), fs, ord); mpHi[b][c].set(std::exp(mpHiF[b]), fs, ord); }
        auto band = [&](double x, double g, int c) {
            if (oLo && oHi) return g * x;
            if (oLo) { const double M = mpHi[b][c].lp(x), H = mpHi[b][c].hp(x); return g * M + H; }
            if (oHi) { const double Lw = mpLo[b][c].lp(x), M = mpLo[b][c].hp(x); return Lw + g * M; }
            const double Lw = mpLo[b][c].lp(x), R = mpLo[b][c].hp(x);
            const double M = mpHi[b][c].lp(R), H = mpHi[b][c].hp(R);
            return mpHi[b][c].ap(Lw) + g * M + H;
        };
        for (int j = 0; j < m; ++j) {
            mpAct[b] = tgt > mpAct[b] ? std::min(tgt, mpAct[b] + actStep) : std::max(tgt, mpAct[b] - actStep);
            const double a = mpAct[b];
            double& L = bufL[size_t(j)]; double& R = bufR[size_t(j)];
            if (!stereo) { const double y = band(L, dbLin(gBuf[b][0][j]), 0); L += a * (y - L); continue; }
            if (sm == StereoMode::Stereo) {
                const double yl = band(L, dbLin(gBuf[b][0][j]), 0), yr = band(R, dbLin(gBuf[b][1][j]), 1);
                L += a * (yl - L); R += a * (yr - R);
            } else {
                double mid = 0.5 * (L + R), side = 0.5 * (L - R);
                double& w = sm == StereoMode::Mid ? mid : side;
                const double y = band(w, dbLin(gBuf[b][0][j]), 0); w += a * (y - w);
                L = mid + side; R = mid - side;
            }
        }
    }
}

void BandsCore::processLinear(int m, bool stereo) noexcept {
    using cplx = std::complex<double>;
    bool ready[kMaxBands]; int E = 0; int order[LinPhaseBank::kMaxEdges]; double ofc[LinPhaseBank::kMaxEdges]; int posOf[LinPhaseBank::kMaxEdges];
    for (int b = 0; b < kMaxBands; ++b) {
        const auto& s = cur.bands[size_t(b)];
        const bool openLo = s.loHz <= 20.0, openHi = s.hiHz >= 20000.0;
        const double lo = std::clamp(s.loHz, 10.0, 0.45 * fs), hi = std::clamp(std::max(s.hiHz, s.loHz * 1.01), 10.0, 0.45 * fs);
        lin.setEdge(2 * b, s.enabled && !openLo ? lo : 0.0, s.slope);
        lin.setEdge(2 * b + 1, s.enabled && !openHi ? hi : 0.0, s.slope);
        ready[b] = s.enabled && (openLo || lin.edgeReady(2 * b)) && (openHi || lin.edgeReady(2 * b + 1));
        if (!ready[b]) continue;
        for (int e = 0; e < 2; ++e) {
            if (e == 0 ? openLo : openHi) continue;
            const double f = e == 0 ? lo : hi; int k = E++;
            while (k > 0 && ofc[k - 1] > f) { ofc[k] = ofc[k - 1]; order[k] = order[k - 1]; --k; }
            ofc[k] = f; order[k] = 2 * b + e;
        }
    }
    for (int k = 0; k < E; ++k) posOf[order[k]] = k;
    int cLo[kMaxBands], cHi[kMaxBands];   // covered regions [cLo, cHi]
    for (int b = 0; b < kMaxBands; ++b) if (ready[b]) {
        const auto& s = cur.bands[size_t(b)];
        cLo[b] = s.loHz <= 20.0 ? 0 : posOf[2 * b] + 1; cHi[b] = s.hiHz >= 20000.0 ? E : posOf[2 * b + 1];
    }
    const int lat = lin.latency();
    std::array<cplx, LinPhaseBank::kMaxEdges> y; cplx dry;
    for (int j = 0; j < m; ++j) {
        // band matrices from the gains delayed by the filter-bank latency
        double Bm[kMaxBands][4];
        const int rp = (gRingPos - lat + gRingLen) % gRingLen;
        for (int b = 0; b < kMaxBands; ++b) {
            for (int c = 0; c < 2; ++c) gRing[b][c][size_t(gRingPos)] = gBuf[b][c][j];
            if (!ready[b]) continue;
            const double g0 = dbLin(gRing[b][0][size_t(rp)]), g1 = dbLin(gRing[b][1][size_t(rp)]);
            const auto sm = cur.bands[size_t(b)].stereo;
            if (!stereo || sm == StereoMode::Stereo) { Bm[b][0] = g0; Bm[b][1] = 0; Bm[b][2] = 0; Bm[b][3] = stereo ? g1 : g0; }
            else if (sm == StereoMode::Mid) { Bm[b][0] = Bm[b][3] = 0.5 * (g0 + 1); Bm[b][1] = Bm[b][2] = 0.5 * (g0 - 1); }
            else { Bm[b][0] = Bm[b][3] = 0.5 * (1 + g0); Bm[b][1] = Bm[b][2] = 0.5 * (1 - g0); }
        }
        gRingPos = (gRingPos + 1) % gRingLen;
        lin.tick(bufL[size_t(j)], stereo ? bufR[size_t(j)] : 0.0, y, dry);
        cplx prev = 0, out = 0;
        for (int r = 0; r <= E; ++r) {
            const cplx curY = r < E ? y[size_t(order[r])] : dry;
            const cplx reg = curY - prev; prev = curY;
            double M0 = 1, M1 = 0, M2 = 0, M3 = 1; bool any = false;
            for (int b = 0; b < kMaxBands; ++b) {
                if (!ready[b] || r < cLo[b] || r > cHi[b]) continue;
                any = true;
                const double* B = Bm[b];
                const double n0 = B[0] * M0 + B[1] * M2, n1 = B[0] * M1 + B[1] * M3, n2 = B[2] * M0 + B[3] * M2, n3 = B[2] * M1 + B[3] * M3;
                M0 = n0; M1 = n1; M2 = n2; M3 = n3;
            }
            if (!any) { out += reg; continue; }
            out += cplx(M0 * reg.real() + M1 * reg.imag(), M2 * reg.real() + M3 * reg.imag());
        }
        bufL[size_t(j)] = out.real(); if (stereo) bufR[size_t(j)] = out.imag();
    }
}

template void BandsCore::processT<float>(float* const*, int, int, const float* const*, int) noexcept;
template void BandsCore::processT<double>(double* const*, int, int, const double* const*, int) noexcept;
} // namespace bands
