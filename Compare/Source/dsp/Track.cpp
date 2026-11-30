#include "Track.h"
#include "dsp/FFT.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace compare {
namespace {
struct KW {   // BS.1770 K-weighting
    double b[2][3]{}, a[2][3]{}, z[2][2]{};
    explicit KW(double fs) {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        double K = std::tan(std::numbers::pi * f0 / fs); const double Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
        double a0 = 1.0 + K / Q + K * K;
        b[0][0] = (Vh + Vb * K / Q + K * K) / a0; b[0][1] = 2.0 * (K * K - Vh) / a0; b[0][2] = (Vh - Vb * K / Q + K * K) / a0;
        a[0][1] = 2.0 * (K * K - 1.0) / a0; a[0][2] = (1.0 - K / Q + K * K) / a0;
        const double f1 = 38.13547087602444, Q1 = 0.5003270373238773; K = std::tan(std::numbers::pi * f1 / fs); a0 = 1.0 + K / Q1 + K * K;
        b[1][0] = 1; b[1][1] = -2; b[1][2] = 1; a[1][1] = 2.0 * (K * K - 1.0) / a0; a[1][2] = (1.0 - K / Q1 + K * K) / a0;
    }
    double run(double x) { for (int s = 0; s < 2; ++s) { const double y = b[s][0] * x + z[s][0]; z[s][0] = b[s][1] * x - a[s][1] * y + z[s][1]; z[s][1] = b[s][2] * x - a[s][2] * y; x = y; } return x; }
};
double lufs(double e) { return e > 0 ? -0.691 + 10.0 * std::log10(e) : -200.0; }
}

double gatedLoudness(const double* be, int nb) noexcept {
    // 400 ms gating blocks = 4 consecutive 100 ms blocks (75 % overlap)
    std::vector<double> g; g.reserve(size_t(std::max(0, nb - 3)));
    for (int i = 0; i + 4 <= nb; ++i) g.push_back(0.25 * (be[i] + be[i + 1] + be[i + 2] + be[i + 3]));
    double s = 0; int c = 0;
    for (double e : g) if (lufs(e) > -70.0) { s += e; ++c; }
    if (c == 0) return -200.0;
    const double rel = lufs(s / c) - 10.0; s = 0; c = 0;
    for (double e : g) if (lufs(e) > -70.0 && lufs(e) > rel) { s += e; ++c; }
    return c ? lufs(s / c) : -200.0;
}

double Track::loudness(int64_t from, int64_t to) const noexcept {
    const int64_t blk = int64_t(std::lround(rate * 0.1));
    int b0 = 0, b1 = int(blockEnergy.size());
    if (to > from) { b0 = int(std::clamp<int64_t>(from / blk, 0, b1)); b1 = int(std::clamp<int64_t>((to + blk - 1) / blk, b0, b1)); }
    return gatedLoudness(blockEnergy.data() + b0, b1 - b0);
}

Summary Track::summary(int64_t from, int64_t to) const {
    const int64_t blk = int64_t(std::lround(rate * 0.1));
    int f0 = 0, f1 = int(frames.size());
    if (to > from) { f0 = int(std::clamp<int64_t>(from / blk, 0, f1)); f1 = int(std::clamp<int64_t>(to / blk, f0, f1)); }
    return summarize(frames.data() + f0, f1 - f0);
}

std::vector<float> resample(const float* x, int64_t n, double fromRate, double toRate) {
    if (std::abs(fromRate - toRate) < 1e-9) return std::vector<float>(x, x + n);
    const double ratio = toRate / fromRate, cut = std::min(1.0, ratio) * 0.97;   // cutoff relative to the input Nyquist
    const int H = kResampleHalfTaps, P = 1024;   // phases
    auto i0 = [](double v) { double s = 1, t = 1; for (int k = 1; k < 60; ++k) { t *= (v / (2 * k)) * (v / (2 * k)); s += t; } return s; };
    const double scale = cut / std::min(1.0, ratio) * std::min(1.0, ratio);
    // table of the kernel at P+1 fractional phases, 2H taps each, for the input grid (stretched when downsampling)
    const double stretch = std::min(1.0, ratio);
    const int Hs = int(std::ceil(H / stretch));
    std::vector<float> tab(size_t((P + 1) * 2 * Hs));
    for (int p = 0; p <= P; ++p)
        for (int k = 0; k < 2 * Hs; ++k) {
            const double t = (k - Hs + 1) - double(p) / P;   // distance input-sample - output-time
            const double u = t * stretch * cut;
            const double s = std::abs(u) < 1e-12 ? 1.0 : std::sin(std::numbers::pi * u) / (std::numbers::pi * u);
            const double r = t / Hs;
            tab[size_t(p * 2 * Hs + k)] = float(std::abs(r) >= 1 ? 0.0 : s * stretch * cut * i0(kResampleBeta * std::sqrt(1 - r * r)) / i0(kResampleBeta));
        }
    (void)scale;
    const int64_t m = int64_t(std::floor(double(n) * ratio));
    std::vector<float> y(size_t(std::max<int64_t>(0, m)));
    for (int64_t j = 0; j < m; ++j) {
        const double t = double(j) / ratio; const int64_t i = int64_t(std::floor(t)); const double fr = t - double(i);
        const double pp = fr * P; const int p = int(pp); const double w = pp - p;
        const float* a = tab.data() + size_t(p * 2 * Hs); const float* b = tab.data() + size_t(std::min(p + 1, P) * 2 * Hs);
        double acc = 0;
        for (int k = 0; k < 2 * Hs; ++k) {
            const int64_t idx = i + k - Hs + 1;
            if (idx < 0 || idx >= n) continue;
            acc += double(x[idx]) * (double(a[k]) + w * (double(b[k]) - double(a[k])));
        }
        y[size_t(j)] = float(acc);
    }
    return y;
}

