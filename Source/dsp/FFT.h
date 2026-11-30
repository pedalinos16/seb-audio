#pragma once
#include <complex>
#include <vector>

namespace peq {
// Iterative radix-2 complex FFT (double). Tables built in the constructor; perform() is allocation-free.
class FFT {
public:
    explicit FFT(int order = 10);
    int size() const noexcept { return n; }
    void forward(std::complex<double>* data) const noexcept { run(data, false); }
    // inverse, scaled by 1/N
    void inverse(std::complex<double>* data) const noexcept;
private:
    void run(std::complex<double>* data, bool inv) const noexcept;
    int n;
    std::vector<int> rev;
    std::vector<std::complex<double>> tw;
};
} // namespace peq
