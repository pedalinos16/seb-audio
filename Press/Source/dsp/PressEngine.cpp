#include "PressEngine.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace press {
namespace {
constexpr double kPi = std::numbers::pi;
inline double dbToLin(double d) { return std::exp(d * 0.11512925464970229); }
inline double linToDb(double v) { return 20.0 * std::log10(std::max(v, 1e-12)); }
inline double kneeFn(double x, double W) {   // soft-knee "amount over threshold"
    if (W > 0 && std::abs(x) <= W / 2) return (x + W / 2) * (x + W / 2) / (2 * W);
    return std::max(0.0, x);
}
const StyleTuning& styleOf(const PressParams& p) { return kStyles[std::clamp(p.style, 0, kNumStyles - 1)]; }
// feed-forward computer (static curve per style: detector offset, effective ratio, level-dependent ratio)
inline double effRatio(const PressParams& p, const StyleTuning& st) noexcept {
    const double R = p.ratio >= 99.9 ? 1e9 : std::max(1.0, p.ratio);
    return R >= 1e8 ? R : 1.0 + 3.0 * std::pow((R - 1.0) / 3.0, kRatioExp) * st.ratioMul;
}
double ffGain(const PressParams& p, const StyleTuning& st, double L) noexcept {
    const double W = std::max(p.kneeDb, st.kneeMinDb), T = p.thresholdDb, Rg = std::max(0.0, p.rangeDb);
    const double R = p.ratio >= 99.9 ? 1e9 : std::max(1.0, p.ratio);
    if (st.upward) return std::min(Rg, (1.0 - 1.0 / R) * kneeFn(T - std::max(L, kUpwardFloorDb), W));
    const double o = L - st.detOffsetDb - T;
    return std::max(-Rg, -(1.0 - 1.0 / effRatio(p, st)) * kneeFn(o, W) * (1.0 + st.variMu * std::max(0.0, o) / 10.0));
}
// feedback computer: on the output level, slope (R - 1)
double fbGain(const PressParams& p, const StyleTuning& st, double Lout) noexcept {
    const double W = std::max(p.kneeDb, st.kneeMinDb), T = p.thresholdDb, Rg = std::max(0.0, p.rangeDb);
    const double R = std::min(effRatio(p, st), 50.0), o = Lout - st.detOffsetDb - T;
    return std::max(-Rg, -(R - 1.0) * kneeFn(o, W) * (1.0 + st.variMu * std::max(0.0, o) / 10.0));
}
}

// styles that lock Ratio / Knee (StyleTuning::fixedRatio) ignore the user's values
PressParams withStyleLocks(const PressParams& p) noexcept {
    PressParams q = p;
    const auto& st = styleOf(p);
    if (st.fixedRatio > 0) { q.ratio = st.fixedRatio; q.kneeDb = 0.0; }
    return q;
}
double staticGain(const PressParams& pIn, double L) noexcept {
    const PressParams p = withStyleLocks(pIn);
    const auto& st = styleOf(p);
    if (st.upward) return ffGain(p, st, L) + kUpwardOutDb;   // upward styles: includes the fixed output offset
    if (!st.feedback) return ffGain(p, st, L);
    // equilibrium g = fbGain(L + g): g in [-range, 0], fbGain(L + g) - g is decreasing in g -> bisection
    double lo = -std::max(0.0, p.rangeDb) - 1e-9, hi = 0.0;
    for (int i = 0; i < 80; ++i) { const double m = 0.5 * (lo + hi); if (fbGain(p, st, L + m) - m > 0) lo = m; else hi = m; }
    return 0.5 * (lo + hi);
}

