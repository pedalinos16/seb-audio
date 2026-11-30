#include "SectionDesign.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace peq {
namespace {
constexpr int kGrid = kDesignGrid;

// Small dense least squares via modified Gram-Schmidt (cols <= 3).
template <int C>
std::array<double, C> lsq(const double (*A)[3], const double* b, int rows) {
    double Q[kGrid][3], R[3][3] = {};
    for (int i = 0; i < rows; ++i) for (int j = 0; j < C; ++j) Q[i][j] = A[i][j];
    for (int j = 0; j < C; ++j) {
        double nrm = 0; for (int i = 0; i < rows; ++i) nrm += Q[i][j] * Q[i][j];
        nrm = std::sqrt(nrm); R[j][j] = nrm;
        if (nrm > 0) for (int i = 0; i < rows; ++i) Q[i][j] /= nrm;
        for (int m = j + 1; m < C; ++m) {
            double d = 0; for (int i = 0; i < rows; ++i) d += Q[i][j] * Q[i][m];
            R[j][m] = d; for (int i = 0; i < rows; ++i) Q[i][m] -= d * Q[i][j];
        }
    }
    std::array<double, C> x{}, y{};
    for (int j = 0; j < C; ++j) { double d = 0; for (int i = 0; i < rows; ++i) d += Q[i][j] * b[i]; y[j] = d; }
    for (int j = C - 1; j >= 0; --j) {
        double v = y[j]; for (int m = j + 1; m < C; ++m) v -= R[j][m] * x[m];
        x[j] = R[j][j] > 0 ? v / R[j][j] : 0.0;
    }
    return x;
}
} // namespace

void DesignGrid::compute(double sampleRate) {
    fs = sampleRate;
    const double fmax = std::min(20000.0, 0.45 * fs);
    for (int i = 0; i < kGrid; ++i) {
        const double f = 10.0 * std::pow(fmax / 10.0, i / double(kGrid - 1));
        w[i] = 2 * std::numbers::pi * f; tn[i] = std::tan(std::numbers::pi * f / fs);
    }
}

SvfCoeffs designSection(const AnalogSection& s, double fs) {
    DesignGrid g; g.compute(fs); return designSection(s, g);
}

SvfCoeffs designSection(const AnalogSection& s, const DesignGrid& grid) {
    const double fs = grid.fs;
    SvfCoeffs c; c.order = s.order;
    const double T = 1.0 / fs;
    // ---- poles
    double g, k = 0;
    if (s.order == 2) {
        const double zeta = 1.0 / (2.0 * s.qp);
        if (zeta < 1.0) {
            const std::complex<double> p(-zeta * s.wp * T, s.wp * std::sqrt(1 - zeta * zeta) * T);
            const auto sp = std::tanh(p * 0.5);
            g = std::abs(sp); k = -2.0 * sp.real() / g;
        } else {
            const double r = s.wp * std::sqrt(zeta * zeta - 1);
            const double s1 = std::tanh(0.5 * (-zeta * s.wp + r) * T), s2 = std::tanh(0.5 * (-zeta * s.wp - r) * T);
            g = std::sqrt(s1 * s2); k = -(s1 + s2) / g;
        }
    } else {
        g = -std::tanh(-0.5 * s.wp * T);
    }
    c.g = g; c.k = k;

    // ---- numerator fit on grid
    double A[kGrid][3], b[kGrid];
    const double uz = s.zeros == ZeroKind::Notch ? std::pow(std::tan(0.5 * s.wz * T) / g, 2) : 0.0;
    for (int i = 0; i < kGrid; ++i) {
        const double t = grid.tn[i] / g, u = t * t;
        const double D = s.order == 2 ? (1 - u) * (1 - u) + k * k * u : 1 + u;
        const double y = std::norm(s.eval(grid.w[i])) * D;
        const double w = 1.0 / std::max(y, 1e-300);
        double basis[3] = {1.0, u, u * u};
        if (s.zeros == ZeroKind::Notch) { basis[0] = (u - uz) * (u - uz); }
        else if (s.zeros == ZeroKind::DoubleDC) { basis[0] = u * u; }
        else if (s.zeros == ZeroKind::SingleDC) { basis[0] = u; basis[1] = u * u; }
        for (int j = 0; j < 3; ++j) A[i][j] = basis[j] * w;
        b[i] = y * w; // = 1, relative error
    }
    double c0 = 0, c1 = 0, c2 = 0;
    if (s.order == 1) {
        if (s.zeros == ZeroKind::SingleDC) { c1 = lsq<1>(A, b, kGrid)[0]; }
        else { auto x = lsq<2>(A, b, kGrid); c0 = x[0]; c1 = x[1]; }
        const double a = std::sqrt(std::max(c1, 0.0)), cc = std::sqrt(std::max(c0, 0.0));
        c.m0 = a; c.m1 = cc - a; c.m2 = 0;
        return c;
    }
    switch (s.zeros) {
    case ZeroKind::General: { auto x = lsq<3>(A, b, kGrid); c0 = x[0]; c1 = x[1]; c2 = x[2]; break; }
    case ZeroKind::DoubleDC: { c2 = lsq<1>(A, b, kGrid)[0]; break; }
    case ZeroKind::SingleDC: { auto x = lsq<2>(A, b, kGrid); c1 = x[0]; c2 = x[1]; break; }
    case ZeroKind::Notch: { const double a2 = lsq<1>(A, b, kGrid)[0]; c2 = a2; c1 = -2 * a2 * uz; c0 = a2 * uz * uz; break; }
    }
    const double a = std::sqrt(std::max(c2, 0.0)), cc = std::sqrt(std::max(c0, 0.0));
    const double bb = std::sqrt(std::max(c1 + 2 * a * cc, 0.0));
    c.m0 = a; c.m1 = bb - a * k; c.m2 = cc - a;
    return c;
}

std::complex<double> evalSvf(const SvfCoeffs& c, double freqHz, double fs) {
    const std::complex<double> sn(0.0, std::tan(std::numbers::pi * freqHz / fs) / c.g);
    if (c.order == 1) return c.m0 + c.m1 / (sn + 1.0);
    const auto den = sn * sn + c.k * sn + 1.0;
    return c.m0 + (c.m1 * sn + c.m2) / den;
}

} // namespace peq
