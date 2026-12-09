#include "EssEngine.h"
#include "EssTuning.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace ess {
namespace {
constexpr double kPi = std::numbers::pi;
inline double dbToLin(double db) { return std::pow(10.0, db / 20.0); }
inline double linToDb(double v) { return 20.0 * std::log10(std::max(v, 1e-12)); }
constexpr double kBwQ1 = 0.5411961001461970, kBwQ2 = 1.3065629648763766; // 4th-order Butterworth
}

// ---------------------------------------------------------------- helpers
void Svf::set(double fc, double q, double sr) noexcept {
    g = std::tan(kPi * std::clamp(fc, 10.0, 0.49 * sr) / sr); k = 1.0 / q;
}
double Svf::lp(double x) noexcept {
    const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2; return v2;
}
double Svf::hp(double x) noexcept {
    const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2; return x - k * v1 - v2;
}
double SlidingMax::process(double x, int W) noexcept {
    // drop smaller values from the back, then expired ones from the front
    while (tail != head) { const int b = (tail - 1 + cap) % cap; if (val[size_t(b)] <= x) tail = b; else break; }
    val[size_t(tail)] = x; idx[size_t(tail)] = t; tail = (tail + 1) % cap;
    while (idx[size_t(head)] <= t - W - 1) head = (head + 1) % cap;
    ++t;
    return val[size_t(head)];
}

// ---------------------------------------------------------------- engine
int EssEngine::latencyFor(const EssParams& p) const noexcept {
    // Lookahead on: constant 15 ms (+ Single Vocal analysis alignment) + split + oversampling.
    // Lookahead off: zero latency (wide band, no oversampling, no alignment).
    if (!p.lookaheadOn) return 0;
    const int fixed = int(std::lround(0.015 * fs));
    const int split = p.processing == Processing::Split ? (firLen - 1) / 2 : 0;
    const int vocal = p.mode == DetectMode::SingleVocal ? sib.analysisDelay() : 0;
    if (p.processing == Processing::Spectral) return fixed + vocal + spectral[0].latency();   // no oversampling in spectral mode
    return fixed + split + vocal + osLatency[std::clamp(p.oversampling, 0, 2)];
}

void EssEngine::designKernel(double hp, double lp) noexcept {
    // band-pass = LP(lp) - LP(hp); LP(lp) becomes a pure delta when lp is close to Nyquist
    const int c = (firLen - 1) / 2;
    const double fh = std::clamp(hp, 1000.0, 0.45 * fs) / fs, fl = std::clamp(lp, 1000.0, 0.5 * fs) / fs;
    // Split band follows the HP detection frequency only (as in the reference manual): band = delta - LP(hp)
    const bool lpIsDelta = true; (void)fl;
    for (int i = 0; i < firLen; ++i) {
        const int m = i - c;
        auto lowpass = [&](double f) { return m == 0 ? 2 * f : std::sin(2 * kPi * f * m) / (kPi * m); };
        const double a = lpIsDelta ? (m == 0 ? 1.0 : 0.0) : lowpass(fl) * window[size_t(i)];
        kernel[size_t(i)] = a - lowpass(fh) * window[size_t(i)];
    }
    kernHp = hp; kernLp = lp;
}

double EssEngine::firProcess(int c, double x) noexcept {
    auto& h = firHist[c];
    h[size_t(firPos)] = h[size_t(firPos + firLen)] = x;
    const double* xs = h.data() + firPos;           // xs[0] = newest ... (histories stored reversed)
    double sum = 0;
    for (int i = 0; i < firLen; ++i) sum += kernel[size_t(i)] * xs[i];
    return sum;
}

