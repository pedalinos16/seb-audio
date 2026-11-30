#include "NoiseEngine.h"
#include "NoiseTuning.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace fixnoise {
using namespace tuning;
namespace {
double expint1(double x) noexcept {   // E1(x), Abramowitz & Stegun 5.1.53 / 5.1.56
    if (x <= 0) return 50.0;
    if (x <= 1) return -0.57721566 - std::log(x) + x - x * x / 4 + x * x * x / 18 - x * x * x * x / 96 + x * x * x * x * x / 600;
    return std::exp(-x) / x * (x * x + 2.334733 * x + 0.250621) / (x * x + 3.330657 * x + 1.681534);
}
}

void NoiseEngine::prepare(double sampleRate, int, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2);
    const int mul = fs <= 50000 ? 0 : (fs <= 100000 ? 1 : 2);
    N = 1 << (kFftOrder + mul); R = N / 4; K = N / 2 + 1;
    fft = std::make_unique<peq::FFT>(kFftOrder + mul);
    win.resize(size_t(N)); for (int i = 0; i < N; ++i) win[size_t(i)] = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * i / N);   // periodic Hann
    for (int c = 0; c < 2; ++c) { inBuf[size_t(c)].assign(size_t(N), 0.0); outAcc[size_t(c)].assign(size_t(N), 0.0); dry[size_t(c)].assign(size_t(N), 0.0); spec[size_t(c)].assign(size_t(N), {}); }
    for (auto* v : { &P, &Psm, &lambda, &prof, &env, &Gprev, &Pprev, &G, &Gs, &learnAcc, &staged, &curMin }) v->assign(size_t(K), 0.0);
    tmpSort.resize(size_t(kEnvelopeBins)); tonalMask.assign(size_t(K), 0); xiLocal.assign(size_t(K), 0.0); pPres.assign(size_t(K), 0.0); lamAvg.assign(size_t(K), 0.0);
    subMin.assign(size_t(kSubWindows), std::vector<double>(size_t(K), 0.0));
    profileValid.store(false); stagedPending.store(false);   // the caller re-applies a stored profile after prepare
    subFrames = std::max(1, int(std::lround(kMinWindowSec * fs / R / kSubWindows)));
    reset();
}

void NoiseEngine::reset() noexcept {
    cur = pending;
    for (int c = 0; c < 2; ++c) { std::fill(inBuf[size_t(c)].begin(), inBuf[size_t(c)].end(), 0.0); std::fill(outAcc[size_t(c)].begin(), outAcc[size_t(c)].end(), 0.0); std::fill(dry[size_t(c)].begin(), dry[size_t(c)].end(), 0.0); }
    std::fill(Psm.begin(), Psm.end(), 0.0); std::fill(Gprev.begin(), Gprev.end(), 1.0); std::fill(Pprev.begin(), Pprev.end(), 0.0); std::fill(pPres.begin(), pPres.end(), 0.0); std::fill(lamAvg.begin(), lamAvg.end(), 0.0);
    for (auto& s : subMin) std::fill(s.begin(), s.end(), 1e30);
    std::fill(curMin.begin(), curMin.end(), 1e30);
    subCount = subIdx = framesSeen = 0; fill = outPos = dryPos = 0;
    learnFrames = 0; wasLearning = false; std::fill(learnAcc.begin(), learnAcc.end(), 0.0);
}

std::vector<float> NoiseEngine::learnedProfile() const {
    if (!profileValid.load()) return {};
    return std::vector<float>(prof.begin(), prof.end());
}

void NoiseEngine::setLearnedProfile(const std::vector<float>& p) {
    if (p.size() != size_t(K) || staged.size() != size_t(K)) return;   // other FFT size (sample rate) or not prepared: learn again
    std::copy(p.begin(), p.end(), staged.begin()); stagedPending.store(true);
}

