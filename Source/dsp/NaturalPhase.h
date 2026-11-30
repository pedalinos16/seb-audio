#pragma once
#include "FFT.h"
#include "KernelWorker.h"
#include "SectionDesign.h"
#include "StereoResponse.h"
#include <vector>

namespace peq {

// Natural Phase: short FIR (base rate) that corrects the residual magnitude AND phase difference
// between the oversampled IIR bands and the analog prototypes, up to 20 kHz:
//   C(f) = A(f) * D(f)^-1 * exp(-j w Dc)      (2x2 matrices because of per-band L/R/M/S placement)
// Designed on a background thread (design()), adopted on the audio thread with a crossfade.
class NaturalPhaseCorrector {
public:
    void prepare(double baseRate, double internalRate, double resamplerLatency);
    int latency() const noexcept { return lat; }
    int taps() const noexcept { return ntaps; }
    void reset() noexcept;
    bool design(const EqSnapshot& s);                       // background thread
    void process(double* L, double* R, int n, bool stereo) noexcept; // audio thread, in place

    // Frequency response (2x2) of the correction kernel currently being designed (for tests)
    static Mat2 analogMatrix(const EqSnapshot& s, double f);
    static Mat2 digitalMatrix(const EqSnapshot& s, double f, const DesignGrid& g);

private:
    struct Slot { std::vector<double> k[4]; bool diagonal = true; };
    void adopt() noexcept;
    double fs = 48000, fsInt = 192000, delayC = 64;
    int ntaps = 128, lat = 0, nfft = 512;
    Slot slots[SlotExchange::kSlots];
    SlotExchange ex;
    int cur = -1, from = -1, fadePos = 0, fadeLen = 1024;
    std::vector<double> hist[2]; int pos = 0;
    // designer-only state
    std::unique_ptr<FFT> fft;
    std::vector<cplx> spec[4];
    std::vector<double> window;
    DesignGrid grid;
};
} // namespace peq
