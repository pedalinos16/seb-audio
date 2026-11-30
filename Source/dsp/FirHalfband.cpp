#include "FirHalfband.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace peq {
namespace {
double besselI0(double x) {
    double s = 1, t = 1; for (int k = 1; k < 60; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; if (t < 1e-17 * s) break; }
    return s;
}
} // namespace

void FirHalfband2x::setup(double baseRate, double passbandHz, double attenuationDb) {
    const double hi = 2 * baseRate;
    const double fp = passbandHz / hi, fs = 0.5 - fp;               // normalised to the high rate
    const double dw = 2 * std::numbers::pi * (fs - fp);
    int N = int(std::ceil((attenuationDb - 7.95) / (2.285 * dw))) + 1;
    // halfband: length 4k+3 so the end taps are non-zero
    while ((N - 3) % 4 != 0) ++N;
    const double beta = attenuationDb > 50 ? 0.1102 * (attenuationDb - 8.7) : 0.5842 * std::pow(attenuationDb - 21, 0.4) + 0.07886 * (attenuationDb - 21);
    h.assign(size_t(N), 0.0);
    const int c = (N - 1) / 2;
    for (int i = 0; i < N; ++i) {
        const int m = i - c;
        const double sinc = m == 0 ? 0.5 : std::sin(std::numbers::pi * m / 2.0) / (std::numbers::pi * m);
        const double r = double(m) / c;
        h[size_t(i)] = sinc * besselI0(beta * std::sqrt(std::max(0.0, 1 - r * r))) / besselI0(beta);
    }
    // exact halfband structure: zero the even offsets, centre 0.5
    for (int i = 0; i < N; ++i) { const int m = i - c; if (m != 0 && m % 2 == 0) h[size_t(i)] = 0.0; }
    h[size_t(c)] = 0.5;
    hEven.clear(); hOdd.clear();
    for (int i = 0; i < N; ++i) (i % 2 == 0 ? hEven : hOdd).push_back(h[size_t(i)]);
    upLen = int(std::max(hEven.size(), hOdd.size()));
    dnLen = N;
    upHist.assign(size_t(2 * upLen), 0.0); dnHist.assign(size_t(2 * dnLen), 0.0);
    reset();
}

void FirHalfband2x::reset() {
    std::fill(upHist.begin(), upHist.end(), 0.0); std::fill(dnHist.begin(), dnHist.end(), 0.0);
    upPos = dnPos = 0;
}

void FirHalfband2x::upsample(const double* in, double* out, int n) noexcept {
    // y[2m+p] = 2 * sum_k h[2k+p] x[m-k]
    const int ne = int(hEven.size()), no = int(hOdd.size());
    for (int i = 0; i < n; ++i) {
        upPos = (upPos == 0 ? upLen : upPos) - 1;
        upHist[size_t(upPos)] = upHist[size_t(upPos + upLen)] = in[i];
        const double* x = upHist.data() + upPos; // x[0] newest
        double e = 0, o = 0;
        for (int k = 0; k < ne; ++k) e += hEven[size_t(k)] * x[k];
        for (int k = 0; k < no; ++k) o += hOdd[size_t(k)] * x[k];
        out[2 * i] = 2.0 * e; out[2 * i + 1] = 2.0 * o;
    }
}

void FirHalfband2x::downsample(const double* in, double* out, int n) noexcept {
    for (int i = 0; i < n; ++i) {
        // y[i] = sum_k h[k] x[2i - k]: the even sample is the newest when computing
        dnPos = (dnPos == 0 ? dnLen : dnPos) - 1;
        dnHist[size_t(dnPos)] = dnHist[size_t(dnPos + dnLen)] = in[2 * i];
        const double* x = dnHist.data() + dnPos;
        double acc = 0;
        for (int k = 0; k < dnLen; ++k) acc += h[size_t(k)] * x[k];
        out[i] = acc;
        dnPos = (dnPos == 0 ? dnLen : dnPos) - 1;
        dnHist[size_t(dnPos)] = dnHist[size_t(dnPos + dnLen)] = in[2 * i + 1];
    }
}
} // namespace peq