void EssEngine::prepare(double sampleRate, int, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2);
    const int maxLa = int(std::ceil(0.015 * fs)) + 8;
    for (int c = 0; c < kMaxCh; ++c) {
        audioDelay[c].init(maxLa + 4096); detDelay[c].init(maxLa + 4096);
        smax[c].init(maxLa + 2);
    }
    peakDecay = std::exp(-1.0 / (kTune.peakDecayMs * 1e-3 * fs));   // peak hold-release inside the detector
    // split-band FIR: ~4 ms long (scaled with fs), Kaiser beta 8
    firLen = 2 * int(std::lround(0.002 * fs)) + 1;
    kernel.assign(size_t(firLen), 0.0); window.assign(size_t(firLen), 0.0);
    {
        auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 60; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
        const double beta = 8.0, c = (firLen - 1) / 2.0;
        for (int i = 0; i < firLen; ++i) { const double r = (i - c) / c; window[size_t(i)] = i0(beta * std::sqrt(std::max(0.0, 1 - r * r))) / i0(beta); }
    }
    for (int c = 0; c < kMaxCh; ++c) {
        firHist[c].assign(size_t(2 * firLen), 0.0);
        bandDelay[c].init(maxLa + int(0.02 * fs) + 64); gainDelay[c].init(maxLa + firLen + 64);
        const double pass = 0.4535 * fs;
        for (auto* h : { &upA1[c], &upB1[c], &upG1[c], &dn1[c] }) h->setup(fs, pass);
        for (auto* h : { &upA2[c], &upB2[c], &upG2[c], &dn2[c] }) h->setup(2 * fs, pass);
        for (auto& d : osAlign[c]) d.init(4);
        dryOs[c].init(4096); detOs[c].init(4096);
        spectral[c].prepare(fs);
        for (auto& b : osBuf[c]) b.assign(8, 0.0);
    }
    osLatency[0] = 0;
    osLatency[1] = int(std::lround(dn1[0].pairLatencyBase()));
    osLatency[2] = int(std::lround(dn1[0].pairLatencyBase() + (dn2[0].pairLatencyBase() + 1.0) / 2.0));
    dispLen = std::max(1, int(0.005 * fs));
    for (auto& r : relCoef) r = 1.0 - std::exp(-1.0 / (0.02 * fs));
    fastRel = 1.0 - std::exp(-1.0 / (kTune.fastRelMs * 1e-3 * fs));
    sib.prepare(fs);
    learnSpec.assign(size_t(sib.bins() + 1), 0.0f);
    for (auto& d : levelAlign) d.init(int(0.02 * fs) + 16);
    first = true;
    reset();
}

void EssEngine::reset() noexcept {
    for (int c = 0; c < kMaxCh; ++c) {
        hp1[c].reset(); hp2[c].reset(); lp1[c].reset(); lp2[c].reset();
        env[c] = 0; grCur[c] = 0; activeSamples[c] = 0; smax[c].reset();
        audioDelay[c].reset(); detDelay[c].reset(); bandDelay[c].reset(); gainDelay[c].reset();
        std::fill(firHist[c].begin(), firHist[c].end(), 0.0);
        for (auto* h : { &upA1[c], &upB1[c], &upG1[c], &dn1[c], &upA2[c], &upB2[c], &upG2[c], &dn2[c] }) h->reset();
        for (auto& d : osAlign[c]) d.reset();
        dryOs[c].reset(); detOs[c].reset(); levelAlign[c].reset(); spectral[c].reset();
    }
    sib.reset(); sibL = 0;
    firPos = 0;
    dispCount = 0; acc = {}; loudPow = 1e-4; loudDb = -40; inEvent = false; eventPeak = 0;
}

void EssEngine::updateFilters() noexcept {
    const double hp = std::clamp(hpS, 2000.0, 20000.0), lp = std::clamp(lpS, 2000.0, 20000.0);
    for (int c = 0; c < kMaxCh; ++c) {
        hp1[c].set(hp, kBwQ1, fs); hp2[c].set(hp, kBwQ2, fs);
        lp1[c].set(lp, kBwQ1, fs); lp2[c].set(lp, kBwQ2, fs);
    }
}

void EssEngine::applyStructure() noexcept {
    EssParams eff = pending;
    if (!eff.lookaheadOn) { eff.processing = Processing::Wide; eff.oversampling = 0; }
    if (eff.processing == Processing::Spectral) eff.oversampling = 0;
    pending = eff;
    const bool structural = first || pending.lookaheadOn != cur.lookaheadOn || pending.mode != cur.mode || pending.stereoMode != cur.stereoMode || pending.processing != cur.processing
                            || pending.oversampling != cur.oversampling;
    cur = pending;
    if (structural) {
        latency = latencyFor(pending);
        vocalDelay = pending.lookaheadOn && pending.mode == DetectMode::SingleVocal ? sib.analysisDelay() : 0;
        laFixed = pending.lookaheadOn ? int(std::lround(0.015 * fs)) : 0;
        preDelay = laFixed + vocalDelay;
        if (first) { inS = dbToLin(cur.inputDb); thrS = cur.thresholdDb <= -79.9 ? -200.0 : effectiveThresholdDb(cur.thresholdDb); rangeS = cur.rangeDb; outS = dbToLin(cur.outputDb); hpS = cur.hpHz; lpS = cur.lpHz; bypassMix = cur.bypass ? 1 : 0; }
        reset();
        updateFilters();
        designKernel(hpS, lpS);
        first = false;
    }
}