std::unique_ptr<Track> makeTrack(std::string name, std::string path, const float* L, const float* R, int64_t n, double fileRate, double sessionRate) {
    auto t = std::make_unique<Track>();
    t->name = std::move(name); t->path = std::move(path); t->rate = sessionRate;
    t->L = resample(L, n, fileRate, sessionRate);
    t->R = R ? resample(R, n, fileRate, sessionRate) : t->L;
    const int64_t len = t->length(), blk = int64_t(std::lround(sessionRate * 0.1));
    KW kl(sessionRate), kr(sessionRate);
    double acc = 0; int64_t c = 0;
    for (int64_t i = 0; i < len; ++i) {
        const double a = kl.run(t->L[size_t(i)]), b = kr.run(t->R[size_t(i)]);
        acc += a * a + b * b;
        if (++c == blk) { t->blockEnergy.push_back(acc / double(blk)); acc = 0; c = 0; }
    }
    {   // Analysis analysis frames
        Analyzer an; an.prepare(sessionRate);
        for (int64_t s = 0; s < len; s += 8192) { const int m = int(std::min<int64_t>(8192, len - s)); an.push(t->L.data() + s, t->R.data() + s, m, t->frames); }
    }
    t->overview.assign(kOverviewBuckets, 0.0f);
    if (len > 0) for (int64_t i = 0; i < len; ++i) {
        const size_t bkt = size_t(i * kOverviewBuckets / len);
        t->overview[bkt] = std::max(t->overview[bkt], std::max(std::abs(t->L[size_t(i)]), std::abs(t->R[size_t(i)])));
    }
    return t;
}

AlignResult findAlignment(const float* orig, int n, int64_t hostPos, const Track& t) {
    AlignResult res;
    const int64_t len = t.length();
    if (n < 4096 || len < n) return res;
    // 1) coarse: 8x decimated (box-averaged) mono signals, FFT cross-correlation normalised by local energy
    constexpr int D = 8;
    const int64_t lenD = len / D; const int nD = n / D;
    std::vector<double> td(static_cast<size_t>(lenD)), od(static_cast<size_t>(nD));
    for (int64_t i = 0; i < lenD; ++i) { double s = 0; for (int k = 0; k < D; ++k) s += 0.5 * (double(t.L[size_t(i * D + k)]) + double(t.R[size_t(i * D + k)])); td[size_t(i)] = s / D; }
    for (int i = 0; i < nD; ++i) { double s = 0; for (int k = 0; k < D; ++k) s += double(orig[i * D + k]); od[size_t(i)] = s / D; }
    int o = 0; while ((int64_t(1) << o) < lenD + nD) ++o;
    const int64_t N = int64_t(1) << o;
    peq::FFT fft(o);
    std::vector<std::complex<double>> A(static_cast<size_t>(N)), B(static_cast<size_t>(N));
    for (int64_t i = 0; i < lenD; ++i) A[size_t(i)] = td[size_t(i)];
    for (int i = 0; i < nD; ++i) B[size_t(i)] = od[size_t(i)];
    fft.forward(A.data()); fft.forward(B.data());
    for (int64_t k = 0; k < N; ++k) A[size_t(k)] *= std::conj(B[size_t(k)]);
    fft.inverse(A.data());
    std::vector<double> cum(size_t(lenD + 1), 0.0);
    for (int64_t i = 0; i < lenD; ++i) cum[size_t(i + 1)] = cum[size_t(i)] + td[size_t(i)] * td[size_t(i)];
    double eo = 0; for (double v : od) eo += v * v;
    double best = -1; int64_t bestLag = 0;
    for (int64_t lag = 0; lag + nD <= lenD; ++lag) {
        const double et = cum[size_t(lag + nD)] - cum[size_t(lag)];
        if (et <= 1e-12 || eo <= 1e-12) continue;
        const double r = A[size_t(lag)].real() / std::sqrt(et * eo);
        if (r > best) { best = r; bestLag = lag; }
    }
    if (best <= 0) return res;
    // 2) fine: full rate around the coarse lag
    double eO = 0; for (int i = 0; i < n; ++i) eO += double(orig[i]) * double(orig[i]);
    double fineBest = -1; int64_t fineLag = bestLag * D;
    for (int64_t lag = std::max<int64_t>(0, bestLag * D - 2 * D); lag <= std::min<int64_t>(len - n, bestLag * D + 2 * D); ++lag) {
        double xy = 0, ee = 0;
        for (int i = 0; i < n; ++i) { const double v = 0.5 * (double(t.L[size_t(lag + i)]) + double(t.R[size_t(lag + i)])); xy += v * double(orig[i]); ee += v * v; }
        if (ee <= 1e-12) continue;
        const double r = xy / std::sqrt(ee * eO);
        if (r > fineBest) { fineBest = r; fineLag = lag; }
    }
    res.score = std::max(0.0, fineBest); res.offset = fineLag - hostPos;
    return res;
}
}
