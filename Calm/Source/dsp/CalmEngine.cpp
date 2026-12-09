#include "CalmEngine.h"
#include "CalmTuning.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace calm {
namespace { constexpr double kPi = std::numbers::pi; inline double dbToLin(double d) { return std::pow(10.0, d / 20.0); } }

int CalmEngine::fftSizeFor(double sr, int r) {
    int base = 1024 << std::clamp(r, 0, 2);
    if (sr > 70000) base *= 2;
    if (sr > 140000) base *= 2;
    return base;
}

void CalmEngine::prepare(double sampleRate, int, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2);
    maxN = fftSizeFor(fs, 2);
    ffts.clear();
    int maxOrder = 0; while ((1 << maxOrder) < maxN) ++maxOrder;
    for (int o = 0; o <= maxOrder; ++o) ffts.push_back(o >= 8 ? std::make_unique<peq::FFT>(o) : nullptr);
    for (int c = 0; c < kMaxCh; ++c) {
        inRing[c].assign(size_t(maxN), 0.0); scRing[c].assign(size_t(maxN), 0.0); outAcc[c].assign(size_t(maxN), 0.0);
        dryRing[c].assign(size_t(maxN + 1), 0.0);
        X[c].assign(size_t(maxN), {}); D[c].assign(size_t(maxN), {});
        pDb[c].assign(size_t(maxN / 2 + 1), 0.0); grSmooth[c].assign(size_t(maxN / 2 + 1), 0.0); pSmooth[c].assign(size_t(maxN / 2 + 1), 0.0);
    }
    for (auto* v : { &envDb, &excess, &weightDb, &grTarget, &tauA, &tauR, &tmp, &detailEff, &marginDb }) v->assign(size_t(maxN / 2 + 1), 0.0);
    prefix.assign(size_t(maxN / 2 + 2), 0.0);
    envLo.assign(size_t(maxN / 2 + 1), 0); envHi.assign(size_t(maxN / 2 + 1), 0);
    win.assign(size_t(maxN), 0.0);
    dispBin0.assign(kDisplayPoints, 0); dispBin1.assign(kDisplayPoints, 0);
    cep.assign(size_t(maxN), {}); acBuf.assign(size_t(maxN), {});
    staticDb.assign(size_t(maxN / 2 + 1), 0.0); learnAcc.assign(size_t(maxN / 2 + 1), 0.0); avgRed.assign(size_t(maxN / 2 + 1), 0.0);
    learnSnap.assign(size_t(maxN / 2 + 1), 0.0f); freezeSnap.assign(size_t(maxN / 2 + 1), 0.0f);
    winAc.assign(size_t(maxN), 0.0); persist.assign(size_t(maxN / 2 + 1), 0.0); harmMask.assign(size_t(maxN / 2 + 1), 0.0);
    for (int c = 0; c < kMaxCh; ++c) { kern[c][0].assign(size_t(maxN / 2), 0.0); kern[c][1].assign(size_t(maxN / 2), 0.0); hist[c].assign(size_t(maxN), 0.0); }
    first = true; res = -1;
    cur = pending;
    configure(pending.resolution, pending.quality);
}

void CalmEngine::configure(int r, int q) noexcept {
    res = std::clamp(r, 0, 2); qual = std::clamp(q, 0, 2);
    phaseCfg = cur.phase; lowLatCfg = cur.lowLatency;
    zl = lowLatCfg || phaseCfg == Phase::Minimum;
    // quality = time resolution: Normal hop N/8 (87.5 % overlap), High N/16, Ultra N/32
    N = fftSizeFor(fs, res); H = N / (8 << qual); M = N / 4;
    preDelay = latencyFor(cur, fs);
    int order = 0; while ((1 << order) < N) ++order;
    fft = ffts[size_t(order)].get();
    for (int i = 0; i < N; ++i) win[size_t(i)] = std::sqrt(0.5 - 0.5 * std::cos(2 * kPi * i / N)); // periodic sqrt-Hann
    for (int p = 0; p < kDisplayPoints; ++p) {
        const double fa = 20.0 * std::pow(1000.0, double(p) / kDisplayPoints), fb = 20.0 * std::pow(1000.0, double(p + 1) / kDisplayPoints);
        dispBin0[size_t(p)] = std::clamp(int(fa * N / fs), 1, N / 2); dispBin1[size_t(p)] = std::clamp(int(fb * N / fs), dispBin0[size_t(p)], N / 2);
    }
    weightsDirty = true; lastDetail = -1;
    detRise = 1.0 - std::exp(-H / (kTune.detRiseMs * 1e-3 * fs));
    detFall = 1.0 - std::exp(-H / (kTune.detFallMs * 1e-3 * fs));
    // autocorrelation of the analysis window^2 (Hann) for normalising the pitch autocorrelation
    for (int l = 0; l < N; ++l) { double a = 0; for (int i = 0; i + l < N; ++i) a += win[size_t(i)] * win[size_t(i)] * win[size_t(i + l)] * win[size_t(i + l)]; winAc[size_t(l)] = a; }
    reset();
}