// ------------------------------------------------------------------ side-chain EQ
void ScEq::prepare(double sampleRate) {
    fs = sampleRate;
    for (auto& b : eq) for (auto& e : b) e.prepare(fs, fs);
    reset();
}
void ScEq::reset() noexcept {
    for (auto& b : eq) for (auto& e : b) e.reset();
    for (auto& a : ap) { a.s1[0] = a.s1[1] = a.s2[0] = a.s2[1] = 0; }
}
void ScEq::set(const std::array<ScBand, kScBands>& bands) noexcept {
    cur = bands; any = false;
    for (int b = 0; b < kScBands; ++b) {
        const auto& s = bands[size_t(b)];
        peq::BandParams a = peq::BandParams::off(), z = peq::BandParams::off();
        if (s.enabled) {
            any = true;
            a.enabled = true; a.freq = s.freq; a.gainDb = s.gainDb; a.q = s.q; a.slopeDbPerOct = s.slope; a.placement = s.placement;
            switch (s.type) {
            case ScType::BrickLow: case ScType::BrickHigh:
                a.type = s.type == ScType::BrickLow ? peq::BandType::LowCut : peq::BandType::HighCut; a.slopeDbPerOct = 96; a.q = 0.7071;
                z = a; break;
            case ScType::AllPass: a.enabled = false; break;
            default: a.type = peq::BandType(int(s.type)); break;
            }
        }
        eq[b][0].setTarget(a); eq[b][1].setTarget(z);
        const double g = std::tan(kPi * std::clamp(s.freq, 10.0, 0.45 * fs) / fs);
        ap[b].g = g; ap[b].k = 1.0 / std::max(0.05, s.q);
    }
}
void ScEq::process(double* L, double* R, int n, bool stereo) noexcept {
    for (int s = 0; s < n; s += peq::kSubBlock) {
        const int m = std::min(peq::kSubBlock, n - s);
        for (int b = 0; b < kScBands; ++b) {
            eq[b][0].process(L + s, R + s, m, stereo); eq[b][1].process(L + s, R + s, m, stereo);
            const auto& sb = cur[size_t(b)];
            if (!(sb.enabled && sb.type == ScType::AllPass)) continue;
            auto& A = ap[b];
            const double a1 = 1.0 / (1.0 + A.g * (A.g + A.k)), a2 = A.g * a1, a3 = A.g * a2;
            auto run = [&](double x, int c) {
                const double v3 = x - A.s2[c], v1 = a1 * A.s1[c] + a2 * v3, v2 = A.s2[c] + a2 * A.s1[c] + a3 * v3;
                A.s1[c] = 2 * v1 - A.s1[c]; A.s2[c] = 2 * v2 - A.s2[c]; return x - 2.0 * A.k * v1; };
            for (int j = s; j < s + m; ++j) {
                if (!stereo) { L[j] = run(L[j], 0); continue; }
                if (sb.placement == peq::StereoPlacement::Mid || sb.placement == peq::StereoPlacement::Side) {
                    double M = 0.5 * (L[j] + R[j]), S = 0.5 * (L[j] - R[j]);
                    (sb.placement == peq::StereoPlacement::Mid ? M : S) = run(sb.placement == peq::StereoPlacement::Mid ? M : S, 0);
                    L[j] = M + S; R[j] = M - S;
                } else { L[j] = run(L[j], 0); R[j] = run(R[j], 1); }
            }
        }
    }
}

// ------------------------------------------------------------------ LR4
void Lr4::set(double fc, double fs) noexcept { g = std::tan(kPi * std::clamp(fc, 10.0, 0.45 * fs) / fs); }
double Lr4::run(int idx, double x, int mode) noexcept {
    double& i1 = s[idx][0]; double& i2 = s[idx][1];
    const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = x - i2, v1 = a1 * i1 + a2 * v3, v2 = i2 + a2 * i1 + a3 * v3;
    i1 = 2 * v1 - i1; i2 = 2 * v2 - i2;
    return mode == 0 ? v2 : mode == 1 ? x - k * v1 - v2 : x - 2.0 * k * v1;
}

