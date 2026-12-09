// Pitch tracking (probabilistic YIN in the spirit of Mauch & Dixon 2014, "pYIN"):
//   1. signal decimated to ~16 kHz, YIN cumulative-mean-normalised difference d(tau) per 5 ms frame (40 ms window)
//   2. candidates = local minima of d; probability of each candidate = probability that a threshold drawn from a
//      Beta(2, 18) distribution selects it as the first dip below the threshold (pYIN observation model)
//   3. HMM over 20-cent pitch bins x {voiced, unvoiced}, Viterbi with limited pitch jumps per frame
//   4. f0 refined by parabolic interpolation of d around the candidate closest to the Viterbi bin
// Output: cents (MIDI x 100) per frame, kUnvoiced where unvoiced.
#include "AlignCore.h"
#include "AlignTuning.h"
#include "dsp/FFT.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>

namespace align {
using namespace tune;

namespace {
double betaCdf(double x) {   // Beta(2, 18) CDF: regularised incomplete beta for integer parameters
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    // I_x(a, b) = sum_{j=a}^{a+b-1} C(a+b-1, j) x^j (1-x)^(a+b-1-j), a = 2, b = 18
    const int n = 19; double s = 0, c = 1;   // c = C(19, j)
    for (int j = 0; j <= n; ++j) {
        if (j >= 2) s += c * std::pow(x, j) * std::pow(1 - x, n - j);
        c = c * (n - j) / (j + 1);
    }
    return s;
}
inline double hzToCents(double f) { return 1200.0 * std::log2(f / 440.0) + 6900.0; }
}

double centsToHz(double c) { return 440.0 * std::pow(2.0, (c - 6900.0) / 1200.0); }

PitchTrack trackPitch(const std::vector<float>& x, double rate, int frames, double hopSec, const Progress& progress) {
    PitchTrack pt; pt.hopSec = hopSec;
    pt.cents.assign(size_t(frames), kUnvoiced); pt.voicedProb.assign(size_t(frames), 0.0f);
    if (x.empty() || frames <= 0) return pt;
    // decimate to ~16 kHz
    const int dec = std::max(1, int(std::floor(rate / 16000.0)));
    std::vector<float> y;
    double fs = rate;
    if (dec > 1) {
        Audio a; a.rate = rate; a.ch.push_back(x);
        Audio r = resample(a, rate / dec);
        y = std::move(r.ch[0]); fs = r.rate;
    } else y = x;
    const int W = int(std::lround(kPitchWinMs * 0.001 * fs));
    const int tauMin = std::max(2, int(std::floor(fs / kPitchMaxHz))), tauMax = std::min(W - 2, int(std::ceil(fs / kPitchMinHz)));
    const int L = W + tauMax + 2;   // samples needed for lags up to tauMax (no circular wrap)
    int order = 4; while ((1 << order) < L) ++order;
    const int N = 1 << order;
    peq::FFT fft(order);
    std::vector<std::complex<double>> A(static_cast<size_t>(N)), B(static_cast<size_t>(N));
    std::vector<double> d(static_cast<size_t>(tauMax + 2)), cs(static_cast<size_t>(L + 1));
    const int nb = int(std::ceil((hzToCents(kPitchMaxHz) - hzToCents(kPitchMinHz)) / kPitchBinCents)) + 1;
    const double c0 = hzToCents(kPitchMinHz);
    // observation probabilities per frame: sparse candidate list (bin, prob, tau-precise cents)
    struct Cand { int bin; float p; float cents; };
    std::vector<std::vector<Cand>> obs(static_cast<size_t>(frames));
    const long len = long(y.size());
    for (int i = 0; i < frames; ++i) {
        if (progress && (i & 1023) == 0 && !progress(0.7 * i / frames)) throw Cancelled();
        const long start = std::lround(i * hopSec * fs) - (W + tauMax) / 2;   // integration window centred on the frame time
        // difference function via autocorrelation: d(tau) = sum_{j<W} (x_j - x_{j+tau})^2
        for (int k = 0; k < N; ++k) {
            const long s = start + k;
            const double v = (k < L && s >= 0 && s < len) ? y[size_t(s)] : 0.0;
            A[size_t(k)] = v; B[size_t(k)] = k < W ? v : 0.0;
        }
        cs[0] = 0;
        for (int k = 0; k < L; ++k) cs[size_t(k) + 1] = cs[size_t(k)] + std::norm(A[size_t(k)]);
        // both real frames in one complex FFT: Z = A + iB
        for (int k = 0; k < N; ++k) B[size_t(k)] = std::complex<double>(A[size_t(k)].real(), B[size_t(k)].real());
        fft.forward(B.data());
        for (int k = 0; k < N; ++k) {
            const auto z = B[size_t(k)], zc = std::conj(B[size_t((N - k) % N)]);
            const auto fa = 0.5 * (z + zc), fb = std::complex<double>(0, -0.5) * (z - zc);
            A[size_t(k)] = fa * std::conj(fb);
        }
        fft.inverse(A.data());
        const double e0 = cs[size_t(W)];
        if (e0 < 1e-10) continue;
        double run = 0;
        d[0] = 1;
        for (int t = 1; t <= tauMax + 1 && t < W; ++t) {
            const double et = cs[size_t(t + W)] - cs[size_t(t)];
            const double dt = std::max(0.0, e0 + et - 2.0 * A[size_t(t)].real());
            run += dt;
            d[size_t(t)] = run > 0 ? dt * t / run : 1.0;
        }
        // candidates: local minima in [tauMin, tauMax]
        double prevMin = 1e9, total = 0;
        auto& o = obs[size_t(i)];
        for (int t = tauMin; t <= tauMax && t + 1 < W; ++t) {
            if (!(d[size_t(t)] <= d[size_t(t - 1)] && d[size_t(t)] < d[size_t(t + 1)])) continue;
            const double v = d[size_t(t)];
            if (v >= prevMin) continue;
            const double p = betaCdf(std::min(1.0, prevMin)) - betaCdf(v);
            prevMin = v;
            if (p < 1e-4) continue;
            // parabolic interpolation
            const double a = d[size_t(t - 1)], b = d[size_t(t)], c = d[size_t(t + 1)];
            const double den = a - 2 * b + c;
            const double tt = t + (std::fabs(den) > 1e-12 ? 0.5 * (a - c) / den : 0.0);
            const double cents = hzToCents(fs / tt);
            const int bin = std::clamp(int(std::lround((cents - c0) / kPitchBinCents)), 0, nb - 1);
            o.push_back({ bin, float(p), float(cents) });
            total += p;
        }
        if (total > 1) for (auto& q : o) q.p = float(q.p / total);
    }
    // Viterbi: states [0, nb) voiced bins, [nb, 2 nb) unvoiced (same bin memory)
    const int S = 2 * nb, jump = std::max(1, int(std::lround(kPitchMaxJumpCents / kPitchBinCents)));
    std::vector<double> prev(size_t(S), std::log(1.0 / S)), cur(static_cast<size_t>(S));
    std::vector<uint16_t> back(size_t(frames) * size_t(S));
    std::vector<double> tw(static_cast<size_t>(2 * jump + 1));
    double tws = 0;
    for (int k = -jump; k <= jump; ++k) { tw[size_t(k + jump)] = double(jump + 1 - std::abs(k)); tws += tw[size_t(k + jump)]; }
    for (auto& v : tw) v = std::log(v / tws);
    const double lStay = std::log(1 - kPitchSwitchProb), lSwitch = std::log(kPitchSwitchProb);
    std::vector<double> obsV(static_cast<size_t>(nb)), toV(static_cast<size_t>(nb)), toU(static_cast<size_t>(nb));
    std::vector<int> argV(static_cast<size_t>(nb)), argU(static_cast<size_t>(nb));
    for (int i = 0; i < frames; ++i) {
        if (progress && (i & 1023) == 0 && !progress(0.7 + 0.3 * i / frames)) throw Cancelled();
        double vp = 0;
        std::fill(obsV.begin(), obsV.end(), 0.0);
        for (const auto& q : obs[size_t(i)]) { obsV[size_t(q.bin)] += q.p; vp += q.p; }
        vp = std::min(vp, 0.99);
        const double lUnv = std::log((1 - vp) / nb + 1e-12);
        // separable transition: for a voiced target the best predecessor term per bin is max(prevV + stay, prevU + switch),
        // for an unvoiced target max(prevV + switch, prevU + stay); then the triangular pitch-jump weight over the window
        for (int b = 0; b < nb; ++b) {
            toV[size_t(b)] = std::max(prev[size_t(b)] + lStay, prev[size_t(b + nb)] + lSwitch);
            argV[size_t(b)] = prev[size_t(b)] + lStay >= prev[size_t(b + nb)] + lSwitch ? b : b + nb;
            toU[size_t(b)] = std::max(prev[size_t(b)] + lSwitch, prev[size_t(b + nb)] + lStay);
            argU[size_t(b)] = prev[size_t(b)] + lSwitch >= prev[size_t(b + nb)] + lStay ? b : b + nb;
        }
        for (int b = 0; b < nb; ++b) {
            double bv = -1e300, bu = -1e300; int av = 0, au = 0;
            const int lo = std::max(0, b - jump), hi = std::min(nb - 1, b + jump);
            for (int pb = lo; pb <= hi; ++pb) {
                const double w = tw[size_t(pb - b + jump)];
                if (toV[size_t(pb)] + w > bv) { bv = toV[size_t(pb)] + w; av = argV[size_t(pb)]; }
                if (toU[size_t(pb)] + w > bu) { bu = toU[size_t(pb)] + w; au = argU[size_t(pb)]; }
            }
            cur[size_t(b)] = bv + std::log(obsV[size_t(b)] * 0.99 + 1e-9);
            cur[size_t(b + nb)] = bu + lUnv;
            back[size_t(i) * size_t(S) + size_t(b)] = uint16_t(av);
            back[size_t(i) * size_t(S) + size_t(b + nb)] = uint16_t(au);
        }
        const double mx = *std::max_element(cur.begin(), cur.end());
        for (int s = 0; s < S; ++s) prev[size_t(s)] = cur[size_t(s)] - mx;
        pt.voicedProb[size_t(i)] = float(vp);
    }
    int s = int(std::max_element(prev.begin(), prev.end()) - prev.begin());
    for (int i = frames - 1; i >= 0; --i) {
        if (s < nb) {
            // refine: candidate closest to the decoded bin
            float bestC = float(c0 + s * kPitchBinCents); double bd = 1e9;
            for (const auto& q : obs[size_t(i)]) if (std::abs(q.bin - s) < bd) { bd = std::abs(q.bin - s); bestC = q.cents; }
            pt.cents[size_t(i)] = bd <= 2 ? bestC : float(c0 + s * kPitchBinCents);
        }
        s = back[size_t(i) * size_t(S) + size_t(s)];
    }
    if (progress && !progress(1.0)) throw Cancelled();
    return pt;
}
} // namespace align
