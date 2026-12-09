#include "Auditory.h"
#include <algorithm>

namespace maskcore {
namespace {
// ANSI S3.4-2007 Table 1 frequencies and the free-field (frontal) outer-ear and middle-ear transfer functions [dB]
constexpr int kOmeN = 40;
constexpr double kOmeF[kOmeN] = {20, 25, 31.5, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 750, 800,
    1000, 1250, 1500, 1600, 2000, 2500, 3000, 3150, 4000, 5000, 6000, 6300, 8000, 9000, 10000, 11200, 12500, 14000,
    15000, 16000, 18000, 20000};
constexpr double kFreeField[kOmeN] = {0, 0, 0, 0, 0, 0, 0, 0, 0.1, 0.3, 0.5, 0.9, 1.4, 1.6, 1.7, 2.5, 2.7, 2.6, 2.6, 3.2,
    5.2, 6.6, 12, 16.8, 15.3, 15.2, 14.2, 10.7, 7.1, 6.4, 1.8, -0.9, -1.6, 1.9, 4.9, 2, -2, 2.5, 2.5, 2.5};
// diffuse-field outer-ear transfer of ANSI S3.4-2007 (used for headphones: diffuse-field equalised headphones)
constexpr double kDiffuse[kOmeN] = {0, 0, 0, 0, 0, 0, 0, 0, 0.1, 0.3, 0.4, 0.5, 1, 1.6, 1.7, 2.2, 2.7, 2.9, 3.8, 5.3, 6.8,
    7.2, 10.2, 14.9, 14.5, 14.4, 12.7, 10.8, 8.9, 8.7, 8.5, 6.2, 5, 4.5, 4, 3.3, 2.6, 2, 2, 2};
constexpr double kMiddleEar[kOmeN] = {-39.6, -32, -25.85, -21.4, -18.5, -15.9, -14.1, -12.4, -11, -9.6, -8.3, -7.4,
    -6.2, -4.8, -3.8, -3.3, -2.9, -2.6, -2.6, -4.5, -5.4, -6.1, -8.5, -10.4, -7.3, -7, -6.6, -7, -9.2, -10.2, -12.2,
    -10.8, -10.1, -12.7, -15, -18.2, -23.8, -32.3, -45.5, -50};
// internal excitation at threshold below 500 Hz (Moore, Glasberg & Baer 1997, Table / ANSI S3.4-2007) [dB]
constexpr int kThrN = 11;
constexpr double kThrF[kThrN] = {50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500};
constexpr double kThrDb[kThrN] = {28.18, 23.90, 19.20, 15.68, 12.67, 10.09, 8.08, 6.30, 5.30, 4.50, 3.73};

double interpLogF(const double* xf, const double* y, int n, double f) noexcept {
    if (f <= xf[0]) return y[0];
    if (f >= xf[n - 1]) return y[n - 1];
    int i = 0; while (xf[i + 1] < f) ++i;
    const double a = (std::log(f) - std::log(xf[i])) / (std::log(xf[i + 1]) - std::log(xf[i]));
    return y[i] + a * (y[i + 1] - y[i]);
}
// A and alpha as functions of the low-frequency gain G (dB <= 0): polynomial approximations of ANSI S3.4-2007 Table 4
double aOfG(double gdB) noexcept {
    if (gdB >= 0) return 4.72096;
    return -0.0000010706497192096045 * std::pow(gdB, 5) - 0.000060648487122230512 * std::pow(gdB, 4)
         - 0.0012047326575717733 * std::pow(gdB, 3) - 0.0068190417911848525 * gdB * gdB
         - 0.11847825641628305 * gdB + 4.7138722463497347;
}
double alphaOfG(double gdB) noexcept {
    if (gdB >= 0) return 0.2;
    return 0.000026864285714285498 * gdB * gdB - 0.0020023357142857231 * gdB + 0.19993107142857139;
}
} // namespace

double barkToHz(double z) noexcept {
    double lo = 0, hi = 30000;
    for (int i = 0; i < 60; ++i) { const double m = 0.5 * (lo + hi); (hzToBark(m) < z ? lo : hi) = m; }
    return 0.5 * (lo + hi);
}

double outerEarFreeFieldDb(double f) noexcept { return interpLogF(kOmeF, kFreeField, kOmeN, f); }

double outerEarDiffuseDb(double f) noexcept { return interpLogF(kOmeF, kDiffuse, kOmeN, f); }

double omeDbFast(double f, bool diffuse) noexcept {
    // 2048-point tables over log frequency 10 Hz .. 40 kHz (linear interpolation; max error < 0.01 dB vs. omeDb)
    static const std::vector<double> tabs[2] = { [] {
        std::vector<double> t(2049);
        for (int i = 0; i <= 2048; ++i) { const double ff = 10.0 * std::pow(4000.0, i / 2048.0); t[size_t(i)] = omeDb(ff); }
        return t; }(), [] {
        std::vector<double> t(2049);
        for (int i = 0; i <= 2048; ++i) { const double ff = 10.0 * std::pow(4000.0, i / 2048.0); t[size_t(i)] = omeDb(ff, true); }
        return t; }() };
    const auto& tab = tabs[diffuse ? 1 : 0];
    const double x = std::log(std::max(f, 10.0) / 10.0) / std::log(4000.0) * 2048.0;
    if (x >= 2048.0) return tab[2048];
    const int i = int(x); const double fr = x - i;
    return tab[size_t(i)] + fr * (tab[size_t(i) + 1] - tab[size_t(i)]);
}
double middleEarDb(double f) noexcept { return interpLogF(kOmeF, kMiddleEar, kOmeN, f); }

double eThrqDb(double f, const MaskTuning& t) noexcept {
    if (f >= 500) return t.eThrqDbHigh;
    return interpLogF(kThrF, kThrDb, kThrN, f) - kThrDb[kThrN - 1] + t.eThrqDbHigh;
}

double kDb(double f, const MaskTuning& t) noexcept {
    if (f >= 1000) return t.kHighDb;
    const double l = std::log10(std::max(f, 50.0));
    // polynomial fit of MGB97 Fig. 9 (equals -3 dB at 1 kHz)
    return 4.4683421395470813 * l * l * l * l - 49.680265975480935 * l * l * l + 212.89091871289099 * l * l
         - 418.88552055717832 * l + 317.07466358701885 + (t.kHighDb + 3.0);
}

void LoudnessChannel::init(double f, const MaskTuning& t) noexcept {
    fc = f;
    const double thr = eThrqDb(f, t);
    eThrq = dbToPow(thr);
    const double gdB = std::min(0.0, t.eThrqDbHigh - thr);
    G = dbToPow(gdB);
    A = gdB >= 0 ? 2.0 * dbToPow(t.eThrqDbHigh) : aOfG(gdB);
    alpha = gdB >= 0 ? t.alphaHigh : alphaOfG(gdB);
    K = dbToPow(kDb(f, t));
    AtoAlpha = std::pow(A, alpha);
    thrqTerm = std::pow(eThrq * G + A, alpha);
}

double LoudnessChannel::specific(double e, const MaskTuning& t) const noexcept {
    if (e <= 0) return 0.0;
    if (e > t.highLevelE) return t.C * std::pow(e / t.highLevelDiv, 0.2);
    const double mid = std::pow(G * e + A, alpha) - AtoAlpha;
    if (e >= eThrq) return t.C * mid;
    return t.C * std::pow(2.0 * e / (e + eThrq), t.lowExp) * mid;
}

double LoudnessChannel::inverseSpecific(double n, const MaskTuning& t) const noexcept {
    if (n <= 0) return 0.0;
    // closed form on the mid-level branch
    const double e = (std::pow(n / t.C + AtoAlpha, 1.0 / alpha) - A) / G;
    if (e >= eThrq && e <= t.highLevelE) return e;
    if (e > t.highLevelE) return t.highLevelDiv * std::pow(n / t.C, 5.0);
    double lo = -60, hi = 10.0 * std::log10(eThrq) + 0.01;   // low-level branch: bisection in dB
    for (int i = 0; i < 48; ++i) {
        const double m = 0.5 * (lo + hi);
        (specific(dbToPow(m), t) < n ? lo : hi) = m;
    }
    return dbToPow(0.5 * (lo + hi));
}

double LoudnessChannel::partial(double eSig, double eNoise, double eThrn, const MaskTuning& t) const noexcept {
    if (eSig <= 1e-10) return 0.0;
    const double eTot = eSig + eNoise;
    if (eTot > t.highLevelE) {
        const double C2 = t.C / std::pow(t.highLevelDiv, 0.2);
        if (eSig >= eThrn) {   // MGB97 eq. 19
            const double n = C2 * std::pow(eTot, 0.2)
                - C2 * (std::pow(eNoise + eThrn, 0.2) - thrqTerm + AtoAlpha) * std::pow(eThrn / eSig, t.plExp);
            return std::max(0.0, n);
        }
        // eq. 20
        const double den = std::pow(eNoise + eThrn, 0.2) - std::pow(eNoise, 0.2);
        if (den <= 0) return 0.0;
        return std::max(0.0, t.C * std::pow(2.0 * eSig / (eSig + eThrn), t.lowExp) * (thrqTerm - AtoAlpha) / den
                                 * (std::pow(eTot, 0.2) - std::pow(eNoise, 0.2)));
    }
    if (eSig >= eThrn) {   // eq. 17
        const double n = t.C * (std::pow(eTot * G + A, alpha) - AtoAlpha)
            - t.C * (std::pow(G * (eNoise + eThrn) + A, alpha) - thrqTerm) * std::pow(eThrn / eSig, t.plExp);
        return std::max(0.0, n);
    }
    // eq. 18
    const double den = std::pow((eNoise + eThrn) * G + A, alpha) - std::pow(eNoise * G + A, alpha);
    if (den <= 0) return 0.0;
    return std::max(0.0, t.C * std::pow(2.0 * eSig / (eSig + eThrn), t.lowExp) * (thrqTerm - AtoAlpha) / den
                             * (std::pow(eTot * G + A, alpha) - std::pow(eNoise * G + A, alpha)));
}

// ---- ExcitationBank --------------------------------------------------------------------------------------------------
void ExcitationBank::init(const MaskTuning& t, double /*nyquist*/) {
    tune = t;
    nch = std::min(t.numChannels, kMaxChannels);
    camLo = t.camLo; camStep = t.camStep; uMax = t.roexUMax; eFloor = dbToPow(t.excitationFloorDb);
    lw.assign(size_t(nch), 0);
    fcs.assign(size_t(nch), 0); pu.assign(size_t(nch), 0); puScale.assign(size_t(nch), 0); laws.assign(size_t(nch), {});
    pu1k = 4000.0 / erbHz(1000.0);
    for (int i = 0; i < nch; ++i) {
        const double f = camToHz(camLo + camStep * i);
        fcs[size_t(i)] = f;
        pu[size_t(i)] = 4.0 * f / erbHz(f);
        puScale[size_t(i)] = t.plSlope * pu[size_t(i)] / pu1k;
        laws[size_t(i)].init(f, t);
        const double cam = camLo + camStep * i;
        lw[size_t(i)] = (cam >= t.loudCamLo - 1e-9 && cam <= t.loudCamHi + 1e-9) ? camStep : 0.0;
    }
    lutScale = 64.0;
    const int n = int(uMax * lutScale) + 2;
    lut.assign(size_t(n), 0);
    for (int i = 0; i < n; ++i) { const double u = i / lutScale; lut[size_t(i)] = (1 + u) * std::exp(-u); }
    xdb.assign(4096, 0);
}

void ExcitationBank::componentLevels(const Component* c, int n, double* Xdb) const noexcept {
    // level of the input in one ERB around each component (ANSI S3.4-2007 uses a symmetric roex filter of the same
    // equivalent rectangular bandwidth; a rectangular ERB window gives the same value for tones and for smooth
    // spectra and costs O(n) with two pointers)
    int lo = 0, hi = 0; double sum = 0;
    for (int j = 0; j < n; ++j) {
        const double half = 0.5 * erbHz(c[j].f), fMin = c[j].f - half, fMax = c[j].f + half;
        while (hi < n && c[hi].f <= fMax) sum += c[hi++].I;
        while (lo < hi && c[lo].f < fMin) sum -= c[lo++].I;
        Xdb[j] = powToDb(std::max(sum, c[j].I));
    }
}

void ExcitationBank::excite(const Component* c, int n, double* E, double* tonal) const noexcept {
    const int nn = std::min(n, int(xdb.size()));
    componentLevels(c, nn, xdb.data());
    double et[kMaxChannels];
    for (int i = 0; i < nch; ++i) { E[i] = 0; et[i] = 0; }
    // component-outer loop: each component only touches the channels its roex weights reach (weights are monotonic
    // in the channel distance on both sides, so the loops stop at uMax)
    for (int m = 0; m < nn; ++m) {
        const double fm = c[m].f, I = c[m].I, ton = c[m].tonality, dX = levelIndependent ? 0.0 : xdb[size_t(m)] - tune.plRefDb;
        int i0 = int(std::ceil((hzToCam(fm) - camLo) / camStep - 1e-12));
        i0 = std::clamp(i0, 0, nch);
        for (int i = i0; i < nch; ++i) {   // filters at or above the component: lower skirt, level dependent
            const double f0 = fcs[size_t(i)], g = (f0 - fm) / f0;
            const double p = std::max(tune.plMin, pu[size_t(i)] - puScale[size_t(i)] * dX);
            const double v = I * roex(p * g);
            if (v < eFloor) break;   // weights fall monotonically with distance
            E[i] += v; et[i] += v * ton;
        }
        for (int i = i0 - 1; i >= 0; --i) {   // filters below the component: upper skirt
            const double f0 = fcs[size_t(i)], g = (fm - f0) / f0;
            if (g > tune.gMaxUpper) break;
            const double v = I * roex(pu[size_t(i)] * g);
            if (v < eFloor) break;
            E[i] += v; et[i] += v * ton;
        }
    }
    if (tonal) for (int i = 0; i < nch; ++i) tonal[i] = E[i] > 0 ? et[i] / E[i] : 0.0;
}

// ---- BarkBank ----------------------------------------------------------------------------------------------------------
void BarkBank::init(const MaskTuning& t, double /*nyquist*/) {
    tune = t; zStep = t.barkStep; zLo = 0.5 * zStep;
    nch = std::min(kMaxBark, int(std::floor((24.9 - zLo) / zStep)) + 1);
    fcs.assign(size_t(nch), 0); lTq.assign(size_t(nch), 0);
    for (int i = 0; i < nch; ++i) { fcs[size_t(i)] = barkToHz(zc(i)); lTq[size_t(i)] = eThrqDb(fcs[size_t(i)], t); }
}

void BarkBank::excite(const Component* c, int n, double* Edb) const noexcept {
    for (int i = 0; i < nch; ++i) {
        const double z = zc(i);
        double e = 0;
        for (int m = 0; m < n; ++m) {
            if (c[m].I <= 0) continue;
            const double zm = hzToBark(c[m].f), lm = 10.0 * std::log10(c[m].I);
            const double dz = z - zm;
            double att = 0;
            if (dz < -0.5) att = tune.barkLowerSlope * (dz + 0.5);   // below the masker band (negative dB)
            else if (dz > 0.5) {
                const double su = std::min(0.0, tune.barkUpperBase + tune.barkUpperFreq / std::max(c[m].f, 20.0)
                                                   + tune.barkUpperLevel * lm);
                att = su * (dz - 0.5);
            }
            if (att > -120) e += c[m].I * dbToPow(att);
        }
        Edb[i] = powToDb(e);
    }
}

double BarkBank::specific(int i, double eDb) const noexcept {
    const double ltq = lTq[size_t(i)];
    const double v = std::pow(1.0 - tune.zwickerS + tune.zwickerS * dbToPow(eDb - ltq), tune.zwickerExp) - 1.0;
    return v > 0 ? tune.zwickerScale * std::pow(10.0, tune.zwickerExp * 0.1 * ltq) * v : 0.0;
}

// ---- steady state ------------------------------------------------------------------------------------------------------
void freeFieldToCochlea(const double* f, const double* db, const double* ton, int n, std::vector<Component>& out) {
    out.clear();
    for (int i = 0; i < n; ++i) out.push_back({f[i], dbToPow(db[i] + omeDb(f[i])), ton ? ton[i] : 0.0});
    std::sort(out.begin(), out.end(), [](const Component& a, const Component& b) { return a.f < b.f; });
}

double steadyLoudness(const ExcitationBank& bank, const MaskTuning& t, const std::vector<Component>& comps,
                      double* E, double* Ns) {
    double e[kMaxChannels];
    bank.excite(comps.data(), int(comps.size()), e, nullptr);
    double sum = 0;
    for (int i = 0; i < bank.channels(); ++i) {
        const double s = bank.law(i).specific(e[i], t);
        if (E) E[i] = e[i];
        if (Ns) Ns[i] = s;
        sum += s * bank.loudWeight(i);
    }
    return 2.0 * sum;   // diotic: both ears
}

void PhonTable::init(const ExcitationBank& bank, const MaskTuning& t) {
    lv.clear(); sn.clear();
    std::vector<Component> c;
    for (double l = -10; l <= 130.01; l += 0.5) {
        const double f = 1000, ton = 1;
        freeFieldToCochlea(&f, &l, &ton, 1, c);
        lv.push_back(l); sn.push_back(steadyLoudness(bank, t, c));
    }
}

double PhonTable::phonFromSone(double s) const noexcept {
    if (sn.empty() || s <= sn.front()) return lv.empty() ? 0.0 : lv.front();
    if (s >= sn.back()) return lv.back();
    const auto it = std::upper_bound(sn.begin(), sn.end(), s);
    const size_t i = size_t(it - sn.begin()) - 1;
    const double a = (std::log(s) - std::log(sn[i])) / (std::log(sn[i + 1]) - std::log(sn[i]));
    return lv[i] + a * (lv[i + 1] - lv[i]);
}

double PhonTable::soneFromPhon(double p) const noexcept {
    if (lv.empty()) return 0.0;
    if (p <= lv.front()) return sn.front();
    if (p >= lv.back()) return sn.back();
    const size_t i = size_t((p - lv.front()) / 0.5);
    const double a = (p - lv[i]) / 0.5;
    return std::exp(std::log(sn[i]) + a * (std::log(sn[i + 1]) - std::log(sn[i])));
}

} // namespace maskcore