void EssEngine::process(float* const* ch, int numCh, int n, const float* const* sc, int scCh) noexcept { processT(ch, numCh, n, sc, scCh); }
void EssEngine::process(double* const* ch, int numCh, int n, const double* const* sc, int scCh) noexcept { processT(ch, numCh, n, sc, scCh); }

template <typename T>
void EssEngine::processT(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept {
    applyStructure();
    lookahead = cur.lookaheadOn ? std::min(laFixed, int(std::lround(std::clamp(cur.lookaheadMs, 0.0, 15.0) * 1e-3 * fs))) : 0;
    const int gainExtra = laFixed - lookahead;   // delays the gain so the reduction leads the audio by exactly `lookahead`
    const bool stereo = numCh >= 2 && nch >= 2;
    const bool ms = stereo && cur.stereoMode != StereoMode::Stereo;
    const int wc = stereo ? 2 : 1;                         // work channels (L/R or M/S)
    const bool useSc = cur.sidechain && sc != nullptr && scCh > 0;
    const double sCoef = 1.0 - std::exp(-1.0 / (0.02 * fs)); // ~20 ms parameter smoothing
    const double attCoef = 1.0 - std::exp(-1.0 / (std::max(lookahead / kTune.attackDiv, kTune.attackMinMs * 1e-3 * fs)));
    const double link = std::clamp(cur.stereoLink, 0.0, 1.0);
    const double loudC = 1.0 - std::exp(-1.0 / (1.0 * fs));
    double scPeak = 0; float blkIn = 0, blkOut = 0;

    for (int i = 0; i < n; ++i) {
        // parameter smoothing (sample accurate)
        inS += sCoef * (dbToLin(cur.inputDb) - inS);
        thrS += sCoef * ((cur.thresholdDb <= -79.9 ? -200.0 : effectiveThresholdDb(cur.thresholdDb)) - thrS);
        rangeS += sCoef * (std::clamp(cur.rangeDb, 0.0, 24.0) - rangeS);
        outS += sCoef * (dbToLin(cur.outputDb) - outS);
        hpS += sCoef * (cur.hpHz - hpS); lpS += sCoef * (cur.lpHz - lpS);
        if (--filterCountdown <= 0) {
            updateFilters(); filterCountdown = 32;
            if (cur.processing == Processing::Split && (std::abs(hpS / kernHp - 1) > 1e-4 || std::abs(lpS / kernLp - 1) > 1e-4)) designKernel(hpS, lpS);
        }
        const double bTarget = cur.bypass ? 1.0 : 0.0;
        bypassMix += std::clamp(bTarget - bypassMix, -1.0 / (0.02 * fs), 1.0 / (0.02 * fs));

        // input -> work domain
        double x[2] = { inS * double(io[0][i]), stereo ? inS * double(io[1][i]) : 0.0 };
        double d[2] = { x[0], x[1] };
        if (useSc) { d[0] = double(sc[0][i]); d[1] = double(sc[scCh > 1 ? 1 : 0][i]); }
        if (ms) {
            const double m = 0.5 * (x[0] + x[1]), s = 0.5 * (x[0] - x[1]); x[0] = m; x[1] = s;
            const double dm = 0.5 * (d[0] + d[1]), ds = 0.5 * (d[0] - d[1]); d[0] = dm; d[1] = ds;
        }
        // Single Vocal: frame-based sibilance likelihood on the full-band detection source
        const bool vocal = cur.mode == DetectMode::SingleVocal;
        if (const int req = learnRequest.exchange(0); req > 0) {
            learnLeft = learnTotal = req; learnHist.fill(0);
            std::fill(sib.learnAcc.begin(), sib.learnAcc.end(), 0.0); sib.learnFrames = 0; sib.learning = true;
        }
        const bool needAnalysis = vocal || cur.sAmount < 0.999 || cur.shAmount < 0.999 || learnLeft > 0;
        if (needAnalysis) {
            sib.setBand(hpS, lpS);
            const double src = !stereo ? d[0] : (ms ? (cur.stereoMode == StereoMode::Mid ? d[0] : d[1]) : 0.5 * (d[0] + d[1]));
            sibL = sib.push(src);
        }
        // S / SH weighting from the spectral centroid (SH ~2.5-4.5 kHz, S ~5-10 kHz)
        double typeAmt = 1.0;
        if (needAnalysis) {
            const double w = std::clamp((sib.centroidHz() - 3500.0) / 2500.0, 0.0, 1.0), ws = w * w * (3 - 2 * w);
            typeAmt = (1 - ws) * std::clamp(cur.shAmount, 0.0, 1.0) + ws * std::clamp(cur.sAmount, 0.0, 1.0);
        }
        // running vocal level (full-band detection source, ~1 s, frozen in pauses below -60 dBFS)
        {
            const double pw = 0.5 * (d[0] * d[0] + d[1] * d[1]) * (stereo ? 1.0 : 2.0);
            if (pw > 1e-6) loudPow += loudC * (pw - loudPow);
            loudDb = 10.0 * std::log10(loudPow + 1e-20);
        }
        const double thrEff = cur.autoThreshold ? loudDb + thrS : thrS;
        // detection band + level
        double target[2] = {0, 0}, det[2] = {0, 0};
        for (int c = 0; c < wc; ++c) {
            double v = hp2[c].hp(hp1[c].hp(d[c]));
            v = lp2[c].lp(lp1[c].lp(v));
            if (vocal) v = levelAlign[c].process(v, vocalDelay);   // align the level with the analysis frames
            det[c] = v;
            env[c] = std::max(std::abs(v), env[c] * peakDecay);
            scPeak = std::max(scPeak, std::abs(v));
            const double over = linToDb(env[c]) - thrEff;
            if (kTune.satDb > 0) {   // calibrated law: a fraction of Range growing with the (soft-knee) overshoot
                const double W = kTune.kneeDb, ok = W > 0 && std::abs(over) <= W / 2 ? (over + W / 2) * (over + W / 2) / (2 * W) : std::max(0.0, over);
                target[c] = std::min(rangeS, rangeS * kTune.rangeScale * (1.0 - std::exp(-ok / kTune.satDb))) * typeAmt;   // never more than Range
            } else target[c] = std::clamp(over, 0.0, rangeS) * typeAmt;   // limiter-like, reduction = overshoot (<= range)
            if (vocal) {                                   // only where sibilance is likely
                const double t = std::clamp((sibL - kTune.sibLo) / kTune.sibSpan, 0.0, 1.0);
                target[c] *= t * t * (3 - 2 * t);
            }
        }
        if (learnLeft > 0) {
            if (sibL > 0.6) learnHist[size_t(std::clamp(int(linToDb(std::max(env[0], env[1])) + 90.0), 0, 89))]++;
            if (--learnLeft % 4800 == 0) learnProgressPct.store(int(100 - 100 * learnLeft / std::max(1L, learnTotal)));
            if (learnLeft == 0) {
                sib.learning = false;
                const double fr = double(std::max(1L, sib.learnFrames));
                for (size_t k = 0; k < learnSpec.size(); ++k) learnSpec[k] = float(sib.learnAcc[k] / fr);
                learnResult = suggestFromLearn(learnSpec.data(), sib.bins(), sib.binHz(), learnHist.data(), 90, sib.learnFrames);
                learnReadyCount.fetch_add(1);
            }
        }
        // Mid/Side: only the selected component is processed
        if (ms) { if (cur.stereoMode == StereoMode::Mid) target[1] = 0; else target[0] = 0; }
        // stereo link (L/R only)
        if (stereo && !ms) {
            const double mx = std::max(target[0], target[1]);
            for (int c = 0; c < 2; ++c) target[c] = link * mx + (1 - link) * target[c];
        }
        double gain[2] = {1, 1};
        for (int c = 0; c < wc; ++c) {
            // lookahead: the reduction target is "seen" lookahead samples early
            const double t = smax[c].process(target[c], lookahead);
            if (t > grCur[c]) { grCur[c] += attCoef * (t - grCur[c]); activeSamples[c] += 1; }
            else {
                // program-dependent release: short sibilants release fast, long ones slower (20..200 ms)
                if (activeSamples[c] > 0) {
                    const double relMs = std::clamp(kTune.relMinMs + kTune.relPerActive * activeSamples[c] * 1000.0 / fs, kTune.relMinMs, kTune.relMaxMs);
                    relCoef[c] = 1.0 - std::exp(-1.0 / (relMs * 1e-3 * fs));
                    activeSamples[c] = 0;
                }
                double rc = relCoef[c];
                // Single Vocal: once the voice is voiced again, let go quickly (5 ms) instead of the program release
                if (cur.mode == DetectMode::SingleVocal && sibL < kTune.sibLo) rc = std::max(rc, fastRel);
                grCur[c] += rc * (t - grCur[c]);
            }
            gain[c] = dbToLin(-grCur[c]);
        }
        // delayed audio, (split) gain, oversampling, listen modes
        const bool split = cur.processing == Processing::Split;
        const bool spec = cur.processing == Processing::Spectral;
        const int D = split ? (firLen - 1) / 2 : 0;
        const int osf = cur.oversampling;
        double y[2] = {0, 0}, xd[2] = {0, 0};
        if (split) { firPos = (firPos == 0 ? firLen : firPos) - 1; }
        for (int c = 0; c < wc; ++c) {
            double band = split ? firProcess(c, x[c]) : 0.0;     // delayed by D
            const double xa = audioDelay[c].process(x[c], preDelay + D);
            const double bd = split ? bandDelay[c].process(band, preDelay) : 0.0;
            const double gd = gainDelay[c].process(gain[c], D + gainExtra);
            const double dd = detDelay[c].process(det[c], laFixed + D);  // det is already vocal-aligned
            double wet;
            if (spec) {
                // spectral: the reduction is distributed over the bins carrying the sibilant energy
                wet = spectral[c].process(xa, -20.0 * std::log10(std::max(gd, 1e-9)), hpS, lpS);
                xd[c] = dryOs[c].process(xa, spectral[c].latency());
            } else if (osf == 0) {
                wet = split ? (xa - bd) + bd * gd : xa * gd;
                xd[c] = xa;
            } else {
                // run the gain multiplication at 2x/4x; every path goes through the same resampler chain
                double ua[4], ub[4], ug[4], t2a[2], t2b[2], t2g[2];
                const double inA = split ? xa - bd : xa, inB = split ? bd : xa;
                upA1[c].upsample(&inA, t2a, 1); upB1[c].upsample(&inB, t2b, 1); upG1[c].upsample(&gd, t2g, 1);
                int m = 2;
                if (osf == 2) {
                    for (int k = 0; k < 2; ++k) { t2a[k] = osAlign[c][0].process(t2a[k], 1); t2b[k] = osAlign[c][1].process(t2b[k], 1); t2g[k] = osAlign[c][2].process(t2g[k], 1); }
                    upA2[c].upsample(t2a, ua, 2); upB2[c].upsample(t2b, ub, 2); upG2[c].upsample(t2g, ug, 2); m = 4;
                } else { for (int k = 0; k < 2; ++k) { ua[k] = t2a[k]; ub[k] = t2b[k]; ug[k] = t2g[k]; } }
                double prod[4];
                for (int k = 0; k < m; ++k) prod[k] = split ? ua[k] + ub[k] * ug[k] : ua[k] * ug[k];
                if (osf == 2) { double t[2]; dn2[c].downsample(prod, t, 2); dn1[c].downsample(t, &wet, 1); }
                else dn1[c].downsample(prod, &wet, 1);
                xd[c] = dryOs[c].process(xa, osLatency[osf]);   // dry reference aligned with the resampler latency
            }
            const double ddA = spec ? detOs[c].process(dd, spectral[c].latency()) : (osf == 0 ? dd : detOs[c].process(dd, osLatency[osf]));
            y[c] = wet;
            if (cur.listen == Listen::Trigger) y[c] = ddA;
            else if (cur.listen == Listen::Delta) y[c] = xd[c] - y[c];
        }
        if (!stereo) { y[1] = 0; xd[1] = 0; }
        if (ms) {
            const double l = y[0] + y[1], r = y[0] - y[1]; y[0] = l; y[1] = r;
            const double dl = xd[0] + xd[1], dr = xd[0] - xd[1]; xd[0] = dl; xd[1] = dr;
        }
        for (int c = 0; c < (stereo ? 2 : 1); ++c) {
            const double outv = (1 - bypassMix) * outS * y[c] + bypassMix * xd[c];
            io[c][i] = T(outv);
        }
        // metering / display
        const double gr = std::max(grCur[0], wc > 1 ? grCur[1] : 0.0);
        const float ip = float(std::max(std::abs(xd[0]), std::abs(xd[1])));
        const float op = float(std::max(std::abs(double(io[0][i])), stereo ? std::abs(double(io[1][i])) : 0.0));
        acc.inPeak = std::max(acc.inPeak, ip); acc.outPeak = std::max(acc.outPeak, op);
        blkIn = std::max(blkIn, ip); blkOut = std::max(blkOut, op);
        acc.grDb = std::max(acc.grDb, float(gr));
        // event statistics: one event = reduction above 1 dB until it falls below 0.5 dB
        if (!inEvent && gr > 1.0) { inEvent = true; eventPeak = gr; }
        else if (inEvent) {
            eventPeak = std::max(eventPeak, gr);
            if (gr < 0.5) { inEvent = false; acc.eventDb = std::max(acc.eventDb, float(eventPeak)); eventCount.fetch_add(1, std::memory_order_relaxed); }
        }
        acc.sibilance = std::max(acc.sibilance, float(vocal ? sibL : 0.0));
        acc.detectDb = std::max(acc.detectDb, float(linToDb(std::max(env[0], env[1]))));
        if (++dispCount >= dispLen) { display.push(acc); dispCount = 0; acc = {}; acc.detectDb = -120; }
        meterGrDb.store(float(gr), std::memory_order_relaxed);
    }
    meterDetectDb.store(float(linToDb(std::max(env[0], env[1]))), std::memory_order_relaxed);
    meterSidechainDb.store(float(linToDb(scPeak)), std::memory_order_relaxed);
    meterInDb.store(float(linToDb(blkIn)), std::memory_order_relaxed);
    meterOutDb.store(float(linToDb(blkOut)), std::memory_order_relaxed);
    meterLoudnessDb.store(float(loudDb), std::memory_order_relaxed);
}

template void EssEngine::processT<float>(float* const*, int, int, const float* const*, int) noexcept;
template void EssEngine::processT<double>(double* const*, int, int, const double* const*, int) noexcept;

} // namespace ess