void CalmEngine::reset() noexcept {
    for (int c = 0; c < kMaxCh; ++c) {
        std::fill(inRing[c].begin(), inRing[c].end(), 0.0); std::fill(scRing[c].begin(), scRing[c].end(), 0.0);
        std::fill(outAcc[c].begin(), outAcc[c].end(), 0.0); std::fill(dryRing[c].begin(), dryRing[c].end(), 0.0);
        std::fill(grSmooth[c].begin(), grSmooth[c].end(), 0.0); std::fill(pSmooth[c].begin(), pSmooth[c].end(), 0.0);
    }
    inPos = outPos = hopCount = dryPos = 0;
    for (int c = 0; c < kMaxCh; ++c) {
        std::fill(hist[c].begin(), hist[c].end(), 0.0);
        for (auto& k : kern[c]) { std::fill(k.begin(), k.end(), 0.0); k[0] = 1.0; }   // identity until the first design
    }
    histPos = 0; kCur = 0; fadePos = H;
    std::fill(persist.begin(), persist.end(), 0.0); f0 = 0; voiced = 0;
    std::fill(avgRed.begin(), avgRed.end(), 0.0); learnFramesLeft = 0;
}

double CalmEngine::acBufPower(int k, int wc, bool useSc) const noexcept {
    double p = 0; for (int c = 0; c < wc; ++c) p += std::norm((useSc ? D[c] : X[c])[size_t(k)]); return p;
}

void CalmEngine::estimatePitch(int wc, bool useSc) noexcept {
    // autocorrelation of the (linked) detection frame from its power spectrum, normalised by the window's autocorrelation
    const int K = N / 2;
    for (int k = 0; k < N; ++k) {
        double pw = 0;
        for (int c = 0; c < wc; ++c) pw += std::norm((useSc ? D[c] : X[c])[size_t(k)]);
        acBuf[size_t(k)] = pw;
    }
    fft->inverse(acBuf.data());
    const double r0 = acBuf[0].real() / winAc[0];
    // f0 by harmonic summation on the power spectrum: mean magnitude at h*f for all harmonics below 3 kHz.
    // A sub-harmonic (f0/2, f0/3) also samples the gaps between the partials, so its mean is lower.
    auto magAt = [&](double kf) {
        const int k = int(kf); const double t = kf - k;
        if (k + 1 > K) return 0.0;
        double pk = 0, pk1 = 0;
        for (int c = 0; c < wc; ++c) { pk += std::norm((useSc ? D[c] : X[c])[size_t(k)]); pk1 += std::norm((useSc ? D[c] : X[c])[size_t(k + 1)]); }
        return std::sqrt(pk + t * (pk1 - pk));
    };
    double bestScore = 0, bestF = 0;
    for (double f = 70.0; f <= 600.0; f *= 1.003) {
        double sum = 0; int cnt = 0;
        for (int h = 1; h * f <= 3000.0; ++h) { sum += magAt(h * f * N / fs); ++cnt; }
        const double score = cnt > 0 ? sum / cnt : 0.0;
        if (score > bestScore) { bestScore = score; bestF = f; }
    }
    // voicedness: share of the energy below 3 kHz that sits on the detected harmonics (+-1 bin)
    double eH = 0, eT = 0;
    const int kTop = std::min(K, int(3000.0 * N / fs));
    for (int k = 1; k <= kTop; ++k) eT += acBufPower(k, wc, useSc);
    double hp[64] = {}; int nh = 0;
    if (bestF > 0)
        for (int h = 1; h * bestF <= 3000.0 && nh < 64; ++h, ++nh) {
            const int kc = int(h * bestF * N / fs + 0.5);
            for (int k = std::max(1, kc - 1); k <= std::min(kTop, kc + 1); ++k) hp[nh] += acBufPower(k, wc, useSc);
            eH += hp[nh];
        }
    // a real harmonic series has several partials carrying energy; a lone sine (one "harmonic") is not voiced
    int strong = 0; for (int h = 0; h < nh; ++h) if (hp[h] > 0.05 * eH) ++strong;
    const double best = (eT > 0 && strong >= 3) ? eH / eT : 0.0;
    (void)r0;
    voiced = std::clamp((best - 0.5) / 0.3, 0.0, 1.0);
    f0 = bestF;
    // harmonic mask: 1 near h*f0 (tolerance 2 % of the frequency, at least 1.5 bins), up to 12 kHz
    std::fill(harmMask.begin(), harmMask.begin() + K + 1, 0.0);
    if (voiced > 0 && f0 > 0) {
        for (int h = 1; h * f0 < std::min(12000.0, 0.45 * fs); ++h) {
            const double kc = h * f0 * N / fs, tol = std::max(2.5, 0.03 * kc);
            for (int k = std::max(0, int(kc - tol)); k <= std::min(K, int(kc + tol) + 1); ++k)
                harmMask[size_t(k)] = std::max(harmMask[size_t(k)], std::clamp(1.0 - std::abs(k - kc) / tol, 0.0, 1.0));
        }
    }
}

