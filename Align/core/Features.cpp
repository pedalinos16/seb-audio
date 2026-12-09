#include "AlignCore.h"
#include "AlignTuning.h"
#include "dsp/FFT.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>

namespace align {
using namespace tune;

std::vector<float> Audio::mono() const {
    std::vector<float> m(frames(), 0.0f);
    if (ch.empty()) return m;
    const float g = 1.0f / float(ch.size());
    for (const auto& c : ch) for (size_t i = 0; i < m.size(); ++i) m[i] += g * c[i];
    return m;
}

Progress subProgress(const Progress& p, double from, double to) {
    if (!p) return {};
    return [p, from, to](double x) { return p(from + (to - from) * x); };
}

namespace {
double hzToMel(double f) { return 2595.0 * std::log10(1.0 + f / 700.0); }
double melToHz(double m) { return 700.0 * (std::pow(10.0, m / 2595.0) - 1.0); }

float percentile(std::vector<float> v, double q) {
    if (v.empty()) return 0;
    const size_t k = std::min(v.size() - 1, size_t(q * double(v.size() - 1) + 0.5));
    std::nth_element(v.begin(), v.begin() + long(k), v.end());
    return v[k];
}

void boxSmooth(std::vector<float>& x, int radius) {
    if (radius <= 0 || x.empty()) return;
    const int n = int(x.size());
    std::vector<double> cs(size_t(n) + 1, 0.0);
    for (int i = 0; i < n; ++i) cs[size_t(i) + 1] = cs[size_t(i)] + x[size_t(i)];
    for (int i = 0; i < n; ++i) {
        const int a = std::max(0, i - radius), b = std::min(n, i + radius + 1);
        x[size_t(i)] = float((cs[size_t(b)] - cs[size_t(a)]) / double(b - a));
    }
}
} // namespace

Features analyze(const std::vector<float>& x, double rate, const Progress& progress) {
    Features f;
    f.rate = rate;
    f.hopSamples = rate * kHopMs / 1000.0;
    const int win = std::max(64, int(std::lround(rate * kWinMs / 1000.0)));
    int order = 6; while ((1 << order) < win) ++order;
    const int nfft = 1 << order;
    peq::FFT fft(order);
    f.n = std::max(1, int(std::ceil(double(x.size()) / f.hopSamples)));
    const int n = f.n;

    std::vector<double> w(static_cast<size_t>(win));
    double wss = 0;
    for (int i = 0; i < win; ++i) { w[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * M_PI * (i + 0.5) / win); wss += w[size_t(i)] * w[size_t(i)]; }

    // triangular mel filters on the power spectrum
    const int nb = nfft / 2 + 1;
    const double hi = std::min(kMelHiHz, 0.5 * rate * 0.95);
    std::vector<double> edges(static_cast<size_t>(kNumMel) + 2);
    for (int m = 0; m < kNumMel + 2; ++m)
        edges[size_t(m)] = melToHz(hzToMel(kMelLoHz) + (hzToMel(hi) - hzToMel(kMelLoHz)) * m / (kNumMel + 1));
    std::vector<std::vector<std::pair<int, double>>> filt(static_cast<size_t>(kNumMel));
    for (int m = 0; m < kNumMel; ++m) {
        const double a = edges[size_t(m)], c = edges[size_t(m) + 1], b = edges[size_t(m) + 2];
        for (int k = 1; k < nb; ++k) {
            const double fk = k * rate / nfft;
            double v = 0;
            if (fk > a && fk <= c) v = (fk - a) / (c - a);
            else if (fk > c && fk < b) v = (b - fk) / (b - c);
            if (v > 0) filt[size_t(m)].push_back({ k, v });
        }
        if (filt[size_t(m)].empty()) filt[size_t(m)].push_back({ std::max(1, int(std::lround(c * nfft / rate))), 1.0 });
    }
    const int kLo = std::max(1, int(kMelLoHz * nfft / rate)), kHi = std::min(nb - 1, int(hi * nfft / rate));

    std::vector<float> logMel(size_t(n) * kNumMel);
    f.levelDb.assign(size_t(n), -120.0f);
    std::vector<std::complex<double>> buf(static_cast<size_t>(nfft));
    std::vector<double> pw(static_cast<size_t>(nb));
    const long len = long(x.size());
    for (int i = 0; i < n; ++i) {
        if (progress && (i & 1023) == 0 && !progress(0.8 * i / n)) throw Cancelled();
        const long start = std::lround(i * f.hopSamples) - win / 2;
        std::fill(buf.begin(), buf.end(), std::complex<double>());
        for (int k = 0; k < win; ++k) {
            const long s = start + k;
            if (s >= 0 && s < len) buf[size_t(k)] = x[size_t(s)] * w[size_t(k)];
        }
        fft.forward(buf.data());
        double band = 0;
        for (int k = 0; k < nb; ++k) pw[size_t(k)] = std::norm(buf[size_t(k)]);
        for (int k = kLo; k <= kHi; ++k) band += pw[size_t(k)];
        f.levelDb[size_t(i)] = float(10.0 * std::log10(2.0 * band / (wss * nfft) + 1e-14));
        for (int m = 0; m < kNumMel; ++m) {
            double e = 0;
            for (auto [k, v] : filt[size_t(m)]) e += v * pw[size_t(k)];
            logMel[size_t(i) * kNumMel + size_t(m)] = float(10.0 * std::log10(e / (wss * nfft) + 1e-14));
        }
    }
    // floor relative to the loudest band value -> level independent up to the floor
    const float top = *std::max_element(logMel.begin(), logMel.end());
    for (auto& v : logMel) v = std::max(v, top + float(kLogFloorDb));

    // MFCC c1..c12 (DCT-II of the log-mel spectrum, c0 dropped)
    f.mfcc.assign(size_t(n) * kNumMfcc, 0.0f);
    for (int i = 0; i < n; ++i)
        for (int c = 1; c <= kNumMfcc; ++c) {
            double s = 0;
            for (int m = 0; m < kNumMel; ++m) s += logMel[size_t(i) * kNumMel + size_t(m)] * std::cos(M_PI * c * (m + 0.5) / kNumMel);
            f.mfcc[size_t(i) * kNumMfcc + size_t(c - 1)] = float(s * std::sqrt(2.0 / kNumMel));
        }

    // spectral flux (mean positive log-mel rise, dB) and onset strength (flux minus local mean, half-wave)
    f.flux.assign(size_t(n), 0.0f);
    for (int i = 1; i < n; ++i) {
        double s = 0;
        for (int m = 0; m < kNumMel; ++m) s += std::max(0.0f, logMel[size_t(i) * kNumMel + size_t(m)] - logMel[size_t(i - 1) * kNumMel + size_t(m)]);
        f.flux[size_t(i)] = float(s / kNumMel);
    }
    std::vector<float> sm = f.flux, mean = f.flux;
    boxSmooth(sm, int(std::lround(0.5 * kOnsetSmoothMs / kHopMs)));
    boxSmooth(mean, int(std::lround(0.5 * kOnsetMeanMs / kHopMs)));
    f.onset.assign(size_t(n), 0.0f);
    for (int i = 0; i < n; ++i) f.onset[size_t(i)] = std::max(0.0f, sm[size_t(i)] - mean[size_t(i)]);

    if (progress && !progress(0.85)) throw Cancelled();
    detectVoice(f);

    // normalisation: flux / onset by their 95th percentile over voiced frames, MFCC mean / std over voiced frames
    std::vector<float> vf, vo;
    std::vector<int> vidx;
    for (int i = 0; i < n; ++i) if (f.vadMask[size_t(i)]) { vf.push_back(f.flux[size_t(i)]); vo.push_back(f.onset[size_t(i)]); vidx.push_back(i); }
    if (vidx.size() < 10) { vidx.resize(size_t(n)); std::iota(vidx.begin(), vidx.end(), 0); vf = f.flux; vo = f.onset; }
    const float pf = std::max(1e-6f, percentile(vf, 0.95)), po = std::max(1e-6f, percentile(vo, 0.95));
    for (auto& v : f.flux) v = std::min(v / pf, 3.0f);
    for (auto& v : f.onset) v = std::min(v / po, 3.0f);
    for (int c = 0; c < kNumMfcc; ++c) {
        double s = 0, s2 = 0;
        for (int i : vidx) { const double v = f.mfcc[size_t(i) * kNumMfcc + size_t(c)]; s += v; s2 += v * v; }
        const double mu = s / double(vidx.size()), sd = std::sqrt(std::max(1e-9, s2 / double(vidx.size()) - mu * mu));
        for (int i = 0; i < n; ++i) { auto& v = f.mfcc[size_t(i) * kNumMfcc + size_t(c)]; v = float((v - mu) / sd); }
    }
    // deltas (regression over +-2 frames = +-10 ms)
    f.delta.assign(size_t(n) * kNumMfcc, 0.0f);
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < kNumMfcc; ++c) {
            double s = 0;
            for (int k = 1; k <= 2; ++k) {
                const int a = std::min(n - 1, i + k), b = std::max(0, i - k);
                s += k * (f.mfcc[size_t(a) * kNumMfcc + size_t(c)] - f.mfcc[size_t(b) * kNumMfcc + size_t(c)]);
            }
            f.delta[size_t(i) * kNumMfcc + size_t(c)] = float(s / 10.0);
        }
    detectOnsets(f);
    if (progress && !progress(1.0)) throw Cancelled();
    return f;
}

void detectOnsets(Features& f) {
    f.onsets.clear();
    const int spacing = std::max(1, int(std::lround(kOnsetMinSpacingMs / kHopMs)));
    int last = -spacing;
    for (int i = 1; i + 1 < f.n; ++i) {
        const float v = f.onset[size_t(i)];
        if (v < kOnsetPeakThresh || v < f.onset[size_t(i - 1)] || v < f.onset[size_t(i + 1)]) continue;
        // inside or right at the start of a voiced region
        bool voicedNear = false;
        for (int k = i; k < std::min(f.n, i + 6); ++k) voicedNear |= f.vadMask[size_t(k)] != 0;
        if (!voicedNear) continue;
        if (i - last < spacing) {
            if (!f.onsets.empty() && v > f.onset[size_t(f.onsets.back())]) { f.onsets.back() = i; last = i; }
            continue;
        }
        f.onsets.push_back(i); last = i;
    }
}
} // namespace align
