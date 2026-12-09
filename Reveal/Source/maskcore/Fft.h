#pragma once
// Reveal / maskcore - small radix-2 complex FFT on split real/imaginary arrays (explicit arithmetic, no
// std::complex multiplication, which without -ffast-math goes through the slow inf/nan-safe library path).
// Tables are built in the constructor; forward() is allocation-free.
#include <cmath>
#include <numbers>
#include <vector>

namespace maskcore {

class Fft {
public:
    explicit Fft(int order = 10) : n(1 << order), rev(size_t(n)), cs(size_t(n / 2)), sn(size_t(n / 2)) {
        for (int i = 0; i < n; ++i) {
            int r = 0; for (int b = 0; b < order; ++b) if (i & (1 << b)) r |= 1 << (order - 1 - b);
            rev[size_t(i)] = r;
        }
        for (int i = 0; i < n / 2; ++i) {
            cs[size_t(i)] = std::cos(2.0 * std::numbers::pi * i / n);
            sn[size_t(i)] = -std::sin(2.0 * std::numbers::pi * i / n);
        }
    }
    int size() const noexcept { return n; }
    // in-place forward transform X_k = sum x_n e^{-j 2 pi k n / N}
    void forward(double* re, double* im) const noexcept {
        for (int i = 0; i < n; ++i) {
            const int r = rev[size_t(i)];
            if (r > i) { std::swap(re[i], re[r]); std::swap(im[i], im[r]); }
        }
        for (int len = 2; len <= n; len <<= 1) {
            const int half = len >> 1, step = n / len;
            for (int i = 0; i < n; i += len) {
                for (int j = 0, t = 0; j < half; ++j, t += step) {
                    const double wr = cs[size_t(t)], wi = sn[size_t(t)];
                    const int a = i + j, b = a + half;
                    const double xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - xr; im[b] = im[a] - xi;
                    re[a] += xr; im[a] += xi;
                }
            }
        }
    }
private:
    int n;
    std::vector<int> rev;
    std::vector<double> cs, sn;
};

} // namespace maskcore
