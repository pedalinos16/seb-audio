#include "MaskEngine.h"
#include <algorithm>
#include <numbers>

namespace maskcore {
namespace {
int nextPow2(int n) { int p = 1; while (p < n) p <<= 1; return p; }
int log2i(int n) { int o = 0; while ((1 << o) < n) ++o; return o; }
} // namespace

// ==== ExcitationAnalyzer ==============================================================================================
void ExcitationAnalyzer::prepare(double sampleRate, const MaskTuning& t) {
    tune = t; fs = sampleRate;
    (void)omeDbFast(1000.0);   // builds the transfer-function tables here, not on the audio thread
    H = std::max(1, int(std::lround(fs * t.hopMs / 1000.0)));
    calib = dbToPow(t.fullScaleSineDbSpl + 10.0 * std::log10(2.0));   // mean square 0.5 <-> full-scale sine SPL
    MaskTuning tt = t; tt.numChannels = std::min(t.numChannels, kFrameChannels);
    tune = tt;
    exc.init(tt, fs / 2);
    res.clear();
    int maxL = 0, totalBins = 0;
    for (int r = 0; r < 6; ++r) {
        const double lo = t.resEdgesHz[r], hi = std::min(t.resEdgesHz[r + 1], fs / 2);
        if (lo >= fs / 2) break;
        Res R;
        R.L = std::max(16, 2 * int(std::lround(fs * t.resWindowMs[r] / 2000.0)));
        R.N = nextPow2(R.L);
        // bins are analysed with a margin of 3 bins and assigned by their reassigned frequency, so that the main lobe
        // of a tone near a band edge is not split between two resolutions
        R.lo = r == 0 ? 0.0 : lo; R.hi = hi >= fs / 2 ? 1e9 : hi;
        const int margin = t.reassign ? 3 : 0;
        R.k0 = std::max(1, int(std::ceil(lo * R.N / fs)) - margin);
        R.k1 = hi >= fs / 2 ? R.N / 2 : std::min(R.N / 2, int(std::ceil(hi * R.N / fs)) + margin);
        if (R.k1 <= R.k0) continue;
        R.fft = std::make_unique<Fft>(log2i(R.N));
        R.w.resize(size_t(R.L)); R.dw.resize(size_t(R.L));
        double s2 = 0;
        for (int n = 0; n < R.L; ++n) {
            const double ph = 2.0 * std::numbers::pi * n / R.L;
            R.w[size_t(n)] = 0.5 - 0.5 * std::cos(ph);
            R.dw[size_t(n)] = std::numbers::pi / R.L * std::sin(ph);   // d w / d n
            s2 += R.w[size_t(n)] * R.w[size_t(n)];
        }
        R.norm = 2.0 / (double(R.N) * s2);
        R.bre.assign(size_t(R.N), 0.0); R.bim.assign(size_t(R.N), 0.0);
        R.every = std::max(1, R.L / (4 * H));
        R.D = std::max(1, int(std::lround(double(R.L) / (H * R.every))));
        R.comps.reserve(size_t(R.k1 - R.k0 + 2));
        R.hist.assign(size_t((R.D + 1) * (R.k1 - R.k0)), {});
        maxL = std::max(maxL, R.L);
        totalBins += R.k1 - R.k0;
        res.push_back(std::move(R));
    }
    halfMax = maxL / 2;
    const int rs = nextPow2(maxL + H + 2);
    ring.assign(size_t(rs), 0.0f); ringMask = rs - 1;
    comps.reserve(size_t(totalBins + 8));
    const int nch = exc.channels();
    E.assign(size_t(nch), 0); ton.assign(size_t(nch), 0); tonS.assign(size_t(nch), 0);
    tonA = 1.0 - std::exp(-H / (t.tonalityTauMs * fs / 1000.0));
    reset();
}

void ExcitationAnalyzer::reset() noexcept {
    std::fill(ring.begin(), ring.end(), 0.0f);
    for (auto& R : res) {
        R.histPos = 0; R.histCount = 0; R.phase = 0; R.comps.clear(); R.level = 0;
        std::fill(R.hist.begin(), R.hist.end(), std::complex<double>{});
    }
    std::fill(tonS.begin(), tonS.end(), 0.0);
    total = 0; nextCentre = 0;
}

int ExcitationAnalyzer::process(const float* x, int n, AnalysisFrame* out, int maxOut) noexcept {
    int produced = 0;
    for (int i = 0; i < n; ++i) {
        ring[size_t(total & ringMask)] = x[i];
        ++total;
        if (total >= nextCentre + halfMax) {
            if (produced < maxOut) analyse(nextCentre, out[produced++]);
            nextCentre += H;
        }
    }
    return produced;
}

void ExcitationAnalyzer::updateResolution(Res& R, int64_t centre) noexcept {
    const double twoPi = 2.0 * std::numbers::pi;
    R.comps.clear(); R.level = 0;
    const int64_t start = centre - R.L / 2;
    for (int n = 0; n < R.L; ++n) {
        const int64_t s = start + n;
        const double v = s >= 0 ? double(ring[size_t(s & ringMask)]) : 0.0;
        R.bre[size_t(n)] = v * R.w[size_t(n)]; R.bim[size_t(n)] = v * R.dw[size_t(n)];
    }
    std::fill(R.bre.begin() + R.L, R.bre.end(), 0.0); std::fill(R.bim.begin() + R.L, R.bim.end(), 0.0);
    R.fft->forward(R.bre.data(), R.bim.data());
    const int nb = R.k1 - R.k0;
    const bool haveHist = R.histCount >= R.D;
    const int oldRow = ((R.histPos - R.D) % (R.D + 1) + (R.D + 1)) % (R.D + 1);
    const double binHz = fs / R.N, maxShift = 2.0 * fs / R.L;
    for (int k = R.k0; k < R.k1; ++k) {
        // split the packed transform of (x w) + j (x dw)
        const double ar = R.bre[size_t(k)], ai = R.bim[size_t(k)];
        const double br = R.bre[size_t(R.N - k)], bi = -R.bim[size_t(R.N - k)];   // conj(Z_{N-k})
        const double hr = 0.5 * (ar + br), hi = 0.5 * (ai + bi);                   // X_w
        const double dr = 0.5 * (ai - bi), di = -0.5 * (ar - br);                  // X_dw = -j (Z_k - conj Z_{N-k}) / 2
        const double m2 = hr * hr + hi * hi;
        R.hist[size_t(R.histPos * nb + (k - R.k0))] = {hr, hi};
        const double P = R.norm * m2;
        const double fk = k * binHz;
        double fh = fk;
        if (tune.reassign && m2 > 1e-300) {
            const double d = (di * hr - dr * hi) / m2;   // Im(X_dw conj X_w) / |X_w|^2, rad/sample
            fh = std::clamp(fk - d * fs / twoPi, fk - maxShift, fk + maxShift);
        }
        if (fh <= 0 || fh < R.lo || fh >= R.hi) continue;
        // unpredictability c (0 = perfectly predicted = tonal); averaged per channel, mapped to tonality later
        double c = 1.0;
        if (haveHist) {
            const auto old = R.hist[size_t(oldRow * nb + (k - R.k0))];
            const double ph = twoPi * fh * R.D * R.every * H / fs, cr = std::cos(ph), ci = std::sin(ph);
            const double pr = old.real() * cr - old.imag() * ci, pi = old.real() * ci + old.imag() * cr;
            const double er = hr - pr, ei = hi - pi;
            c = std::sqrt(er * er + ei * ei) / (std::sqrt(m2) + std::sqrt(pr * pr + pi * pi) + 1e-300);
        }
        const double ff = P * calib;
        R.level += ff;
        const double I = ff * dbToPow(omeDbFast(fh, diffuse));
        if (I > 1e-4) R.comps.push_back({fh, I, c});
    }
    R.histPos = (R.histPos + 1) % (R.D + 1);
    ++R.histCount;
}

void ExcitationAnalyzer::analyse(int64_t centre, AnalysisFrame& f) noexcept {
    comps.clear();
    double level = 0;
    for (auto& R : res) {
        if (R.phase++ % R.every == 0) updateResolution(R, centre);
        for (const auto& c : R.comps) comps.push_back(c);
        level += R.level;
    }
    // reassignment can swap neighbours: insertion sort (nearly sorted)
    for (size_t i = 1; i < comps.size(); ++i) {
        const Component c = comps[i]; size_t j = i;
        while (j > 0 && comps[j - 1].f > c.f) { comps[j] = comps[j - 1]; --j; }
        comps[j] = c;
    }
    const int nch = exc.channels();
    exc.excite(comps.data(), int(comps.size()), E.data(), ton.data());
    f.pos = centre; f.nch = nch; f.levelDb = float(powToDb(level));
    for (int i = 0; i < nch; ++i) {
        const double tn = E[size_t(i)] > 0
            ? std::clamp((tune.cNoise - ton[size_t(i)]) / (tune.cNoise - tune.cTone), 0.0, 1.0) : 0.0;
        tonS[size_t(i)] += tonA * (tn - tonS[size_t(i)]);
        f.E[i] = float(E[size_t(i)]);
        f.tonality[i] = float(tonS[size_t(i)]);
    }
}

// ==== MaskingEvaluator ===============================================================================================
void MaskingEvaluator::prepare(const MaskTuning& t, double sampleRate, int hopSamples, double earFactor) {
    tune = t; tune.numChannels = std::min(t.numChannels, kFrameChannels);
    exc.init(tune, sampleRate / 2);
    phonTab.init(exc, tune);
    nch = exc.channels(); ear = earFactor;
    detOffset = earFactor > 1.5 ? t.dioticDetectionDb : 0.0;
    hopMs = 1000.0 * hopSamples / sampleRate;
    B = std::max(0, int(std::ceil(t.bwdLookaheadMs / hopMs - 1e-9)));
    F = std::max(1, int(std::floor(std::pow(10.0, t.fwdB) / hopMs)));
    histLen = F + B + 1;
    mHist.assign(size_t(histLen * nch), 0); tHist.assign(size_t(histLen * nch), 0);
    mTonHist.assign(size_t(histLen * nch), 0); posHist.assign(size_t(histLen), 0);
    fwdW.assign(size_t(F + 1), 0); bwdW.assign(size_t(B + 1), 0);
    for (int k = 1; k <= F; ++k) fwdW[size_t(k)] = std::max(0.0, t.fwdA * (t.fwdB - std::log10(k * hopMs)));
    for (int k = 1; k <= B; ++k) bwdW[size_t(k)] = std::max(0.0, t.bwdA * (t.bwdB - std::log10(k * hopMs)));
    auto coef = [&](double ms) { return 1.0 - std::exp(-hopMs / ms); };
    aStA = coef(t.stlAttackMs); aStR = coef(t.stlReleaseMs); aLtA = coef(t.ltlAttackMs); aLtR = coef(t.ltlReleaseMs);
    nTs.assign(size_t(nch), 0); nPs.assign(size_t(nch), 0);
    reset();
}

void MaskingEvaluator::reset() noexcept {
    std::fill(mHist.begin(), mHist.end(), -100.0f); std::fill(tHist.begin(), tHist.end(), 0.0f);
    std::fill(mTonHist.begin(), mTonHist.end(), 0.0f);
    std::fill(nTs.begin(), nTs.end(), 0.0); std::fill(nPs.begin(), nPs.end(), 0.0);
    histPos = 0; count = 0; stlT = stlP = ltlT = ltlP = 0;
}

bool MaskingEvaluator::push(const AnalysisFrame& tg, const AnalysisFrame* const* mk, int nm, EvalFrame& out) noexcept {
    // store: target excitation (linear), masker excitation as sensation level re E_THRQ (dB) and tonality
    float* th = &tHist[size_t(histPos * nch)];
    float* mh = &mHist[size_t(histPos * nch)];
    float* mt = &mTonHist[size_t(histPos * nch)];
    for (int i = 0; i < nch; ++i) {
        th[i] = i < tg.nch ? tg.E[i] : 0.0f;
        double e = 0, et = 0;
        for (int m = 0; m < nm; ++m)
            if (mk[m] && i < mk[m]->nch) { e += mk[m]->E[i]; et += double(mk[m]->E[i]) * mk[m]->tonality[i]; }
        mh[i] = float(powToDb(e / exc.law(i).eThrq, -100.0));
        mt[i] = e > 0 ? float(et / e) : 0.0f;
    }
    posHist[size_t(histPos)] = tg.pos;
    histPos = (histPos + 1) % histLen;
    ++count;
    if (count <= B) return false;

    auto row = [&](int rel) { return ((histPos - 1 - B + rel) % histLen + histLen) % histLen; };   // rel 0 = evaluated
    const int e0 = row(0);
    const int maxFwd = std::min(F, count - 1 - B);
    out.pos = posHist[size_t(e0)]; out.nch = nch;
    double lt = 0, lp = 0;
    if (levelModel) {
        // ---- Level model: calibration-free (ratios only), no absolute threshold, no temporal masking ----
        double tMax = 0; for (int i = 0; i < nch; ++i) tMax = std::max(tMax, double(tHist[size_t(e0 * nch + i)]));
        const double floorE = tMax * 1e-6;   // bands more than 60 dB below the target's strongest band are ignored
        const double off = dbToPow(tune.levelModelOffsetDb);
        for (int i = 0; i < nch; ++i) {
            const auto& law = exc.law(i);
            const double eT = tHist[size_t(e0 * nch + i)];
            const double slNow = mHist[size_t(e0 * nch + i)];
            const double eM = slNow > -99.0 ? law.eThrq * dbToPow(slNow) : 0.0;
            const bool present = eT > floorE && eT > 0;
            const double nA = present ? std::pow(eT, 0.2) : 0.0;            // relative loudness weight (scale-free)
            const double r = present ? off * eM / eT : 0.0;                  // masker-to-target ratio
            const double nP = nA / (1.0 + r);                                // audible fraction 1 / (1 + r)
            auto& sT = nTs[size_t(i)]; sT += (nA > sT ? aStA : aStR) * (nA - sT);
            auto& sP = nPs[size_t(i)]; sP += (nP > sP ? aStA : aStR) * (nP - sP);
            const double loss = sT > 1e-9 && sP > 1e-12 ? std::clamp(10.0 * std::log10(sT / sP), 0.0, 60.0) : 0.0;
            out.targetDb[i] = float(powToDb(eT)); out.maskerDb[i] = float(powToDb(eM));
            out.thresholdDb[i] = float(powToDb(eM * off));
            out.marginDb[i] = float(powToDb(eT, -200.0) - powToDb(eM * off, -200.0));
            out.nAlone[i] = float(sT); out.nPartial[i] = float(sP); out.lossDb[i] = float(present ? loss : 0.0);
            out.maskerTonality[i] = float(mTonHist[size_t(e0 * nch + i)]);
            lt += nA * exc.loudWeight(i); lp += nP * exc.loudWeight(i);
        }
    } else
    for (int i = 0; i < nch; ++i) {
        const auto& law = exc.law(i);
        const double eT = tHist[size_t(e0 * nch + i)];
        const double slNow = mHist[size_t(e0 * nch + i)];
        const double eM = slNow > -99.0 ? law.eThrq * dbToPow(slNow) : 0.0;
        double mf = 0, mb = 0;
        for (int k = 1; k <= maxFwd; ++k) {
            const double sl = mHist[size_t(row(-k) * nch + i)];
            if (sl > tune.fwdC) mf = std::max(mf, fwdW[size_t(k)] * (sl - tune.fwdC));
        }
        for (int k = 1; k <= B; ++k) {
            const double sl = mHist[size_t(row(k) * nch + i)];
            if (sl > tune.bwdC) mb = std::max(mb, bwdW[size_t(k)] * (sl - tune.bwdC));
        }
        const double ton = mTonHist[size_t(e0 * nch + i)];
        const double eTemp = law.eThrq * ((mf > 0 ? dbToPow(mf) - 1.0 : 0.0) + (mb > 0 ? dbToPow(mb) - 1.0 : 0.0));
        const double kt = law.K * dbToPow(-ton * tune.tonalOffsetDb);
        const double eThrn = kt * eM + eTemp + law.eThrq;
        const double eDetect = eThrn - law.eThrq * (1.0 - dbToPow(-detOffset));   // audibility (diotic advantage)
        const double nA = law.specific(eT, tune);
        const double nP = law.partial(eT, eM, eThrn, tune);
        auto& sT = nTs[size_t(i)]; sT += (nA > sT ? aStA : aStR) * (nA - sT);
        auto& sP = nPs[size_t(i)]; sP += (nP > sP ? aStA : aStR) * (nP - sP);
        double loss = 0;
        if (sT > 1e-6 && eT > law.eThrq) {   // only where the target is audible on its own
            if (sP <= 1e-9) loss = 60.0;
            else loss = std::clamp(10.0 * std::log10(law.inverseSpecific(sT, tune) / law.inverseSpecific(sP, tune)), 0.0, 60.0);
        }
        out.targetDb[i] = float(powToDb(eT));
        out.maskerDb[i] = float(powToDb(eM));
        out.thresholdDb[i] = float(powToDb(eDetect));
        out.marginDb[i] = float(powToDb(eT, -200.0) - powToDb(eDetect, -200.0));
        out.nAlone[i] = float(sT); out.nPartial[i] = float(sP); out.lossDb[i] = float(loss);
        out.maskerTonality[i] = float(ton);
        lt += nA * exc.loudWeight(i); lp += nP * exc.loudWeight(i);
    }
    lt *= ear; lp *= ear;
    stlT += (lt > stlT ? aStA : aStR) * (lt - stlT);
    stlP += (lp > stlP ? aStA : aStR) * (lp - stlP);
    ltlT += (stlT > ltlT ? aLtA : aLtR) * (stlT - ltlT);
    ltlP += (stlP > ltlP ? aLtA : aLtR) * (stlP - ltlP);
    out.loudAlone = float(lt); out.loudPartial = float(lp);
    out.stlAlone = float(stlT); out.stlPartial = float(stlP); out.ltlAlone = float(ltlT); out.ltlPartial = float(ltlP);
    out.phonAlone = float(phonTab.phonFromSone(stlT)); out.phonPartial = float(phonTab.phonFromSone(stlP));
    out.lossPercent = stlT > 1e-4 ? float(std::clamp(100.0 * (1.0 - stlP / stlT), 0.0, 100.0)) : 0.0f;
    out.lossPhon = stlT > 1e-4 ? std::max(0.0f, out.phonAlone - out.phonPartial) : 0.0f;
    return true;
}

} // namespace maskcore
