#include "CeilingEngine.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace ceiling {
namespace {
inline double dbToLin(double d) { return std::exp(d * 0.11512925464970229); }
inline double linToDb(double v) { return 20.0 * std::log10(std::max(v, 1e-12)); }
// noise-shaping error filters (error feedback, NTF = 1 - sum h_k z^-(k+1))
constexpr double kShapeModerate[3] = { 1.623, -0.982, 0.109 };   // 3-tap E-weighted (Wannamaker)
constexpr double kShapeStrong[9] = { 2.412, -3.370, 3.937, -4.174, 3.353, -2.205, 1.281, -0.569, 0.0847 };   // 9-tap F-weighted
inline uint32_t xorshift(uint32_t& s) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
}

// ------------------------------------------------------------------ Brickwall
void Brickwall::Box::reset(int n) noexcept { len = std::max(1, n); pos = 0; std::fill(buf.begin(), buf.begin() + len, 1.0); sum = len; }
double Brickwall::Box::push(double v) noexcept {
    sum += v - buf[size_t(pos)]; buf[size_t(pos)] = v;
    if (++pos >= len) { pos = 0; sum = 0; for (int i = 0; i < len; ++i) sum += buf[size_t(i)]; }   // no drift
    return sum / len;
}
void Brickwall::prepare(int maxWindow) {
    cap = maxWindow + 2; dv.assign(size_t(cap), 1.0); di.assign(size_t(cap), 0);
    b1.buf.assign(size_t(maxWindow + 2), 1.0); b2.buf.assign(size_t(maxWindow + 2), 1.0);
    configure(0, 0);
}
void Brickwall::configure(int lookahead, int extension) noexcept {
    L = std::max(0, lookahead); ext = std::max(0, extension);
    head = tail = 0; t = 0;
    b1.reset((L + 2) / 2); b2.reset(L + 2 - (L + 2) / 2);
}
double Brickwall::push(double r) noexcept {
    const long long W = L + 1 + ext;
    while (tail != head) { const int bk = (tail - 1 + cap) % cap; if (dv[size_t(bk)] >= r) tail = bk; else break; }
    dv[size_t(tail)] = r; di[size_t(tail)] = t; tail = (tail + 1) % cap;
    while (di[size_t(head)] <= t - W) head = (head + 1) % cap;
    ++t;
    return b2.push(b1.push(dv[size_t(head)]));
}

// ------------------------------------------------------------------ FIR low-pass
void FirLowpass::design(double fs, double passHz, double stopHz, double attenDb) {
    const double dw = 2.0 * std::numbers::pi * (stopHz - passHz) / fs, fc = 0.5 * (passHz + stopHz) / fs;
    int N = int(std::ceil((attenDb - 7.95) / (2.285 * dw))) + 1; if (N % 2 == 0) ++N;
    const double beta = 0.1102 * (attenDb - 8.7), c = (N - 1) / 2.0;
    auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 60; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
    h.assign(size_t(N), 0.0); double sum = 0;
    for (int i = 0; i < N; ++i) {
        const double m = i - c, r = m / c;
        const double s = m == 0 ? 2 * fc : std::sin(2 * std::numbers::pi * fc * m) / (std::numbers::pi * m);
        h[size_t(i)] = s * i0(beta * std::sqrt(std::max(0.0, 1 - r * r))) / i0(beta); sum += h[size_t(i)];
    }
    for (auto& v : h) v /= sum;
    hist.assign(size_t(2 * N), 0.0); pos = 0;
}
double FirLowpass::process(double x) noexcept {
    const int N = int(h.size());
    pos = (pos == 0 ? N : pos) - 1;
    hist[size_t(pos)] = hist[size_t(pos + N)] = x;
    const double* xs = hist.data() + pos; double a = 0;
    for (int k = 0; k < N; ++k) a += h[size_t(k)] * xs[k];
    return a;
}