void CalmEngine::designMinPhase(int c) noexcept {
    // minimum-phase impulse response with |H| = gains (cepstral method), truncated to M taps with a short fade-out
    const int K = N / 2;
    const auto& g = grSmooth[c];
    for (int k = 0; k <= K; ++k) { const double lg = -(g[size_t(k)] + staticDb[size_t(k)]) * std::log(10.0) / 20.0; cep[size_t(k)] = lg; if (k > 0 && k < K) cep[size_t(N - k)] = lg; }
    fft->inverse(cep.data());                              // real cepstrum
    for (int i = 1; i < K; ++i) { cep[size_t(i)] *= 2.0; cep[size_t(N - i)] = 0.0; }  // fold -> minimum phase
    cep[size_t(K)] = cep[size_t(K)].real();
    fft->forward(cep.data());
    for (int k = 0; k < N; ++k) cep[size_t(k)] = std::exp(cep[size_t(k)]);
    fft->inverse(cep.data());
    auto& out = kern[c][1 - kCur];
    const int fadeLen = M / 8;
    for (int i = 0; i < M; ++i) {
        double w = 1.0;
        if (i >= M - fadeLen) w = 0.5 + 0.5 * std::cos(kPi * (i - (M - fadeLen)) / fadeLen);
        out[size_t(i)] = cep[size_t(i)].real() * w;
    }
}

double CalmEngine::depthCurveDb(const CalmParams& p, double f) {
    // depth curve: serial bands add in dB; band-pass bands are routed in parallel (their magnitudes are summed)
    double w = 0, bp = 0; bool anyBp = false;
    for (const auto& b : p.bands) {
        if (!b.enabled) continue;
        const double m = std::abs(peq::evalBandAnalog(b, f));
        if (b.type == peq::BandType::BandPass) { bp += m; anyBp = true; }
        else w += 20.0 * std::log10(std::max(1e-6, m));
    }
    if (anyBp) w += 20.0 * std::log10(std::max(1e-6, bp));
    return std::max(w, -120.0);
}

void CalmEngine::updateWeights() noexcept {
    for (int k = 0; k <= N / 2; ++k) weightDb[size_t(k)] = depthCurveDb(cur, std::max(1.0, k * fs / N));
    // frozen notches (static attenuation in dB, positive = cut)
    for (int k = 0; k <= N / 2; ++k) {
        double a = 0; const double f = std::max(1.0, k * fs / N);
        for (const auto& z : cur.freeze) if (z.enabled && z.gainDb < 0) a -= 20.0 * std::log10(std::max(1e-6, std::abs(peq::evalBandAnalog(z, f))));
        staticDb[size_t(k)] = std::max(0.0, a);
    }
    // frequency-dependent time constants and detail: built-in (f/1k)^-0.5 for attack/release, plus the tilt section
    // (gentle shelves: low below ~500 Hz, high above ~2 kHz; +-1 tilt = x4 / /4 for times, +-5 for detail)
    for (int k = 0; k <= N / 2; ++k) {
        const double f = std::max(20.0, k * fs / N);
        const double lo = 1.0 / (1.0 + std::pow(f / 400.0, 1.5)), hi = 1.0 / (1.0 + std::pow(2000.0 / f, 1.5));
        const double base = std::pow(f / 1000.0, kTune.timeExp);
        const double aS = std::pow(4.0, cur.attackTiltLow * lo + cur.attackTiltHigh * hi);
        const double rS = std::pow(4.0, cur.releaseTiltLow * lo + cur.releaseTiltHigh * hi);
        const double ta = std::max(1e-4, cur.attackMs * 1e-3 * base * aS), tr = std::max(1e-3, cur.releaseMs * 1e-3 * base * rS);
        tauA[size_t(k)] = 1.0 - std::exp(-H / (ta * fs));
        tauR[size_t(k)] = 1.0 - std::exp(-H / (tr * fs));
        detailEff[size_t(k)] = std::clamp(cur.detail + 5.0 * (cur.detailTiltLow * lo + cur.detailTiltHigh * hi), 0.0, 10.0);
        marginDb[size_t(k)] = kTune.marginBase + kTune.marginPerDetail * detailEff[size_t(k)];   // 3 dB noise allowance + selectivity
    }
    updateEnvelopeWindows();
    // Soft mode: higher detail -> slightly slower detection smoothing (fewer artefacts of narrow cuts)
    const double fallMs = cur.mode == Mode::Soft ? kTune.detFallMs * (1.0 + kTune.softFallPerDetail * std::clamp(cur.detail, 0.0, 10.0)) : kTune.detFallMs;
    detFall = 1.0 - std::exp(-H / (fallMs * 1e-3 * fs));
    weightsDirty = false;
}

