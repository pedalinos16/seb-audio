#include "FFT.h"
#include <cmath>
#include <numbers>
#include <utility>

namespace peq {
FFT::FFT(int order) : n(1 << order), rev(size_t(n)), tw(size_t(n / 2)) {
    for (int i = 0; i < n; ++i) {
        int r = 0; for (int b = 0; b < order; ++b) if (i & (1 << b)) r |= 1 << (order - 1 - b);
        rev[size_t(i)] = r;
    }
    for (int i = 0; i < n / 2; ++i) tw[size_t(i)] = std::polar(1.0, -2.0 * std::numbers::pi * i / n);
}

void FFT::run(std::complex<double>* d, bool inv) const noexcept {
    for (int i = 0; i < n; ++i) { const int r = rev[size_t(i)]; if (r > i) std::swap(d[i], d[r]); }
    for (int len = 2; len <= n; len <<= 1) {
        const int half = len / 2, step = n / len;
        for (int i = 0; i < n; i += len)
            for (int j = 0; j < half; ++j) {
                auto w = tw[size_t(j * step)]; if (inv) w = std::conj(w);
                const auto u = d[i + j], v = d[i + j + half] * w;
                d[i + j] = u + v; d[i + j + half] = u - v;
            }
    }
}

void FFT::inverse(std::complex<double>* d) const noexcept {
    run(d, true);
    const double s = 1.0 / n; for (int i = 0; i < n; ++i) d[i] *= s;
}
} // namespace peq