// ------------------------------------------------------------------ engine
void CeilingEngine::prepare(double sampleRate, int, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, kMaxCh);
    const int maxF = 1 << peq::Oversampler::kMaxLog2;
    for (int c = 0; c < kMaxCh; ++c) {
        os[c].setup(fs, kChunk);
        inB[c].assign(size_t(kChunk), 0.0); outB[c].assign(size_t(kChunk), 0.0); osB[c].assign(size_t(kChunk * maxF), 0.0);
    }
    for (int k = 0; k <= peq::Oversampler::kMaxLog2; ++k) { os[0].setFactorLog2(k); osLatTable[k] = os[0].latencyOs(); }
    const int maxLw = int(std::ceil(5.2e-3 * fs * maxF)) + 2 * maxF + 64;
    const int maxSafety = int(std::ceil(kSafetyLookaheadMs * 1e-3 * fs)) + 64;
    const int maxLat = int(std::ceil(5.2e-3 * fs)) + (osLatTable[peq::Oversampler::kMaxLog2] / maxF) + maxSafety + 512;
    for (int c = 0; c < kMaxCh; ++c) {
        wall[c].prepare(maxLw); aDelay[c].prepare(maxLw + 16);
        sDelay[c].prepare(maxSafety); dryDelay[c].prepare(maxLat); rawDelay[c].prepare(maxLat);
    }
    sWall.prepare(maxSafety);
    for (auto& l : tpLp) l.design(fs, std::min(kTpLowpassPassHz, kTpLowpassPassRel * fs), kTpLowpassStopRel * fs, kTpLowpassAttenDb);
    loudness.prepare(fs, nch);
    histLen = std::max(1, int(fs / 100.0));
    first = true; layValid = false;
    reset();
}

void CeilingEngine::reset() noexcept {
    for (int c = 0; c < kMaxCh; ++c) {
        os[c].reset(); tpDet[c].reset(); tpOut[c].reset(); aDelay[c].reset(); sDelay[c].reset(); dryDelay[c].reset(); rawDelay[c].reset();
        slow[c] = fast[c] = 0; fastHold[c] = 0; shFast[c] = shSlow[c] = shG[c] = sus[c] = 0; dcState[c] = dcPrevIn[c] = 0;
        for (auto& e : ditherErr[c]) e = 0;
    }
    activity = 0; layValid = false;
}

CeilingEngine::Layout CeilingEngine::layoutFor(const CeilingParams& p) const noexcept {
    Layout l;
    const int k = std::clamp(p.oversamplingLog2, 0, peq::Oversampler::kMaxLog2);
    l.f = 1 << k; l.osLat = osLatTable[k];
    const auto& st = kStyles[std::clamp(p.style, 0, kNumStyles - 1)];
    const double la = std::clamp(std::max(p.lookaheadMs, st.minLookaheadMs), 0.0, 5.0);
    const int lw0 = int(std::lround(la * 1e-3 * fs * l.f));
    l.det = (p.truePeak && l.f < 4) ? peq::TruePeak4x::kDelay : 0;
    const int total = l.osLat + lw0 + l.det;
    l.lw = lw0 + (l.f - total % l.f) % l.f;   // makes the oversampled-path latency a whole number of host samples
    l.safety = int(std::lround(kSafetyLookaheadMs * 1e-3 * fs));
    l.safetyExt = p.truePeak ? peq::TruePeak4x::kTaps - 1 : 0;   // a sample influences the next 15 interpolation windows
    return l;
}

int CeilingEngine::latencyFor(const CeilingParams& p) const noexcept {
    const Layout l = layoutFor(p);
    return (l.osLat + l.lw + l.det) / l.f + l.safety + l.safetyExt + (p.truePeak ? tpLp[0].delay() : 0);
}

void CeilingEngine::configure(const Layout& l) noexcept {
    lay = l; layValid = true;
    for (int c = 0; c < kMaxCh; ++c) {
        os[c].setFactorLog2(int(std::lround(std::log2(l.f))));
        wall[c].configure(l.lw, 0); aDelay[c].reset(); tpDet[c].reset(); tpOut[c].reset(); sDelay[c].reset(); tpLp[c].reset();
        slow[c] = fast[c] = 0;
    }
    sWall.configure(l.safety, l.safetyExt);
}