// ------------------------------------------------------------------ engine
void PressEngine::prepare(double sampleRate, int, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, kMaxCh);
    scEq.prepare(fs);
    const int maxLa = int(std::ceil(0.0201 * fs)) + 4;
    const int maxF = 1 << peq::Oversampler::kMaxLog2;
    for (int c = 0; c < 2; ++c) {
        gDelay[c].assign(size_t(maxLa), 0.0); aDelay[c].assign(size_t(maxLa), 0.0);
        osA[c].setup(fs, kChunk); osG[c].setup(fs, kChunk);
        bufA[c].assign(kChunk, 0.0); bufG[c].assign(kChunk, 0.0);
        upA[c].assign(size_t(kChunk * maxF), 0.0); upG[c].assign(size_t(kChunk * maxF), 0.0); padBuf[c].assign(size_t(maxF + 1), 0.0);
    }
    for (int k = 0; k <= peq::Oversampler::kMaxLog2; ++k) { osA[0].setFactorLog2(k); osLatTable[k] = osA[0].latencyOs(); }
    const int maxLat = maxLa + osLatTable[peq::Oversampler::kMaxLog2] / maxF + 64;
    for (auto& d : dryDelay) d.assign(size_t(maxLat), 0.0);
    loudness.prepare(fs, nch);
    histLen = std::max(1, int(fs / 100));
    activeOs = std::clamp(pending.oversamplingLog2, 0, 5);
    for (int c = 0; c < 2; ++c) { osA[c].setFactorLog2(activeOs); osG[c].setFactorLog2(activeOs); }
    first = true;
    reset();
}

void PressEngine::reset() noexcept {
    for (auto& d : det) d = Det{};
    for (int c = 0; c < 2; ++c) {
        std::fill(gDelay[c].begin(), gDelay[c].end(), 0.0); std::fill(aDelay[c].begin(), aDelay[c].end(), 0.0);
        std::fill(dryDelay[c].begin(), dryDelay[c].end(), 0.0); std::fill(padBuf[c].begin(), padBuf[c].end(), 0.0);
        osA[c].reset(); osG[c].reset(); emphS[c] = deemphS[c] = dcX[c] = dcY[c] = 0;
        ttm[c].aLo.reset(); ttm[c].aHi.reset(); ttm[c].dLo.reset(); ttm[c].dHi.reset();
        for (int b = 0; b < 3; ++b) ttm[c].pk[b] = ttm[c].ms[b] = ttm[c].g[b] = 0;
    }
    gPos = aPos = dPos = padPos = 0; scEq.reset();
}

int PressEngine::latencyFor(const PressParams& p) const noexcept {
    const int k = std::clamp(p.oversamplingLog2, 0, 5), f = 1 << k;
    const int la = int(std::lround(std::clamp(p.lookaheadMaxMs, 0.0, 20.0) * 1e-3 * fs));
    return la + (osLatTable[k] + f - 1) / f;   // resampler delay padded up to whole host samples
}

void PressEngine::process(float* const* ch, int numCh, int n, const float* const* sc, int scCh) noexcept { processT(ch, numCh, n, sc, scCh); }
void PressEngine::process(double* const* ch, int numCh, int n, const double* const* sc, int scCh) noexcept { processT(ch, numCh, n, sc, scCh); }