namespace ess {
LearnSuggestion suggestFromLearn(const float* spec, int bins, double binHz, const int* hist, int histSize, long frames) {
    LearnSuggestion s; s.frames = frames;
    if (frames < 10) return s;
    const int k0 = std::max(1, int(1500.0 / binHz)), k1 = std::min(bins, int(20000.0 / binHz));
    double tot = 0; for (int k = k0; k <= k1; ++k) tot += spec[k];
    if (tot <= 0) return s;
    double acc = 0; int kLo = k0, kHi = k1; bool lo = false;
    for (int k = k0; k <= k1; ++k) {
        acc += spec[k];
        if (!lo && acc >= 0.10 * tot) { kLo = k; lo = true; }
        if (acc >= 0.97 * tot) { kHi = k; break; }
    }
    s.hpHz = std::clamp(0.9 * kLo * binHz, 2000.0, 18000.0);
    s.lpHz = std::clamp(1.1 * kHi * binHz, s.hpHz * 1.5, 20000.0);
    if (s.lpHz > 15000.0) s.lpHz = 20000.0;
    // threshold: 6 dB below the median sibilant detection level
    long n = 0; for (int i = 0; i < histSize; ++i) n += hist[i];
    if (n > 0) { long c = 0; int med = 0; for (int i = 0; i < histSize; ++i) { c += hist[i]; if (c * 2 >= n) { med = i; break; } } s.thresholdDb = std::clamp(med - 90.0 - 6.0, -80.0, 0.0); }
    s.valid = true;
    return s;
}
} // namespace ess
