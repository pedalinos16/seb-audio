#pragma once
#include <array>
#include <vector>

namespace peq {

// Polyphase IIR allpass half-band filter (elliptic design after the formulas used by
// L. de Soras' HIIR; own implementation). Minimum phase, zero reported latency,
// passband ripple practically zero (power-complementary structure).
class HalfbandDesign {
public:
    static constexpr int kMaxCoefs = 32;
    // transition: normalised transition band at the HIGH rate (0 < t < 0.5),
    // passband edge = 0.25 - transition. attenuationDb: stopband rejection.
    static int compute(double* coefs, double attenuationDb, double transition);
};

class Halfband2x {
public:
    void setup(double baseRate, double passbandHz, double attenuationDb = 110.0);
    void reset();
    // base rate -> 2x: out must hold 2*n samples
    void upsample(const double* in, double* out, int n) noexcept;
    // 2x -> base rate: in holds 2*n samples
    void downsample(const double* in, double* out, int n) noexcept;
    int numCoefs() const noexcept { return nc; }

private:
    struct AllpassChain {
        std::array<double, HalfbandDesign::kMaxCoefs> a{}, x1{}, y1{};
        int n = 0;
        double process(double x) noexcept;
        void reset() noexcept { x1.fill(0); y1.fill(0); }
    };
    AllpassChain upA, upB, dnA, dnB;
    double dnOddDelay = 0;
    int nc = 0;
};

} // namespace peq
