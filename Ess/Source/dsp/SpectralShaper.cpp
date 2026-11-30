#include "SpectralShaper.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace ess {
void SpectralShaper::prepare(double sampleRate) {
    fs = sampleRate;
    N = fs <= 50000 ? 512 : (fs <= 100000 ? 1024 : 2048); H = N / 4;
    int order = 0; while ((1 << order) < N) ++order;
    fft = std::make_unique<peq::FFT>(order);
    in.assign(size_t(N), 0.0); rRing.assign(size_t(N), 0.0); outAcc.assign(size_t(N), 0.0); win.assign(size_t(N), 0.0);
    pw.assign(size_t(N / 2 + 1), 0.0); sm.assign(size_t(N / 2 + 1), 0.0); X.assign(size_t(N), {});
    for (int i = 0; i < N; ++i) win[size_t(i)] = std::sqrt(0.5 - 0.5 * std::cos(2 * std::numbers::pi * i / N));
    reset();
}

void SpectralShaper::reset() noexcept {
    std::fill(in.begin(), in.end(), 0.0); std::fill(rRing.begin(), rRing.end(), 0.0); std::fill(outAcc.begin(), outAcc.end(), 0.0);
    pos = 0; hop = 0; outPos = 0;
}

double SpectralShaper::process(double x, double reductionDb, double hpHz, double lpHz) noexcept {
    in[size_t(pos)] = x; rRing[size_t(pos)] = reductionDb; pos = (pos + 1) % N;
    const double y = outAcc[size_t(outPos)]; outAcc[size_t(outPos)] = 0.0; outPos = (outPos + 1) % N;
    if (++hop >= H) { hop = 0; frame(hpHz, lpHz); }
    return y;
}

void SpectralShaper::frame(double hp, double lp) noexcept {
    // reduction for this frame: maximum around the frame centre (one hop wide)
    double R = 0;
    for (int i = N / 2 - H / 2; i < N / 2 + H / 2; ++i) R = std::max(R, rRing[size_t((pos + i) % N)]);
    for (int i = 0; i < N; ++i) X[size_t(i)] = in[size_t((pos + i) % N)] * win[size_t(i)];
    fft->forward(X.data());
    const int K = N / 2;
    if (R > 1e-4) {
        const double binHz = fs / N;
        const int k0 = std::clamp(int(hp / binHz), 1, K), k1 = std::clamp(int(std::min(lp, 0.5 * fs) / binHz + 1), k0, K);
        for (int k = 0; k <= K; ++k) pw[size_t(k)] = std::norm(X[size_t(k)]);
        // weight = energy averaged over +-1/6 octave: broadband sibilant noise scores high, a single partial
        // (air, harmonics) is spread thin and keeps most of its level
        double pmax = 0;
        const double rr = std::pow(2.0, 1.0 / 6.0);
        double run = 0; std::vector<double>& pre = sm; (void)run;
        // prefix sums in place of a nested loop
        double acc = 0; for (int k = 0; k <= K; ++k) { acc += pw[size_t(k)]; pre[size_t(k)] = acc; }
        for (int k = k0; k <= k1; ++k) {
            const int a = std::max(1, int(k / rr)), b = std::min(K, int(k * rr) + 1);
            pw[size_t(k)] = (pre[size_t(b)] - pre[size_t(a - 1)]) / (b - a + 1);   // reuse pw as the smoothed value for k >= k0
        }
        for (int k = k0; k <= k1; ++k) { sm[size_t(k)] = pw[size_t(k)]; pmax = std::max(pmax, sm[size_t(k)]); }
        for (int k = k0; k <= k1; ++k) {
            const double r = R * (sm[size_t(k)] / (pmax + 1e-30));
            const double gl = std::pow(10.0, -r / 20.0);
            X[size_t(k)] *= gl; if (k > 0 && k < K) X[size_t(N - k)] *= gl;
        }
    }
    fft->inverse(X.data());
    const double ola = 2.0 * H / N;   // sqrt-Hann^2 = Hann, overlap-add sum = N / (2H)
    for (int i = 0; i < N; ++i) outAcc[size_t((outPos + i) % N)] += X[size_t(i)].real() * win[size_t(i)] * ola;
}
} // namespace ess
