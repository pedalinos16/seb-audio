#include "Halfband.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace peq {
namespace {
constexpr double kPi = std::numbers::pi;
double ipow(double x, int n) { double r = 1; while (n-- > 0) r *= x; return r; }

double accNum(double q, int order, int c) {
    int i = 0, j = 1; double acc = 0, v;
    do { v = ipow(q, i * (i + 1)) * std::sin((i * 2 + 1) * c * kPi / order) * j; acc += v; j = -j; ++i; }
    while (std::fabs(v) > 1e-100 && i < 1000);
    return acc;
}
double accDen(double q, int order, int c) {
    int i = 1, j = -1; double acc = 0, v;
    do { v = ipow(q, i * i) * std::cos(i * 2 * c * kPi / order) * j; acc += v; j = -j; ++i; }
    while (std::fabs(v) > 1e-100 && i < 1000);
    return acc;
}
} // namespace

int HalfbandDesign::compute(double* coefs, double attenuationDb, double transition) {
    double k = std::tan((1.0 - transition * 2.0) * kPi / 4.0); k *= k;
    const double kksqrt = std::pow(1.0 - k * k, 0.25);
    const double e = 0.5 * (1.0 - kksqrt) / (1.0 + kksqrt);
    const double e2 = e * e, e4 = e2 * e2;
    const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
    const double attn = std::pow(10.0, -attenuationDb / 10.0);
    const double a = attn / (1.0 - attn);
    int order = int(std::ceil(std::log(a * a / 16.0) / std::log(q)));
    if ((order & 1) == 0) ++order;
    if (order == 1) order = 3;
    int n = std::min((order - 1) / 2, kMaxCoefs);
    for (int i = 0; i < n; ++i) {
        const int c = i + 1;
        const double num = accNum(q, order, c) * std::pow(q, 0.25);
        const double den = accDen(q, order, c) + 0.5;
        const double ww = num / den, wwsq = ww * ww;
        const double x = std::sqrt((1.0 - wwsq * k) * (1.0 - wwsq / k)) / (1.0 + wwsq);
        coefs[i] = (1.0 - x) / (1.0 + x);
    }
    return n;
}

double Halfband2x::AllpassChain::process(double x) noexcept {
    // each stage: H(z) = (a + z^-2) / (1 + a z^-2) at the base rate of this path -> z^-1 here
    for (int i = 0; i < n; ++i) {
        const double y = a[i] * (x - y1[i]) + x1[i];
        x1[i] = x; y1[i] = y;
        x = y;
    }
    return x;
}

void Halfband2x::setup(double baseRate, double passbandHz, double attenuationDb) {
    const double hi = 2.0 * baseRate;
    const double transition = std::clamp(0.25 - passbandHz / hi, 0.005, 0.45);
    double c[HalfbandDesign::kMaxCoefs];
    nc = HalfbandDesign::compute(c, attenuationDb, transition);
    upA.n = upB.n = dnA.n = dnB.n = 0;
    for (int i = 0; i < nc; ++i) {
        auto& pa = (i & 1) ? upB : upA; auto& pd = (i & 1) ? dnB : dnA;
        pa.a[pa.n++] = c[i]; pd.a[pd.n++] = c[i];
    }
    reset();
}

void Halfband2x::reset() { upA.reset(); upB.reset(); dnA.reset(); dnB.reset(); dnOddDelay = 0; }

// Polyphase: H(z) = 0.5 [A0(z^2) + z^-1 A1(z^2)]; each path runs at the base rate,
// where z^-2 of the high rate is z^-1 of the base rate.
void Halfband2x::upsample(const double* in, double* out, int n) noexcept {
    for (int i = 0; i < n; ++i) {
        out[2 * i] = upA.process(in[i]);
        out[2 * i + 1] = upB.process(in[i]);
    }
}

void Halfband2x::downsample(const double* in, double* out, int n) noexcept {
    for (int i = 0; i < n; ++i) {
        const double a = dnA.process(in[2 * i]);
        const double b = dnB.process(dnOddDelay);
        dnOddDelay = in[2 * i + 1];
        out[i] = 0.5 * (a + b);
    }
}

} // namespace peq