double NoiseEngine::curveAt(double hz) const noexcept {
    if (hz <= kCurveHz[0]) return cur.curveDb[0];
    if (hz >= kCurveHz[7]) return cur.curveDb[7];
    int i = 0; while (i < 6 && hz > kCurveHz[i + 1]) ++i;
    const double t = std::log(hz / kCurveHz[i]) / std::log(kCurveHz[i + 1] / kCurveHz[i]);
    return cur.curveDb[size_t(i)] + t * (cur.curveDb[size_t(i + 1)] - cur.curveDb[size_t(i)]);
}

double NoiseEngine::displayFreq(int band) const noexcept { return 20.0 * std::pow(1000.0, (band + 0.5) / kDisplayBands); }

void NoiseEngine::frame() noexcept {
    const int nc = nActive;
    // ---- analysis
    for (int c = 0; c < nc; ++c) { auto& s = spec[size_t(c)]; for (int i = 0; i < N; ++i) s[size_t(i)] = inBuf[size_t(c)][size_t(i)] * win[size_t(i)]; fft->forward(s.data()); }
    const int na = std::max(1, std::min(nc, analysisCh));
    for (int k = 0; k < K; ++k) { double p = 0; for (int c = 0; c < na; ++c) p += std::norm(spec[size_t(c)][size_t(k)]); P[size_t(k)] = p / na; }
    // ---- noise estimate: minimum statistics
    // digital silence (before a region, between takes) carries no information about the noise: hold the estimate
    double tot = 0; for (int k = 0; k < K; ++k) tot += P[size_t(k)];
    const bool silent = tot / K / (0.375 * N) < 1e-12;   // mean power < -120 dBFS
    // the first frames after a start / silence: running mean (a single periodogram is far too uncertain for a minimum);
    // minima are tracked once the smoothed power is settled
    const int warmFrames = 12;
    const bool first = !silent && framesSeen == 0, warm = !silent && framesSeen >= warmFrames;
    if (!silent) {
        ++framesSeen;
        for (int k = 0; k < K; ++k) {
            double& ps = Psm[size_t(k)];
            ps = first ? P[size_t(k)] : (framesSeen <= warmFrames ? ps + (P[size_t(k)] - ps) / framesSeen : kPsdSmooth * ps + (1 - kPsdSmooth) * P[size_t(k)]);
            if (warm) curMin[size_t(k)] = std::min(curMin[size_t(k)], ps);
        }
        if (warm && ++subCount >= subFrames) { subMin[size_t(subIdx)] = curMin; subIdx = (subIdx + 1) % kSubWindows; subCount = 0; for (int k = 0; k < K; ++k) curMin[size_t(k)] = Psm[size_t(k)]; }
    }
    // learned profile
    if (stagedPending.exchange(false)) { prof = staged; profileValid.store(true); }
    if (cur.learn) { for (int k = 0; k < K; ++k) learnAcc[size_t(k)] += P[size_t(k)]; ++learnFrames; wasLearning = true; }
    else if (wasLearning) {
        if (learnFrames > 0) { for (int k = 0; k < K; ++k) prof[size_t(k)] = learnAcc[size_t(k)] / double(learnFrames); profileValid.store(true); }
        std::fill(learnAcc.begin(), learnAcc.end(), 0.0); learnFrames = 0; wasLearning = false;
    }
    const bool useProfile = cur.mode == Mode::Learned && profileValid.load();
    for (int k = 0; k < K; ++k) {
        double m = curMin[size_t(k)]; for (int s = 0; s < kSubWindows; ++s) m = std::min(m, subMin[size_t(s)][size_t(k)]);
        // MCRA: the minimum decides signal presence; where absent, the noise estimate follows the (unbiased) average
        double& la = lamAvg[size_t(k)];
        if (!silent) {
            const double smin = kMinBias * (m < 1e29 ? m : Psm[size_t(k)]);
            double& pp = pPres[size_t(k)]; pp = kPresenceSmooth * pp + (1 - kPresenceSmooth) * (Psm[size_t(k)] > kPresenceRatio * smin ? 1.0 : 0.0);
            const double ad = std::min(kNoiseSmooth + (1 - kNoiseSmooth) * pp, 1.0 - 1.0 / framesSeen);   // running mean while warming up
            la = first ? P[size_t(k)] : std::min(ad * la + (1 - ad) * P[size_t(k)], kNoiseCap * smin);
        }
        lambda[size_t(k)] = useProfile ? prof[size_t(k)] : kNoiseOver * la;
    }
    // ---- tonal components: profile peaks above its median envelope
    const int h = kEnvelopeBins / 2;
    for (int k = 0; k < K; ++k) {
        int n = 0; for (int j = std::max(0, k - h); j <= std::min(K - 1, k + h); ++j) tmpSort[size_t(n++)] = lambda[size_t(j)];
        std::nth_element(tmpSort.begin(), tmpSort.begin() + n / 2, tmpSort.begin() + n); env[size_t(k)] = tmpSort[size_t(n / 2)];
    }
    // ---- gains
    const double A = std::clamp(cur.artifactControl, 0.0, 100.0) / 100.0;
    const double a = kDdAlphaAt0 + (kDdAlphaAt100 - kDdAlphaAt0) * A, xiMin = std::pow(10.0, (kXiMinDbAt0 + (kXiMinDbAt100 - kXiMinDbAt0) * A) / 10);
    const double thr = std::pow(10.0, std::clamp(cur.thresholdDb, -10.0, 10.0) / 10), rel = kReleaseAt0 + (kReleaseAt100 - kReleaseAt0) * A;
    const double binHz = fs / N;
    // a-priori SNR (decision-directed), smoothed across frequency (artifact control) - smoothing the gain itself would
    // spread the large LSA gains of near-empty bins into their neighbours
    for (int k = 0; k < K; ++k) {
        const double lam = lambda[size_t(k)] * thr + 1e-24, gamma = P[size_t(k)] / lam;
        G[size_t(k)] = a * Gprev[size_t(k)] * Gprev[size_t(k)] * Pprev[size_t(k)] / lam + (1 - a) * std::max(gamma - 1, 0.0);   // xi (raw)
    }
    const int w = int(std::lround(kFreqSmoothBinsAt100 * A));
    // tonal mask: profile peaks above the envelope, widened by the window's main lobe and first side lobes (+-3 bins)
    for (int k = 0; k < K; ++k) Gs[size_t(k)] = lambda[size_t(k)] > kTonalRatio * env[size_t(k)] ? 1.0 : 0.0;
    for (int k = 0; k < K; ++k) { bool t = false; for (int j = std::max(0, k - 3); j <= std::min(K - 1, k + 3) && !t; ++j) t = Gs[size_t(j)] > 0.5; tonalMask[size_t(k)] = t; }
    // local a-priori SNR for the signal-presence probability (wide in frequency, recursive in time)
    {
        double run = 0; int n = 0; const int L = kLocalBins;
        for (int j = 0; j <= std::min(K - 1, L); ++j) { run += G[size_t(j)]; ++n; }
        for (int k = 0; k < K; ++k) {
            const double loc = run / n;
            xiLocal[size_t(k)] = framesSeen <= 1 ? loc : kLocalTimeSmooth * xiLocal[size_t(k)] + (1 - kLocalTimeSmooth) * loc;
            if (k + L + 1 < K) { run += G[size_t(k + L + 1)]; ++n; }
            if (k - L >= 0) { run -= G[size_t(k - L)]; --n; }
        }
    }
    const double lAbs = kXiAbsentDb / 10, lPre = kXiPresentDb / 10;
    for (int k = 0; k < K; ++k) {
        double sx = 0; int n = 0; for (int j = std::max(0, k - w); j <= std::min(K - 1, k + w); ++j) { sx += G[size_t(j)]; ++n; }
        const double xi = std::max(sx / n, xiMin), lam = lambda[size_t(k)] * thr + 1e-24, gamma = P[size_t(k)] / lam;
        const double v = xi * gamma / (1 + xi);
        const double gH1 = std::min(1.0, xi / (1 + xi) * std::exp(0.5 * expint1(v)));
        const double floorDb = std::clamp(tonalMask[size_t(k)] ? cur.tonalReductionDb : cur.reductionDb + curveAt(std::max(1.0, k * binHz)), 0.0, 60.0);
        const double gMin = std::pow(10.0, -floorDb / 20);
        // OM-LSA: G = G_H1^p * Gmin^(1-p), p = signal presence probability from the local SNR (absence prior q)
        const double lx = std::log10(xiLocal[size_t(k)] + 1e-12), q = kQMax * std::clamp((lPre - lx) / (lPre - lAbs), 0.0, 1.0);
        const double pr = q <= 0 ? 1.0 : 1.0 / (1.0 + q / (1 - q) * (1 + xi) * std::exp(-std::min(v, 50.0)));
        double g = std::pow(std::max(gH1, gMin), pr) * std::pow(gMin, 1 - pr);
        g = std::max(g, gMin);
        Gs[size_t(k)] = std::clamp(std::max(g, rel * Gprev[size_t(k)]), 0.0, 1.0);
    }
    Gprev = Gs; Pprev = P;   // (vectors of equal size: no allocation)
    // ---- display
    for (int b = 0; b < kDisplayBands; ++b) {
        const double f0 = 20.0 * std::pow(1000.0, double(b) / kDisplayBands), f1 = 20.0 * std::pow(1000.0, double(b + 1) / kDisplayBands);
        const int k0 = std::clamp(int(f0 / binHz), 1, K - 1), k1 = std::clamp(int(std::ceil(f1 / binHz)), k0, K - 1);
        double pi = 0, po = 0, pn = 0; for (int k = k0; k <= k1; ++k) { pi = std::max(pi, P[size_t(k)]); po = std::max(po, P[size_t(k)] * Gs[size_t(k)] * Gs[size_t(k)]); pn = std::max(pn, lambda[size_t(k)]); }
        const double norm = 4.0 / (double(N) * double(N));   // Hann: a full-scale sine reads ~0 dB
        dispIn[size_t(b)].store(float(10 * std::log10(pi * norm + 1e-14))); dispOut[size_t(b)].store(float(10 * std::log10(po * norm + 1e-14))); dispNoise[size_t(b)].store(float(10 * std::log10(pn * norm + 1e-14)));
    }
    // ---- synthesis: apply the gain, inverse FFT, Hann again, overlap-add (sum of Hann^2 at 75 % overlap = 1.5)
    for (int c = 0; c < nc; ++c) {
        auto& s = spec[size_t(c)];
        for (int k = 0; k < K; ++k) { s[size_t(k)] *= Gs[size_t(k)]; if (k > 0 && k < N / 2) s[size_t(N - k)] = std::conj(s[size_t(k)]); }
        fft->inverse(s.data());
        auto& o = outAcc[size_t(c)];
        std::copy(o.begin() + R, o.end(), o.begin()); std::fill(o.end() - R, o.end(), 0.0);
        for (int i = 0; i < N; ++i) o[size_t(i)] += s[size_t(i)].real() * win[size_t(i)] / 1.5;
        auto& in = inBuf[size_t(c)]; std::copy(in.begin() + R, in.end(), in.begin());
    }
}

template <typename T>
void NoiseEngine::processT(T* const* io, int numCh, int n) noexcept {
    const int nc = std::min(numCh, nch); nActive = std::max(1, nc);
    for (int j = 0; j < n; ++j) {
        if (fill == 0) cur = pending;
        for (int c = 0; c < nc; ++c) {
            const double x = double(io[c][j]);
            inBuf[size_t(c)][size_t(N - R + fill)] = x;
            const double y = outAcc[size_t(c)][size_t(fill)], xd = dry[size_t(c)][size_t(dryPos)]; dry[size_t(c)][size_t(dryPos)] = x;
            io[c][j] = T(cur.bypass ? xd : (cur.deltaOnly ? xd - y : y));
        }
        dryPos = (dryPos + 1) % N;
        if (++fill == R) { frame(); fill = 0; }
    }
}

template void NoiseEngine::processT<float>(float* const*, int, int) noexcept;
template void NoiseEngine::processT<double>(double* const*, int, int) noexcept;
} // namespace fixnoise
