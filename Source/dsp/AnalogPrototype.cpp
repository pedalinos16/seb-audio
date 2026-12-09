#include "AnalogPrototype.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace peq {

std::complex<double> AnalogSection::eval(double w) const {
    const std::complex<double> s(0.0, w);
    std::complex<double> num, den;
    if (order == 2) { num = n2 * s * s + n1 * s + n0; den = s * s + (wp / qp) * s + wp * wp; }
    else            { num = n1 * s + n0;              den = s + wp; }
    return scale * num / den;
}

namespace {
constexpr double kPi = std::numbers::pi;

int butterworthOrder(int slope) { return std::clamp(slope / 6, 1, 16); }

// Butterworth pair Q for pair index k (1-based) of order N
double bwQ(int k, int N) { return 1.0 / (2.0 * std::cos((2.0 * k - 1.0) * kPi / (2.0 * N))); }

// Holters/Zoelzer-style shelf of order M with linear gain g at DC (low shelf).
int designShelf(bool low, double w0, double gainDb, double q, int M, AnalogSection* out, double extraScale) {
    const double g = std::pow(10.0, gainDb / 20.0);
    const double r = std::pow(g, 1.0 / (2.0 * M)); // zeros at r*p, poles at p/r (low shelf)
    int n = 0;
    auto addPair = [&](double qp) {
        AnalogSection s; s.order = 2;
        // low shelf: zeros radius w0*r, poles radius w0/r ; high shelf swapped (gain at HF)
        const double wz = low ? w0 * r : w0 / r, wpp = low ? w0 / r : w0 * r;
        s.wp = wpp; s.qp = qp;
        // numerator monic poly with radius wz and same Q, scaled so H(inf)=1 (low) / H(0)=1 (high)
        s.n2 = 1.0; s.n1 = wz / qp; s.n0 = wz * wz;
        if (!low) { const double c = (wpp * wpp) / (wz * wz); s.n2 *= c; s.n1 *= c; s.n0 *= c; }
        out[n++] = s;
    };
    for (int k = 1; k <= M / 2; ++k) {
        double qp = bwQ(k, M);
        if (M == 2) qp = std::clamp(kShelfQScale * std::pow(q, kShelfQExp), 0.025, kMaxShelfQ);
        addPair(qp);
    }
    if (M % 2) {
        AnalogSection s; s.order = 1;
        const double wz = low ? w0 * r * r : w0 / (r * r), wpp = low ? w0 / (r * r) : w0 * (r * r);
        // first order uses radius r^2 relative (g^(1/M) split symmetric) -> zero/pole ratio g^(1/M)
        const double ratio = std::pow(g, 1.0 / M);
        const double wzz = low ? w0 * std::sqrt(ratio) : w0 / std::sqrt(ratio);
        const double wpz = low ? w0 / std::sqrt(ratio) : w0 * std::sqrt(ratio);
        (void)wz; (void)wpp;
        s.wp = wpz; s.n1 = 1.0; s.n0 = wzz;
        if (!low) { const double c = wpz / wzz; s.n1 *= c; s.n0 *= c; }
        out[n++] = s;
    }
    if (n > 0) out[0].scale *= extraScale;
    return n;
}
} // namespace

int designAnalog(const BandParams& p, AnalogSection* out) {
    if (!p.enabled) return 0;
    const double w0 = 2.0 * kPi * std::clamp(p.freq, 10.0, 30000.0);
    const double q = std::clamp(p.q, 0.025, 40.0);
    const double G = std::clamp(p.gainDb, -30.0, 30.0);
    const double A = std::pow(10.0, G / 40.0);
    AnalogSection s;
    switch (p.type) {
    case BandType::Bell: {
        const double qb = q * kBellQScale;
        double qn = qb / A, qd = qb * A; // proportional (RBJ)
        if constexpr (kQMode == QMode::Constant) {
            const double gl = A * A;
            if (gl >= 1.0) { qn = qb / gl; qd = qb; } else { qn = qb; qd = qb * gl; }
        }
        s.wp = w0; s.qp = qd; s.n2 = 1; s.n1 = w0 / qn; s.n0 = w0 * w0;
        out[0] = s; return 1;
    }
    case BandType::LowShelf:
    case BandType::HighShelf: {
        const int M = std::clamp(p.slopeDbPerOct / 6, 1, 8);
        return designShelf(p.type == BandType::LowShelf, w0, G, q, M, out, 1.0);
    }
    case BandType::TiltShelf: {
        const int M = std::clamp(p.slopeDbPerOct / 6, 1, 8);
        return designShelf(false, w0, 2.0 * G, q, M, out, std::pow(10.0, -G / 20.0));
    }
    case BandType::LowCut:
    case BandType::HighCut: {
        const bool hp = p.type == BandType::LowCut;
        const int N = butterworthOrder(p.slopeDbPerOct);
        int n = 0;
        for (int k = 1; k <= N / 2; ++k) {
            AnalogSection c; c.order = 2; c.wp = w0; c.qp = bwQ(k, N);
            if (k == 1 && N >= 2) c.qp *= q * kCutQScale / 0.7071067811865476; // resonance on highest-Q pair (Q 1 = Butterworth)
            if (hp) { c.n2 = 1; c.zeros = ZeroKind::DoubleDC; } else { c.n0 = w0 * w0; }
            out[n++] = c;
        }
        if (N % 2) {
            AnalogSection c; c.order = 1; c.wp = w0;
            if (hp) { c.n1 = 1; c.zeros = ZeroKind::SingleDC; } else { c.n0 = w0; }
            out[n++] = c;
        }
        return n;
    }
    case BandType::Notch:
        s.wp = w0; s.qp = q * kBellQScale; s.n2 = 1; s.n0 = w0 * w0; s.zeros = ZeroKind::Notch; s.wz = w0;
        out[0] = s; return 1;
    case BandType::BandPass:
        s.wp = w0; s.qp = q * kBellQScale; s.n1 = w0 / s.qp; s.zeros = ZeroKind::SingleDC;
        out[0] = s; return 1;
    }
    return 0;
}

std::complex<double> evalBandAnalog(const BandParams& p, double freqHz) {
    AnalogSection secs[kMaxSections];
    const int n = designAnalog(p, secs);
    std::complex<double> h(1.0, 0.0);
    for (int i = 0; i < n; ++i) h *= secs[i].eval(2.0 * kPi * freqHz);
    return h;
}

} // namespace peq