void CeilingEngine::process(float* const* ch, int numCh, int n) noexcept { processT(ch, numCh, n); }
void CeilingEngine::process(double* const* ch, int numCh, int n) noexcept { processT(ch, numCh, n); }

template <typename T>
void CeilingEngine::processT(T* const* io, int numCh, int n) noexcept {
    if (loudnessReset.exchange(false)) loudness.reset();
    for (int s = 0; s < n; s += kChunk) {
        T* p[2] = { io[0] + s, numCh > 1 ? io[1] + s : nullptr };
        chunk(p, numCh, std::min(kChunk, n - s));
    }
}

template <typename T>
void CeilingEngine::chunk(T* const* io, int numCh, int n) noexcept {
    const CeilingParams want = pending;
    const Layout wl = layoutFor(want);
    const bool layoutChange = !layValid || wl.f != lay.f || wl.lw != lay.lw || wl.det != lay.det || wl.safetyExt != lay.safetyExt || wl.safety != lay.safety;
    const double gateStep = 1.0 / (0.01 * fs);
    if (layoutChange && (gate <= 0.0 || !layValid)) { configure(wl); cur = want; }
    if (!layoutChange) cur = want;
    else {   // keep running the old layout while fading out; adopt the non-structural parameters only
        const auto keepLa = cur.lookaheadMs; const auto keepOs = cur.oversamplingLog2; const auto keepTp = cur.truePeak; const auto keepSt = cur.style;
        cur = want; cur.lookaheadMs = keepLa; cur.oversamplingLog2 = keepOs; cur.truePeak = keepTp; cur.style = keepSt;
    }
    const bool fading = layoutChange || gate < 1.0;
    const int chs = std::min(numCh, nch), f = lay.f;
    const double R = fs * f;
    const auto& st = kStyles[std::clamp(cur.style, 0, kNumStyles - 1)];
    const double sC = 1.0 - std::exp(-1.0 / (kParamSmoothMs * 1e-3 * fs));
    if (first) { gainS = dbToLin(cur.gainDb); ceilS = dbToLin(cur.unityGain ? std::min(0.0, -cur.gainDb) : cur.ceilingDb); bypassMix = cur.bypass ? 1 : 0; first = false; }
    const double gainT = dbToLin(std::clamp(cur.gainDb, 0.0, 30.0));
    const double ceilT = dbToLin(std::clamp(cur.unityGain ? -cur.gainDb : cur.ceilingDb, -60.0, 0.0));
    const double dcR = 1.0 - 2.0 * std::numbers::pi * kDcCutHz / fs;
    const int latency = (lay.osLat + lay.lw + lay.det) / f + lay.safety + lay.safetyExt + (lay.safetyExt ? tpLp[0].delay() : 0);

    // 1) input gain, DC filter (host rate), remember the per-sample ceiling
    double ceilArr[kChunk];
    double inPk = 0;
    for (int i = 0; i < n; ++i) {
        gainS += sC * (gainT - gainS); ceilS += sC * (ceilT - ceilS); ceilArr[i] = ceilS;
        for (int c = 0; c < chs; ++c) {
            const double raw = double(io[c][i]);
            inPk = std::max(inPk, std::abs(raw));
            double x = raw * gainS;
            if (cur.dcFilter) { const double y = x - dcPrevIn[c] + dcR * dcState[c]; dcPrevIn[c] = x; dcState[c] = y; x = y; }
            inB[c][size_t(i)] = x;
        }
    }
    // 2) oversample
    for (int c = 0; c < chs; ++c) os[c].up(inB[c].data(), osB[c].data(), n);
    // 3) two-stage limiter at the oversampled rate
    const double aAtt = cur.attackMs * st.attackScale <= 0 ? 1.0 : 1.0 / (1.0 + cur.attackMs * st.attackScale * 1e-3 * R);
    const double actC = 1.0 / (1.0 + st.activityMs * 1e-3 * R);
    const double shF = 1.0 / (1.0 + 0.010 * R), shS = 1.0 / (1.0 + 0.080 * R), shGc = 1.0 / (1.0 + 0.001 * R);
    const double kneeLin = dbToLin(st.clipKneeDb), clipSpan = dbToLin(st.clipDb) - 1.0;
    const double susA = 1.0 / (1.0 + 0.005 * R), susR = 1.0 / (1.0 + 0.2 * R);
    const double lT = std::clamp(cur.linkTransient, 0.0, 1.0), lR = std::clamp(cur.linkRelease, 0.0, 1.0);
    double gMin = 1.0;
    for (int i = 0; i < n * f; ++i) {
        const double ceil = 1.0;   // the core limits at 0 dBFS; the output level scales afterwards (GR independent of it)
        double xs[2] = {0, 0}, t[2] = {0, 0};
        for (int c = 0; c < chs; ++c) {
            double x = osB[c][size_t(i)];
            if (st.shaperDb > 0) {   // transient emphasis: peak envelope vs. its slow average, 2 dB threshold, smoothed gain
                const double a = std::abs(x);
                shFast[c] = a > shFast[c] ? a : shFast[c] + shF * (a - shFast[c]);
                shSlow[c] += shS * (shFast[c] - shSlow[c]);
                const double ratio = shFast[c] / (shSlow[c] + 1e-12);
                const double boost = ratio > 1.2589 ? std::min(st.shaperDb, linToDb(ratio) - 2.0) : 0.0;
                shG[c] += shGc * (boost - shG[c]);
                if (shG[c] > 1e-6) x *= dbToLin(shG[c]);
            }
            if (st.clipDb > 0) {     // soft clipper for transients: whatever rises more than clipKneeDb above the sustained level
                const double a0 = std::abs(x);
                const double req = a0 > ceil ? linToDb(ceil / a0) : 0.0;   // requirement of the unclipped signal
                sus[c] += (req < sus[c] ? susA : susR) * (req - sus[c]);
                const double k = ceil * kneeLin * dbToLin(-sus[c]), m = k * clipSpan;
                if (a0 > k) x = std::copysign(k + m * std::tanh((a0 - k) / m), x);
            }
            xs[c] = x;
            const double pk = lay.det ? tpDet[c].push(x) : std::abs(x);
            t[c] = pk > ceil ? linToDb(ceil / pk) : 0.0;
        }
        const double tmin = chs > 1 ? std::min(t[0], t[1]) : t[0];
        activity += actC * ((tmin < -1.0 ? 1.0 : 0.0) - activity);
        const double aRel = 1.0 / (1.0 + cur.releaseMs * st.releaseScale * (1.0 + st.releaseAdapt * activity) * 1e-3 * R);
        const double aTr = 1.0 / (1.0 + st.transientMs * (1.0 + st.transientAdapt * activity) * 1e-3 * R);
        const int holdN = int(std::lround(st.holdMs * 1e-3 * R));
        for (int c = 0; c < chs; ++c) {
            const double tT = t[c] + lT * (tmin - t[c]), tR = t[c] + lR * (tmin - t[c]);
            const double target = tR * st.slowShare;
            slow[c] += (target < slow[c] ? aAtt : aRel) * (target - slow[c]);
            const double need = std::min(0.0, tT - slow[c]);
            if (need <= fast[c] + 0.1) { fast[c] = std::min(fast[c], need); fastHold[c] = holdN; }   // a peak within 0.1 dB refreshes the hold
            else if (fastHold[c] > 0) --fastHold[c];
            else fast[c] += aTr * (need - fast[c]);
            const double e = std::min(tT, slow[c] + fast[c]);
            const double g = wall[c].push(e < 0 ? dbToLin(e) : 1.0);
            gMin = std::min(gMin, g);
            osB[c][size_t(i)] = aDelay[c].process(xs[c], lay.lw + lay.det) * g;
        }
    }
    // 4) back to the host rate
    for (int c = 0; c < chs; ++c) os[c].down(osB[c].data(), outB[c].data(), n);
    // 5) final brickwall (sample peak or true peak), output options, dither, meters
    const double tpMargin = lay.safetyExt ? dbToLin(-kTruePeakMarginDb) : 1.0;
    const int sDel = lay.safety + lay.safetyExt;
    const double q = cur.ditherBits >= 8 ? std::pow(2.0, -(cur.ditherBits - 1)) : 0.0;
    const double* shape = cur.noiseShaping == 1 ? kShapeModerate : cur.noiseShaping == 2 ? kShapeStrong : nullptr;
    const int shapeN = cur.noiseShaping == 1 ? 3 : cur.noiseShaping == 2 ? 9 : 0;
    double outPk = 0, sMin = 1.0;
    for (int i = 0; i < n; ++i) {
        double r = 1.0;
        for (int c = 0; c < chs; ++c) {
            outB[c][size_t(i)] *= ceilArr[i];   // output level
            if (lay.safetyExt) outB[c][size_t(i)] = tpLp[c].process(outB[c][size_t(i)]);
            const double v = outB[c][size_t(i)];
            const double pk = lay.safetyExt ? tpOut[c].push(v) : std::abs(v);
            const double lim = ceilArr[i] * tpMargin;
            if (pk > lim) r = std::min(r, lim / pk);
        }
        const double g = sWall.push(r);
        sMin = std::min(sMin, g);
        const double bT = cur.bypass ? 1.0 : 0.0;
        bypassMix += std::clamp(bT - bypassMix, -gateStep * 2, gateStep * 2);
        gate = std::clamp(gate + (fading && layoutChange ? -gateStep : gateStep), 0.0, 1.0);
        for (int c = 0; c < chs; ++c) {
            double y = sDelay[c].process(outB[c][size_t(i)], sDel) * g;
            const double dry = dryDelay[c].process(inB[c][size_t(i)], latency) * ceilArr[i];
            const double raw = rawDelay[c].process(double(io[c][i]), latency);
            if (cur.audition) y = dry - y;
            y *= gate;
            y = (1 - bypassMix) * y + bypassMix * raw;
            if (q > 0 && bypassMix < 1.0) {   // TPDF dither with error-feedback noise shaping
                double v = y;
                for (int k = 0; k < shapeN; ++k) v -= shape[k] * ditherErr[c][k];
                const double d = ((xorshift(rng[c]) >> 8) * (1.0 / 16777216.0) - (xorshift(rng[c]) >> 8) * (1.0 / 16777216.0)) * q;
                const double out = std::round((v + d) / q) * q;
                for (int k = shapeN - 1; k > 0; --k) ditherErr[c][k] = ditherErr[c][k - 1];
                if (shapeN > 0) ditherErr[c][0] = out - v;
                y = out;
            }
            outPk = std::max(outPk, std::abs(y));
            io[c][i] = T(y);
        }
        if (++histCount >= histLen) {
            const int w = histWrite.load(std::memory_order_relaxed);
            hist[size_t(w % kHist)] = { hIn, hOut, hGr };
            histWrite.store(w + 1, std::memory_order_release);
            histCount = 0; hIn = -120; hOut = -120; hGr = 0;
        }
    }
    const float grNow = float(linToDb(gMin * sMin));
    hIn = std::max(hIn, float(linToDb(inPk))); hOut = std::max(hOut, float(linToDb(outPk))); hGr = std::min(hGr, grNow);
    inPeakDb.store(float(linToDb(inPk))); outPeakDb.store(float(linToDb(outPk))); grDb.store(grNow);
    grPeakHoldDb.store(std::min(grPeakHoldDb.load(), grNow));
    loudness.processAny(io, chs, n);
}
template void CeilingEngine::processT<float>(float* const*, int, int) noexcept;
template void CeilingEngine::processT<double>(double* const*, int, int) noexcept;
} // namespace ceiling
