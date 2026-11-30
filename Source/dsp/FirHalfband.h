#pragma once
#include <vector>

namespace peq {
// Linear-phase half-band FIR (Kaiser-windowed sinc), polyphase up/down by 2.
// Latency of an up+down pair = (taps-1)/2 samples of the rate passed as baseRate.
class FirHalfband2x {
public:
    void setup(double baseRate, double passbandHz, double attenuationDb = 100.0);
    void reset();
    void upsample(const double* in, double* out, int n) noexcept;   // out: 2n
    void downsample(const double* in, double* out, int n) noexcept; // in: 2n
    int taps() const noexcept { return int(h.size()); }
    // group delay of the up+down pair in base-rate samples
    double pairLatencyBase() const noexcept { return double(h.size() - 1) / 2.0; }
private:
    std::vector<double> h, hEven, hOdd;  // full kernel and polyphase components
    std::vector<double> upHist, dnHist;  // circular input histories (double length for contiguous reads)
    int upPos = 0, dnPos = 0, upLen = 0, dnLen = 0;
};
} // namespace peq