void CalmEngine::updateEnvelopeWindows() noexcept {
    // envelope = mean (in dB) over +-width/2 octaves; detail 0 -> 2 octaves, 10 -> 1/6 octave (per bin, tilt aware)
    for (int k = 0; k <= N / 2; ++k) {
        const double widthOct = kTune.envWidthOct * std::pow(2.0, -detailEff[size_t(k)] / kTune.envDetailDiv);
        const double r = std::pow(2.0, widthOct / 2);
        envLo[size_t(k)] = std::clamp(int(std::floor(k / r)) - 2, 1, N / 2);
        envHi[size_t(k)] = std::clamp(int(std::ceil(k * r)) + 2, 1, N / 2);
    }
    lastDetail = cur.detail;
}

void CalmEngine::processFrame(bool stereo, bool useSc) noexcept {
    const int wc = stereo ? 2 : 1, K = N / 2;
    const bool ms = stereo && cur.stereoMode == StereoMode::MidSide;
    // gather frames (oldest first) for audio and detection, in the work domain (L/R or M/S)
    for (int c = 0; c < wc; ++c)
        for (int i = 0; i < N; ++i) {
            const int idx = (inPos + maxN - N + i) % maxN;
            double a = inRing[c][size_t(idx)], d = useSc ? scRing[c][size_t(idx)] : a;
            if (ms) {
                const double a2 = inRing[1 - c][size_t(idx)], d2 = useSc ? scRing[1 - c][size_t(idx)] : a2;
                a = c == 0 ? 0.5 * (a + a2) : 0.5 * (a - a2);
                d = c == 0 ? 0.5 * (d + d2) : 0.5 * (d - d2);
            }
            X[c][size_t(i)] = a * win[size_t(i)];
            D[c][size_t(i)] = d * win[size_t(i)];
        }
    for (int c = 0; c < wc; ++c) {
        fft->forward(X[c].data());
        if (useSc) fft->forward(D[c].data());
        const auto& src = useSc ? D[c] : X[c];
        // per-bin power smoothed over ~20 ms (fast rise) -> random fluctuations of noise do not look like resonances
        auto& ps = pSmooth[c];
        for (int k = 0; k <= K; ++k) {
            const double pw = std::norm(src[size_t(k)]);
            ps[size_t(k)] += (pw > ps[size_t(k)] ? detRise : detFall) * (pw - ps[size_t(k)]);
            pDb[c][size_t(k)] = 10.0 * std::log10(ps[size_t(k)] + 1e-20);
        }
    }
    // stereo link (in dB, towards the summed-power spectrum)
    if (stereo && cur.link > 0) {
        for (int k = 0; k <= K; ++k) {
            const double lp = 10.0 * std::log10(0.5 * (std::pow(10.0, pDb[0][size_t(k)] / 10) + std::pow(10.0, pDb[1][size_t(k)] / 10)) + 1e-20);
            for (int c = 0; c < 2; ++c) pDb[c][size_t(k)] = cur.link * lp + (1 - cur.link) * pDb[c][size_t(k)];
        }
    }
    const bool hard = cur.mode == Mode::Hard;
    const double depthK = 0.5 * std::pow(std::clamp(cur.depth, 0.0, 20.0) / 5.0, hard ? kTune.hardDepthExp : kTune.depthExp);   // 0.5 at Depth 5
    float maxRed = 0;
    const double focus = std::clamp(cur.focus, -1.0, 1.0);
    const double protect = std::clamp(cur.harmonicProtect, 0.0, 1.0);
    if (protect > 0) estimatePitch(wc, useSc); else voiced = 0;
    const double persistC = 1.0 - std::exp(-H / (3.0 * fs));   // ~3 s: what stays put is a resonance
    for (int c = 0; c < wc; ++c) {
        auto& P = pDb[c];
        const double chScale = !stereo ? 1.0 : (c == 0 ? std::clamp(1.0 - focus, 0.0, 1.0) : std::clamp(1.0 + focus, 0.0, 1.0));
        // envelope: mean of dB over a log-frequency window (prefix sums)
        prefix[0] = 0; for (int k = 0; k <= K; ++k) prefix[size_t(k + 1)] = prefix[size_t(k)] + P[size_t(k)];
        for (int k = 1; k <= K; ++k) {
            const int a = envLo[size_t(k)], b = envHi[size_t(k)];
            envDb[size_t(k)] = (prefix[size_t(b + 1)] - prefix[size_t(a)]) / (b - a + 1);
        }
        envDb[0] = envDb[1];
        // absolute bin level in dBFS (a full-scale sine reads 0 dB) for the Hard-mode fixed threshold
        const double absOffset = 20.0 * std::log10(N / 4.0);
        for (int k = 0; k <= K; ++k) {
            if (c == 0 && learnFramesLeft > 0) learnAcc[size_t(k)] += std::max(0.0, P[size_t(k)] - envDb[size_t(k)] - 3.0);
            double e = P[size_t(k)] - envDb[size_t(k)] - marginDb[size_t(k)] + weightDb[size_t(k)];
            e = std::max(0.0, e);
            // occupancy: fraction of time this bin carries an excess (fixed resonance ~1, a gliding harmonic much less)
            if (c == 0) persist[size_t(k)] += persistC * ((e > 2.0 ? 1.0 : 0.0) - persist[size_t(k)]);
            if (protect > 0 && voiced > 0) {
                // protect moving harmonics, but not stationary peaks (high long-term excess = fixed resonance)
                const double stationary = std::clamp((persist[size_t(k)] - 0.6) / 0.3, 0.0, 1.0);
                e *= 1.0 - protect * voiced * harmMask[size_t(k)] * (1.0 - stationary);
            }
            double gr;
            if (hard) {
                // Hard: linear above the envelope, scaled by how loud the bin is (fixed threshold -> level dependent)
                const double lev = std::clamp((P[size_t(k)] - absOffset + 60.0 - kTune.hardLevelOffset) / kTune.hardLevelSpan, 0.0, 1.0);
                gr = depthK * e * kTune.hardGain * lev;
            } else {
                // Soft: saturating curve, relative to the envelope only (adaptive / level independent)
                gr = depthK * kTune.softGain * kTune.softKnee * std::log1p(e / kTune.softKnee);
            }
            // the frozen (static) notch already removes part of it: the dynamic filter only does the rest
            grTarget[size_t(k)] = std::max(0.0, std::min(gr * chScale, std::clamp(cur.maxCutDb, 0.0, 40.0)) - staticDb[size_t(k)]);
        }
        // light smoothing across frequency (3-tap) to avoid isolated single-bin notches
        for (int k = 1; k < K; ++k) tmp[size_t(k)] = 0.25 * grTarget[size_t(k - 1)] + 0.5 * grTarget[size_t(k)] + 0.25 * grTarget[size_t(k + 1)];
        tmp[0] = grTarget[0]; tmp[size_t(K)] = grTarget[size_t(K)];
        auto& g = grSmooth[c];
        for (int k = 0; k <= K; ++k) {
            const double t = tmp[size_t(k)];
            g[size_t(k)] += (t > g[size_t(k)] ? tauA[size_t(k)] : tauR[size_t(k)]) * (t - g[size_t(k)]);
            maxRed = std::max(maxRed, float(g[size_t(k)]));
        }
    }
    if (zl) {
        for (int c = 0; c < wc; ++c) designMinPhase(c);
        kCur = 1 - kCur; fadePos = 0;
    } else {
    // apply gains, resynthesise, overlap-add (window^2 = Hann; sum over hop H = N / (2H))
    const double olaScale = 2.0 * H / N;
    for (int c = 0; c < wc; ++c) {
        auto& Xc = X[c];
        const auto& g = grSmooth[c];
        for (int k = 0; k <= K; ++k) {
            const double gl = dbToLin(-(g[size_t(k)] + staticDb[size_t(k)]));
            Xc[size_t(k)] *= gl;
            if (k > 0 && k < K) Xc[size_t(N - k)] *= gl;
        }
        fft->inverse(Xc.data());
    }
    for (int i = 0; i < N; ++i) {
        const int o = (outPos + i) % maxN;
        double y0 = X[0][size_t(i)].real() * win[size_t(i)] * olaScale;
        double y1 = wc > 1 ? X[1][size_t(i)].real() * win[size_t(i)] * olaScale : 0.0;
        if (ms) { const double l = y0 + y1, r = y0 - y1; y0 = l; y1 = r; }
        outAcc[0][size_t(o)] += y0;
        if (wc > 1) outAcc[1][size_t(o)] += y1;
    }
    }
    meterMaxReductionDb.store(maxRed, std::memory_order_relaxed);
    {   // learn / freeze bookkeeping
        if (const int req = learnRequestFrames.exchange(0); req > 0) {
            std::fill(learnAcc.begin(), learnAcc.begin() + K + 1, 0.0); learnFramesLeft = learnFramesTotal = req;
        }
        if (learnFramesLeft > 0) {
            --learnFramesLeft;
            learnProgressPct.store(int(100 * (learnFramesTotal - learnFramesLeft) / std::max(1, learnFramesTotal)));
            if (learnFramesLeft == 0) {
                for (int k = 0; k <= K; ++k) learnSnap[size_t(k)] = float(learnAcc[size_t(k)] / learnFramesTotal);
                learnReadyCount.fetch_add(1);
            }
        }
        const double ac = 1.0 - std::exp(-H / (5.0 * fs));
        for (int k = 0; k <= K; ++k) avgRed[size_t(k)] += ac * (grSmooth[0][size_t(k)] - avgRed[size_t(k)]);
        if (++snapCounter * H >= int(0.5 * fs)) {
            snapCounter = 0;
            for (int k = 0; k <= K; ++k) freezeSnap[size_t(k)] = float(avgRed[size_t(k)]);
            freezeSnapVersion.fetch_add(1);
        }
    }
    {   // assistant meters (channel 0 / linked)
        const int k2 = int(2000.0 * N / fs), k8 = std::min(K, int(8000.0 * N / fs)), k3 = std::max(1, int(300.0 * N / fs));
        double hs = 0, eSum = 0, rSum = 0, lowR = 0, maxR = 0; int kMax = 0;
        for (int k = 1; k <= K; ++k) {
            const double ex = std::max(0.0, pDb[0][size_t(k)] - envDb[size_t(k)] - 3.0);
            if (k >= k2 && k <= k8) hs += ex;
            const double pw = std::pow(10.0, pDb[0][size_t(k)] / 10.0), r = grSmooth[0][size_t(k)];
            eSum += pw; rSum += pw * r;
            if (k <= k3) lowR += r;
            if (r > maxR) { maxR = r; kMax = k; }
        }
        const double a = 1.0 - std::exp(-H / (0.3 * fs));
        mHarsh += a * (hs / std::max(1, k8 - k2 + 1) - mHarsh);
        mAvg += a * ((eSum > 0 ? rSum / eSum : 0.0) - mAvg);
        mLow += a * (lowR / k3 - mLow);
        meterHarshDb.store(float(mHarsh)); meterAvgRedDb.store(float(mAvg)); meterLowRedDb.store(float(mLow));
        meterMaxRedHz.store(float(maxR > 0.5 ? kMax * fs / N : 0.0)); meterVoiced.store(float(voiced));
    }
    meterPitchHz.store(float(protect > 0 ? pitchHz() : 0.0), std::memory_order_relaxed);
    // GUI frame (~every 20 ms)
    if (++displayCounter * H >= int(0.02 * fs)) {
        displayCounter = 0;
        SpectrumFrame fr;
        for (int p = 0; p < kDisplayPoints; ++p) {
            double pi = -200, gr = 0;
            for (int k = dispBin0[size_t(p)]; k <= dispBin1[size_t(p)]; ++k) {
                pi = std::max(pi, pDb[0][size_t(k)]);
                gr = std::max(gr, std::max(grSmooth[0][size_t(k)], wc > 1 ? grSmooth[1][size_t(k)] : 0.0));
            }
            fr.inputDb[p] = float(pi - 20.0 * std::log10(N / 4.0)); fr.reductionDb[p] = float(gr);
        }
        display.push(fr);
    }
}

