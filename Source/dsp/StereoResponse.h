#pragma once
#include "AnalogPrototype.h"
#include "SectionDesign.h"
#include <algorithm>
#include <array>
#include <complex>

namespace peq {
using cplx = std::complex<double>;

// 2x2 transfer matrix acting on (L, R). Bands are applied in index order, each with its stereo placement.
struct Mat2 {
    cplx a{1}, b{0}, c{0}, d{1}; // [[a b][c d]]
    Mat2 operator*(const Mat2& o) const { return { a * o.a + b * o.c, a * o.b + b * o.d, c * o.a + d * o.c, c * o.b + d * o.d }; }
    Mat2 inverse() const { const cplx det = a * d - b * c; return { d / det, -b / det, -c / det, a / det }; }
    double norm() const { return std::sqrt(std::norm(a) + std::norm(b) + std::norm(c) + std::norm(d)); }
};

inline Mat2 placementMatrix(cplx h, StereoPlacement p, bool stereo) {
    if (!stereo) return { h, 0, 0, h };
    switch (p) {
    case StereoPlacement::Stereo: return { h, 0, 0, h };
    case StereoPlacement::Left: return { h, 0, 0, 1.0 };
    case StereoPlacement::Right: return { 1.0, 0, 0, h };
    case StereoPlacement::Mid: return { (h + 1.0) * 0.5, (h - 1.0) * 0.5, (h - 1.0) * 0.5, (h + 1.0) * 0.5 };
    case StereoPlacement::Side: return { (1.0 + h) * 0.5, (1.0 - h) * 0.5, (1.0 - h) * 0.5, (1.0 + h) * 0.5 };
    }
    return {};
}

// Effective parameters of a band including its dynamic gain offset.
inline BandParams effectiveBand(BandParams p, double dynOffsetDb) {
    if (hasGain(p.type)) p.gainDb = std::clamp(p.gainDb + dynOffsetDb, -30.0, 30.0);
    return p;
}
} // namespace peq