template <typename T>
void PressEngine::processT(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept {
    for (int s = 0; s < n; s += kChunk) {
        const int m = std::min(kChunk, n - s);
        T* p[2] = { io[0] + s, numCh > 1 ? io[1] + s : nullptr };
        const T* q[2] = { sc ? sc[0] + s : nullptr, sc && scCh > 1 ? sc[1] + s : nullptr };
        chunk(p, numCh, m, sc ? q : nullptr, scCh);
    }
}

double PressEngine::curve(double u) const noexcept {
    const auto& ct = kCharacters[int(cur.character)];
    if (cur.character == Character::Tube) {   // (1 - e^{-k u}) / k, -> u for k -> 0
        const double k = u >= 0 ? ct.curvePos : -ct.curveNeg;
        return std::abs(k) < 1e-9 ? u : -std::expm1(-k * u) / k;
    }
    if (cur.character == Character::Diode) { const double h = ct.hardness; return (u + ct.bias * u * u) / std::pow(1.0 + std::pow(std::abs(u), h), 1.0 / h); }
    const double h = ct.hardness, b = ct.bias, tb = std::tanh(h * b);
    return (std::tanh(h * (u + b)) - tb) / (h * (1.0 - tb * tb));
}

double PressEngine::saturate(double x, int c) noexcept {
    const auto& ct = kCharacters[int(cur.character)];
    const double d = dbToLin(std::clamp(cur.driveDb, 0.0, 24.0) * ct.driveScale);
    const double R = fs * (1 << activeOs);
    double u = d * x;
    if (ct.preEmphDb > 0) {   // one-pole high shelf pre-emphasis
        const double a = 1.0 - std::exp(-2.0 * kPi * ct.preEmphHz / R);
        emphS[c] += a * (u - emphS[c]); u = emphS[c] + dbToLin(ct.preEmphDb) * (u - emphS[c]);
    }
    double y = curve(u);
    if (ct.preEmphDb > 0) {   // partial de-emphasis (net HF lift = pre + de)
        const double a = 1.0 - std::exp(-2.0 * kPi * ct.preEmphHz / R);
        deemphS[c] += a * (y - deemphS[c]); y = deemphS[c] + dbToLin(ct.deEmphDb - ct.preEmphDb) * (y - deemphS[c]);
    }
    // DC blocker (asymmetric curves)
    const double rdc = 1.0 - 2.0 * kPi * 5.0 / R, o = y - dcX[c] + rdc * dcY[c]; dcX[c] = y; dcY[c] = o;
    return o / d;
}

template <typename T>
void PressEngine::chunk(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept {
    cur = withStyleLocks(pending);
    const auto& st = styleOf(cur);
    const bool stereo = numCh >= 2 && nch >= 2;
    const double sC = 1.0 - std::exp(-1.0 / (kParamSmoothMs * 1e-3 * fs));
    if (first) { mixS = cur.mix; outS = dbToLin(cur.outDb); bypassMix = cur.bypass ? 1 : 0; first = false; }
    // oversampling factor change: fade out, swap, fade in
    const int wantOs = std::clamp(cur.oversamplingLog2, 0, 5);
    if (wantOs != activeOs && osGate <= 0.0) {
        activeOs = wantOs;
        for (int c = 0; c < 2; ++c) { osA[c].setFactorLog2(activeOs); osG[c].setFactorLog2(activeOs); std::fill(padBuf[c].begin(), padBuf[c].end(), 0.0); }
    }
    const int f = 1 << activeOs, osLat = osLatTable[activeOs], pad = (f - osLat % f) % f;
    const int laMax = int(std::lround(std::clamp(cur.lookaheadMaxMs, 0.0, 20.0) * 1e-3 * fs));
    const int la = std::min(laMax, int(std::lround(std::clamp(cur.lookaheadMs, 0.0, 20.0) * 1e-3 * fs)));
    const int latency = laMax + (osLat + pad) / f;
    scEq.set(cur.sc);
    const bool scOn = cur.sidechain && sc != nullptr && scCh > 0;

    // 1) detector signal: side chain or input, side-chain EQ
    double dL[kChunk], dR[kChunk];
    for (int i = 0; i < n; ++i) {
        if (scOn) { dL[i] = double(sc[0][i]); dR[i] = double(sc[scCh > 1 ? 1 : 0][i]); }
        else { dL[i] = double(io[0][i]); dR[i] = stereo ? double(io[1][i]) : dL[i]; }
    }
    if (scEq.active()) scEq.process(dL, dR, n, stereo);
    // character in front of the compressor: the detector hears the saturated signal (static curve, no emphasis / DC)
    if (cur.character != Character::Off && !cur.charPost && !scOn && kCharDetect) {
        const double dr = dbToLin(std::clamp(cur.driveDb, 0.0, 24.0) * kCharacters[int(cur.character)].driveScale);
        for (int i = 0; i < n; ++i) { dL[i] = curve(dr * dL[i]) / dr; dR[i] = curve(dr * dR[i]) / dr; }
    }

    // 2) gain computer + ballistics per detection channel, mapped onto the audio channels (L/R or M/S domain)
    const auto sm = stereo ? cur.stereo : StereoMode::Stereo;
    const bool msDomain = sm != StereoMode::Stereo;
    const int nDet = (sm == StereoMode::Stereo && stereo) || sm == StereoMode::MidSide ? 2 : 1;
    const double rmsC = 1.0 - std::exp(-1.0 / (st.rmsMs * 1e-3 * fs)), pkD = std::exp(-1.0 / (st.peakDecayMs * 1e-3 * fs));
    const double slowC = 1.0 - std::exp(-1.0 / (0.05 * fs)), slowD = std::exp(-1.0 / (0.25 * fs)), crestC = 1.0 / (1.0 + 0.2 * fs);
    const double actC = 1.0 / (1.0 + st.activityMs * 1e-3 * fs);
    const double holdEff = cur.holdMs > 0 ? kHoldScale * 50.0 * std::pow(cur.holdMs / 50.0, kHoldExp) : 0.0;
    const int holdN = int(std::lround(std::clamp(holdEff, 0.0, 1000.0) * 1e-3 * fs));
    const double atkMs = 10.0 * std::pow(std::max(cur.attackMs, 0.0) / 10.0, kAttackExp);
    const double relExp = kStyleReleaseExp[std::clamp(cur.style, 0, kNumStyles - 1)] > 0 ? kStyleReleaseExp[std::clamp(cur.style, 0, kNumStyles - 1)] : kReleaseExp;
    const double relMs = 150.0 * std::pow(std::max(cur.releaseMs, 1.0) / 150.0, relExp);
    const double makeup = cur.makeupDb + (st.upward ? kUpwardOutDb : 0.0) + (cur.autoGain ? -kAutoGainFraction * staticGain(cur, 0.0) : 0.0);
    const double grDisplayMax = 0.0; (void)grDisplayMax;
    double grMin[2] = {0, 0}, scPk = 0, inPk = 0;
    for (int i = 0; i < n; ++i) {
        double d[2];
        const double M = 0.5 * (dL[i] + dR[i]), S = 0.5 * (dL[i] - dR[i]);
        switch (sm) {
        case StereoMode::Stereo: d[0] = dL[i]; d[1] = dR[i]; break;
        case StereoMode::MidSide: d[0] = M; d[1] = S; break;
        case StereoMode::MidOnly: case StereoMode::MidToSide: d[0] = M; d[1] = 0; break;
        case StereoMode::SideOnly: case StereoMode::SideToMid: d[0] = S; d[1] = 0; break;
        }
        double t[2] = {0, 0}, Lv[2] = {-200, -200};
        for (int c = 0; c < nDet; ++c) {
            auto& D = det[c];
            const double a = std::abs(d[c]);
            scPk = std::max(scPk, a);
            D.pk = a > D.pk ? a : D.pk * pkD;
            D.ms += rmsC * (d[c] * d[c] - D.ms);
            D.pkS = a > D.pkS ? a : D.pkS * slowD; D.msS += slowC * (d[c] * d[c] - D.msS);
            const double lev = st.peakWeight * D.pk + (1.0 - st.peakWeight) * std::sqrt(2.0 * D.ms);
            Lv[c] = linToDb(lev);
            t[c] = st.feedback ? fbGain(cur, st, Lv[c] + D.g) : ffGain(cur, st, Lv[c]);
            // program crest factor for auto release: learned while compressing (target gain below -1 dB), held otherwise
            if (t[c] < -1.0) D.crest += crestC * ((linToDb(D.pkS / (std::sqrt(D.msS) + 1e-12)) - 3.0103) - D.crest);
        }
        if (nDet == 2) { const double mn = std::min(t[0], t[1]); for (int c = 0; c < 2; ++c) t[c] += cur.link * (mn - t[c]); }
        double gD[2];
        for (int c = 0; c < nDet; ++c) {
            auto& D = det[c];
            if (t[c] < D.g) {   // attack: gain moving down
                const double atk = atkMs * st.attackScale / (1.0 + st.optoAttack * (D.g - t[c]) / 6.0);
                D.g += (atk <= 0 ? 1.0 : 1.0 / (1.0 + atk * 1e-3 * fs)) * (t[c] - D.g);
                D.hold = holdN;
            } else if (D.hold > 0) {
                --D.hold;
            } else {            // release: program dependent
                double rel = relMs * st.releaseScale * (1.0 + st.optoDepth * std::abs(D.g) / 10.0);
                if (cur.autoRelease) {
                    const double u = std::clamp((D.crest - kAutoCrestLo) / (kAutoCrestHi - kAutoCrestLo), 0.0, 1.0);   // crest 0 dB = sine
                    rel *= kAutoSlow + u * (kAutoFast - kAutoSlow);
                }
                rel *= 1.0 + st.relSlowMax * D.activity * (st.relSlowMult - 1.0);
                if (st.relLinear) D.g = std::min(t[c], D.g + 10.0 / (std::max(rel, 1.0) * 1e-3 * fs));   // 10 dB per release time
                else D.g += (1.0 / (1.0 + rel * 1e-3 * fs)) * (t[c] - D.g);
            }
            D.activity += actC * ((std::abs(D.g) > 1.0 ? 1.0 : 0.0) - D.activity);
            gD[c] = D.g;
            if (st.dualWeight > 0) {   // parallel slow branch: holds a floor under the fast release
                const double tc = t[c] < D.gs ? st.dualAtkMs : st.dualRelMs * relMs / 150.0;
                D.gs += (1.0 / (1.0 + std::max(tc, 0.1) * 1e-3 * fs)) * (t[c] - D.gs);
                gD[c] = std::min(D.g, st.dualWeight * D.gs);
            }
        }
        if (nDet == 1) gD[1] = 0;
        // TTM: per band downward + upward compression (detector split by the same LR4 crossovers)
        double tb[2][3] = {{0, 0, 0}, {0, 0, 0}};
        if (st.multiband) {
            const double W = std::max(cur.kneeDb, st.kneeMinDb), Thr = cur.thresholdDb, R = cur.ratio >= 99.9 ? 1e9 : std::max(1.0, cur.ratio);
            const double upCap = std::min(std::max(0.0, cur.rangeDb), 24.0);
            for (int c = 0; c < nDet; ++c) {
                auto& Tm = ttm[c];
                Tm.dLo.set(kTtmLowHz, fs); Tm.dHi.set(kTtmHighHz, fs);
                const double lo = Tm.dLo.lp(d[c]), rest = Tm.dLo.hp(d[c]);
                const double band[3] = { lo, Tm.dHi.lp(rest), Tm.dHi.hp(rest) };
                for (int b = 0; b < 3; ++b) {
                    const double a = std::abs(band[b]);
                    Tm.pk[b] = a > Tm.pk[b] ? a : Tm.pk[b] * pkD; Tm.ms[b] += rmsC * (band[b] * band[b] - Tm.ms[b]);
                    const double L = linToDb(st.peakWeight * Tm.pk[b] + (1.0 - st.peakWeight) * std::sqrt(2.0 * Tm.ms[b]));
                    const double down = std::max(-std::max(0.0, cur.rangeDb), -(1.0 - 1.0 / R) * kneeFn(L - Thr, W));
                    const double up = std::min(upCap, (1.0 - 1.0 / kTtmUpRatio) * kneeFn(Thr + kTtmUpOffsetDb - L, W));
                    tb[c][b] = down + up;
                }
            }
            if (nDet == 2) for (int b = 0; b < 3; ++b) { const double mn = std::min(tb[0][b], tb[1][b]); for (int c = 0; c < 2; ++c) tb[c][b] += cur.link * (mn - tb[c][b]); }
            const double bandScale[3] = { 2.0, 1.0, 0.5 };
            for (int c = 0; c < nDet; ++c)
                for (int b = 0; b < 3; ++b) {
                    double& gb = ttm[c].g[b];
                    const double atk = atkMs * st.attackScale * bandScale[b], rel = relMs * st.releaseScale * bandScale[b];
                    gb += (tb[c][b] < gb ? (atk <= 0 ? 1.0 : 1.0 / (1.0 + atk * 1e-3 * fs)) : 1.0 / (1.0 + rel * 1e-3 * fs)) * (tb[c][b] - gb);
                }
            gD[0] = std::min({ttm[0].g[0], ttm[0].g[1], ttm[0].g[2]}); gD[1] = nDet == 2 ? std::min({ttm[1].g[0], ttm[1].g[1], ttm[1].g[2]}) : 0.0;
        }
        double gA[2] = {0, 0};
        switch (sm) {
        case StereoMode::Stereo: gA[0] = gD[0]; gA[1] = stereo ? gD[1] : gD[0]; break;
        case StereoMode::MidSide: gA[0] = gD[0]; gA[1] = gD[1]; break;
        case StereoMode::MidOnly: case StereoMode::SideToMid: gA[0] = gD[0]; break;
        case StereoMode::SideOnly: case StereoMode::MidToSide: gA[1] = gD[0]; break;
        }
        if (i == n - 1) { dotLevelDb.store(float(Lv[0])); dotGainDb.store(float(gD[0])); programCrestDb.store(float(det[0].crest)); }
        // audio: lookahead delay (in the processing domain); gain: delayed by (laMax - la)
        const double x0 = double(io[0][i]), x1 = stereo ? double(io[1][i]) : x0;
        inPk = std::max({inPk, std::abs(x0), std::abs(x1)});
        const double a0 = msDomain ? 0.5 * (x0 + x1) : x0, a1 = msDomain ? 0.5 * (x0 - x1) : x1;
        const int aLen = int(aDelay[0].size());
        aDelay[0][size_t(aPos)] = a0; aDelay[1][size_t(aPos)] = a1;
        const int ar = (aPos - laMax + aLen) % aLen;
        bufA[0][size_t(i)] = aDelay[0][size_t(ar)]; bufA[1][size_t(i)] = aDelay[1][size_t(ar)];
        if (st.multiband) {   // TTM: split the (lookahead-delayed) audio and apply the band gains here; the gain stream only carries makeup
            for (int c = 0; c < (stereo ? 2 : 1); ++c) {
                auto& Tm = ttm[c]; const auto& G = ttm[nDet == 2 ? c : 0].g;
                Tm.aLo.set(kTtmLowHz, fs); Tm.aHi.set(kTtmHighHz, fs);
                const double x = bufA[c][size_t(i)], lo = Tm.aLo.lp(x), rest = Tm.aLo.hp(x);
                const double mid = Tm.aHi.lp(rest), hi = Tm.aHi.hp(rest), loA = Tm.aHi.ap(lo);
                bufA[c][size_t(i)] = loA * dbToLin(G[0]) + mid * dbToLin(G[1]) + hi * dbToLin(G[2]);
            }
            gA[0] = gA[1] = 0;
        }
        aPos = (aPos + 1) % aLen;
        // drift (character): slow smoothed random walk of the gain
        double drift = 0;
        if (cur.character != Character::Off) {
            const auto& ct = kCharacters[int(cur.character)];
            if ((i & 63) == 0) { rng = rng * 1664525u + 1013904223u; driftV = (double(rng >> 8) / 16777216.0) * 2 - 1; }
            const double dc = 1.0 - std::exp(-2.0 * kPi * ct.driftHz / fs);
            driftA += dc * (driftV - driftA); driftB += dc * (driftA - driftB);
            drift = ct.driftDb * driftB;
        }
        const int gLen = int(gDelay[0].size());
        for (int c = 0; c < 2; ++c) {
            gDelay[c][size_t(gPos)] = gA[c];
            const double gd = gDelay[c][size_t((gPos - (laMax - la) + gLen) % gLen)];
            grMin[c] = std::min(grMin[c], gd);
            bufG[c][size_t(i)] = dbToLin(gd + makeup + drift);
        }
        gPos = (gPos + 1) % gLen;
    }
    // 3) apply at the oversampled rate: character (pre), VCA (+ gain-path saturation), character (post)
    const bool chOn = cur.character != Character::Off;
    for (int c = 0; c < 2; ++c) {
        if (c == 1 && !stereo) break;
        osA[c].up(bufA[c].data(), upA[c].data(), n); osG[c].up(bufG[c].data(), upG[c].data(), n);
        const int padLen = int(padBuf[c].size());
        for (int i = 0; i < n * f; ++i) {
            double x = upA[c][size_t(i)];
            if (chOn && !cur.charPost) x = saturate(x, c);
            const double g = upG[c][size_t(i)];
            double y = x * g;
            if (st.gainSat > 0 && g < 1.0) {
                const double a = st.gainSat * std::min(1.0, -linToDb(g) / 20.0);
                y = (1.0 - a) * y + a * std::tanh(1.5 * y) / 1.5;
            }
            if (chOn && cur.charPost) y = saturate(y, c);
            if (pad > 0) { padBuf[c][size_t((padPos + i) % padLen)] = y; y = padBuf[c][size_t((padPos + i - pad + 2 * padLen) % padLen)]; }
            upA[c][size_t(i)] = y;
        }
        osA[c].down(upA[c].data(), bufA[c].data(), n);
    }
    padPos = (padPos + n * f) % int(padBuf[0].size());
    // 4) back to L/R, dry/wet, output, bypass, meters
    const double gateStep = 1.0 / (0.01 * fs);
    double outPk = 0;
    const int dLen = int(dryDelay[0].size());
    for (int i = 0; i < n; ++i) {
        double y0 = bufA[0][size_t(i)], y1 = stereo ? bufA[1][size_t(i)] : y0;
        if (msDomain && stereo) { const double M = y0, S = y1; y0 = M + S; y1 = M - S; }
        const double x0 = double(io[0][i]), x1 = stereo ? double(io[1][i]) : x0;
        dryDelay[0][size_t(dPos)] = x0; dryDelay[1][size_t(dPos)] = x1;
        const int dr = (dPos - latency + dLen) % dLen;
        const double r0 = dryDelay[0][size_t(dr)], r1 = dryDelay[1][size_t(dr)];
        dPos = (dPos + 1) % dLen;
        mixS += sC * (std::clamp(cur.mix, 0.0, 1.0) - mixS); outS += sC * (dbToLin(cur.outDb) - outS);
        osGate = std::clamp(osGate + (wantOs == activeOs ? gateStep : -gateStep), 0.0, 1.0);
        bypassMix += std::clamp((cur.bypass ? 1.0 : 0.0) - bypassMix, -2 * gateStep, 2 * gateStep);
        y0 = (r0 + mixS * (y0 - r0)) * outS * osGate; y1 = (r1 + mixS * (y1 - r1)) * outS * osGate;
        if (cur.scListen) { y0 = dL[i]; y1 = dR[i]; }
        y0 = (1 - bypassMix) * y0 + bypassMix * r0; y1 = (1 - bypassMix) * y1 + bypassMix * r1;
        io[0][i] = T(y0); if (stereo) io[1][i] = T(y1);
        outPk = std::max({outPk, std::abs(y0), std::abs(y1)});
        if (++histCount >= histLen) {
            const int w = histWrite.load(std::memory_order_relaxed);
            hist[size_t(w % kHist)] = { float(histIn), float(histOut), float(histGr) };
            histWrite.store(w + 1, std::memory_order_release); histCount = 0; histIn = histOut = -120; histGr = 0;
        }
    }
    const double grNow = std::min(grMin[0], grMin[1]);
    histIn = std::max(histIn, linToDb(inPk)); histOut = std::max(histOut, linToDb(outPk)); histGr = std::min(histGr, grNow);
    inPeakDb.store(float(linToDb(inPk))); outPeakDb.store(float(linToDb(outPk))); scPeakDb.store(float(linToDb(scPk)));
    grDb.store(float(grNow)); grChDb[0].store(float(grMin[0])); grChDb[1].store(float(grMin[1]));
    loudness.processAny(io, stereo ? 2 : 1, n);
}
template void PressEngine::processT<float>(float* const*, int, int, const float* const*, int) noexcept;
template void PressEngine::processT<double>(double* const*, int, int, const double* const*, int) noexcept;
} // namespace press