void CalmEngine::process(float* const* ch, int numCh, int n, const float* const* sc, int scCh) noexcept { processT(ch, numCh, n, sc, scCh); }
void CalmEngine::process(double* const* ch, int numCh, int n, const double* const* sc, int scCh) noexcept { processT(ch, numCh, n, sc, scCh); }

template <typename T>
void CalmEngine::processT(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept {
    if (first || pending.resolution != res || pending.quality != qual || pending.phase != phaseCfg || pending.lowLatency != lowLatCfg) {
        cur = pending; configure(pending.resolution, pending.quality); first = false;
        mixS = cur.mix; trimS = dbToLin(cur.trimDb); outS = dbToLin(cur.outDb); bypassMix = cur.bypass ? 1 : 0;
    }
    // band / timing changes -> recompute weights at the next frame
    {
        bool changed = pending.attackMs != cur.attackMs || pending.releaseMs != cur.releaseMs || pending.detail != cur.detail
            || pending.mode != cur.mode || pending.detailTiltLow != cur.detailTiltLow || pending.detailTiltHigh != cur.detailTiltHigh
            || pending.attackTiltLow != cur.attackTiltLow || pending.attackTiltHigh != cur.attackTiltHigh
            || pending.releaseTiltLow != cur.releaseTiltLow || pending.releaseTiltHigh != cur.releaseTiltHigh;
        for (int b = 0; b < kNumFreeze && !changed; ++b) {
            const auto& x = pending.freeze[size_t(b)]; const auto& y = cur.freeze[size_t(b)];
            changed = x.enabled != y.enabled || x.freq != y.freq || x.gainDb != y.gainDb || x.q != y.q;
        }
        for (int b = 0; b < kNumWeightBands && !changed; ++b) {
            const auto& x = pending.bands[size_t(b)]; const auto& y = cur.bands[size_t(b)];
            changed = x.enabled != y.enabled || x.type != y.type || x.freq != y.freq || x.gainDb != y.gainDb || x.q != y.q || x.slopeDbPerOct != y.slopeDbPerOct;
        }
        cur = pending;
        if (changed) weightsDirty = true;
    }
    const bool stereo = numCh >= 2 && nch >= 2;
    const bool useSc = cur.sidechain && sc != nullptr && scCh > 0;
    const double sC = 1.0 - std::exp(-1.0 / (0.02 * fs));
    const double agC = 1.0 - std::exp(-1.0 / (1.5 * fs));
    // band listen: band-pass (TPT SVF, unity peak) at the band's frequency / Q applied to the delta
    const int lb = std::clamp(cur.listenBand, 0, kNumWeightBands);
    if (lb > 0) {
        const auto& b = cur.bands[size_t(lb - 1)];
        const bool cutOrShelf = b.type != peq::BandType::Bell && b.type != peq::BandType::Notch && b.type != peq::BandType::BandPass;
        lbG = std::tan(kPi * std::clamp(b.freq, 20.0, 0.45 * fs) / fs); lbK = 1.0 / (cutOrShelf ? 0.7 : std::clamp(b.q, 0.3, 10.0));
    } else { lbI1[0] = lbI1[1] = lbI2[0] = lbI2[1] = 0; }
    const int Nlat = preDelay;
    const bool msZ = stereo && cur.stereoMode == StereoMode::MidSide;
    for (int i = 0; i < n; ++i) {
        const double x0 = double(io[0][i]), x1 = stereo ? double(io[1][i]) : 0.0;
        inRing[0][size_t(inPos)] = x0; inRing[1][size_t(inPos)] = x1;
        if (useSc) { scRing[0][size_t(inPos)] = double(sc[0][i]); scRing[1][size_t(inPos)] = double(sc[scCh > 1 ? 1 : 0][i]); }
        inPos = (inPos + 1) % maxN;
        // dry delayed by the latency
        const int dn = int(dryRing[0].size());
        dryRing[0][size_t(dryPos)] = x0; dryRing[1][size_t(dryPos)] = x1;
        const int rp = (dryPos - Nlat + dn) % dn;
        const double d0 = dryRing[0][size_t(rp)], d1 = dryRing[1][size_t(rp)];
        dryPos = (dryPos + 1) % dn;
        // wet output (read and clear the accumulator)
        double w0 = outAcc[0][size_t(outPos)], w1 = outAcc[1][size_t(outPos)];
        outAcc[0][size_t(outPos)] = 0; outAcc[1][size_t(outPos)] = 0;
        outPos = (outPos + 1) % maxN;
        if (zl) {
            // minimum-phase FIR in the work domain, crossfading from the previous kernel over one hop
            double a = d0, b = d1;   // audio delayed by the lookahead (0 in low-latency mode)
            if (msZ) { a = 0.5 * (d0 + d1); b = 0.5 * (d0 - d1); }
            histPos = (histPos == 0 ? maxN : histPos) - 1;
            hist[0][size_t(histPos)] = a; hist[1][size_t(histPos)] = b;
            const double t = fadePos < H ? double(++fadePos) / H : 1.0;
            double y[2] = {0, 0};
            for (int c = 0; c < (stereo ? 2 : 1); ++c) {
                const double* kn = kern[c][kCur].data(); const double* ko = kern[c][1 - kCur].data();
                double sn = 0, so = 0;
                const auto& hc = hist[c];
                const int firstPart = std::min(M, maxN - histPos);
                for (int j = 0; j < firstPart; ++j) { const double v = hc[size_t(histPos + j)]; sn += kn[j] * v; so += ko[j] * v; }
                for (int j = firstPart; j < M; ++j) { const double v = hc[size_t(histPos + j - maxN)]; sn += kn[j] * v; so += ko[j] * v; }
                y[c] = so + t * (sn - so);
            }
            if (msZ) { w0 = y[0] + y[1]; w1 = y[0] - y[1]; } else { w0 = y[0]; w1 = y[1]; }
        }
        if (++hopCount >= H) {
            hopCount = 0;
            if (weightsDirty) updateWeights();
            processFrame(stereo, useSc);
        }
        // output stage
        mixS += sC * (std::clamp(cur.mix, 0.0, 1.0) - mixS);
        trimS += sC * (dbToLin(cur.trimDb) - trimS);
        outS += sC * (dbToLin(cur.outDb) - outS);
        const double bT = cur.bypass ? 1.0 : 0.0; bypassMix += std::clamp(bT - bypassMix, -1.0 / (0.02 * fs), 1.0 / (0.02 * fs));
        // wet trim (before mix) -> mix -> delta -> out gain (after mix)
        double y0 = mixS * trimS * w0 + (1 - mixS) * d0, y1 = mixS * trimS * w1 + (1 - mixS) * d1;
        // auto gain: match the slow (1.5 s) power of the result to the delay-compensated dry signal
        agDry += agC * (d0 * d0 + d1 * d1 - agDry); agWet += agC * (y0 * y0 + y1 * y1 - agWet);
        const double agTarget = cur.autoGain ? std::clamp(std::sqrt((agDry + 1e-12) / (agWet + 1e-12)), 0.25, 4.0) : 1.0;
        agGain += sC * (agTarget - agGain);
        if (!cur.delta) { y0 *= agGain; y1 *= agGain; }
        if (lb > 0) {
            // what is removed, restricted to the band's region
            double v[2] = { d0 - y0 / agGain, d1 - y1 / agGain };
            for (int c = 0; c < 2; ++c) {
                const double a1 = 1.0 / (1.0 + lbG * (lbG + lbK)), a2 = lbG * a1, a3 = lbG * a2;
                const double v3 = v[c] - lbI2[c], v1 = a1 * lbI1[c] + a2 * v3, v2 = lbI2[c] + a2 * lbI1[c] + a3 * v3;
                lbI1[c] = 2 * v1 - lbI1[c]; lbI2[c] = 2 * v2 - lbI2[c];
                v[c] = lbK * v1;
            }
            y0 = v[0]; y1 = v[1];
        } else if (cur.delta) { y0 = d0 - y0; y1 = d1 - y1; }
        y0 *= outS; y1 *= outS;
        y0 = (1 - bypassMix) * y0 + bypassMix * d0; y1 = (1 - bypassMix) * y1 + bypassMix * d1;
        io[0][i] = T(y0); if (stereo) io[1][i] = T(y1);
    }
    meterAutoGainDb.store(float(20.0 * std::log10(agGain)), std::memory_order_relaxed);
}

template void CalmEngine::processT<float>(float* const*, int, int, const float* const*, int) noexcept;
template void CalmEngine::processT<double>(double* const*, int, int, const double* const*, int) noexcept;
} // namespace calm

