#include "Oversampler.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace peq {
void Oversampler::setup(double baseRate, int maxBlock, double passbandHz) {
    maxBlk = std::max(1, maxBlock);
    const double pass = passbandHz > 0 ? passbandHz : 0.4535 * baseRate;
    for (int k = 0; k < kMaxLog2; ++k) {   // stage k runs between baseRate*2^k and baseRate*2^(k+1)
        u[k].setup(baseRate * double(1 << k), pass);
        d[k].setup(baseRate * double(1 << k), pass);
    }
    buf[0].assign(size_t(maxBlk) << kMaxLog2, 0.0); buf[1].assign(size_t(maxBlk) << kMaxLog2, 0.0);
    reset();
}
void Oversampler::reset() noexcept { for (int k = 0; k < kMaxLog2; ++k) { u[k].reset(); d[k].reset(); } }

void Oversampler::up(const double* in, double* out, int n) noexcept {
    if (log2 == 0) { std::copy(in, in + n, out); return; }
    const double* src = in; int m = n;
    for (int k = 0; k < log2; ++k) {
        double* dst = k == log2 - 1 ? out : buf[k & 1].data();
        u[k].upsample(src, dst, m); src = dst; m *= 2;
    }
}
void Oversampler::down(const double* in, double* out, int n) noexcept {
    if (log2 == 0) { std::copy(in, in + n, out); return; }
    const double* src = in; int m = n << log2;
    for (int k = log2 - 1; k >= 0; --k) {
        m /= 2;
        double* dst = k == 0 ? out : buf[k & 1].data();
        d[k].downsample(src, dst, m); src = dst;
    }
}
int Oversampler::latencyOs() const noexcept {
    int t = 0;
    for (int k = 0; k < log2; ++k) t += int(std::lround(d[k].pairLatencyBase())) << (log2 - k);
    return t;
}

TruePeak4x::TruePeak4x() {
    auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 50; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
    const double beta = 8.0, D = kDelay;
    for (int p = 0; p < 4; ++p)
        for (int k = 0; k < kTaps; ++k) {
            // value at t = (newest - D) + p/4 from x[newest - k]: sinc(k - D + p/4), Kaiser window over the support
            const double t = k - D + p / 4.0;
            const double s = std::abs(t) < 1e-12 ? 1.0 : std::sin(std::numbers::pi * t) / (std::numbers::pi * t);
            const double r = t / (D + 0.5);
            h[p][k] = s * i0(beta * std::sqrt(std::max(0.0, 1 - r * r))) / i0(beta);
        }
    for (int p = 0; p < 4; ++p) { double sum = 0; for (double v : h[p]) sum += v; for (double& v : h[p]) v /= sum; }
}
double TruePeak4x::push(double x) noexcept {
    pos = (pos == 0 ? kTaps : pos) - 1;
    hist[pos] = hist[pos + kTaps] = x;
    const double* xs = hist + pos;   // xs[0] newest
    double m = 0;
    for (int p = 0; p < 4; ++p) { double a = 0; for (int k = 0; k < kTaps; ++k) a += h[p][k] * xs[k]; m = std::max(m, std::abs(a)); }
    return m;
}
} // namespace peq