namespace calm {
std::vector<CurvePeak> findCurvePeaks(const float* curve, int K, double fs, int N, int maxPeaks, double minDb) {
    // smooth over +-1/12 octave first
    std::vector<double> sm(static_cast<size_t>(K + 1), 0.0);
    const double r = std::pow(2.0, 1.0 / 24.0);
    for (int k = 1; k <= K; ++k) {
        const int a = std::max(1, int(k / r)), b = std::min(K, int(k * r + 1)); double s = 0;
        for (int j = a; j <= b; ++j) s += curve[j];
        sm[size_t(k)] = s / (b - a + 1);
    }
    std::vector<CurvePeak> cand;
    const int k0 = std::max(2, int(40.0 * N / fs)), k1 = std::min(K - 1, int(16000.0 * N / fs));
    for (int k = k0; k <= k1; ++k) {
        if (sm[size_t(k)] < sm[size_t(k - 1)] || sm[size_t(k)] < sm[size_t(k + 1)]) continue;
        // location from the smoothed curve; height and half-value width from the raw curve around it
        int kp = k; const int a = std::max(1, int(k / r)), b = std::min(K, int(k * r + 1));
        for (int j = a; j <= b; ++j) if (curve[j] > curve[kp]) kp = j;
        const double peak = curve[kp];
        if (peak < minDb) continue;
        const double half = 0.5 * peak; int lo = kp, hi = kp;
        while (lo > 1 && curve[lo] > half) --lo;
        while (hi < K && curve[hi] > half) ++hi;
        const double f = kp * fs / N, bw = std::max(1, hi - lo) * fs / N;
        cand.push_back({ f, peak, std::clamp(f / bw, 0.5, 8.0) });
    }
    std::sort(cand.begin(), cand.end(), [](const CurvePeak& a, const CurvePeak& b) { return a.valueDb > b.valueDb; });
    std::vector<CurvePeak> out;
    for (const auto& c : cand) {
        bool ok = true;
        for (const auto& o : out) if (std::abs(std::log2(c.freq / o.freq)) < 1.0 / 3.0) { ok = false; break; }
        if (ok) out.push_back(c);
        if (int(out.size()) >= maxPeaks) break;
    }
    return out;
}
} // namespace calm
