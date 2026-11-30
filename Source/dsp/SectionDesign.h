#pragma once
#include "AnalogPrototype.h"

namespace peq {

// Digital section in TPT state-variable form (Cytomic), valid & modulation-stable for g>0, k>0.
// order 2: y = m0*x + m1*bp + m2*lp      order 1: y = m0*x + m1*lp
struct SvfCoeffs { int order = 2; double g = 0.1, k = 1.4142, m0 = 1, m1 = 0, m2 = 0; };

// Analog-matched design: poles by impulse invariance (z = e^{pT}) expressed in the BLT/SVF
// domain (s' = tanh(pT/2)); numerator by weighted least squares on |H|^2 (relative error)
// over 10 Hz .. min(20 kHz, 0.45 fs), then minimum-phase spectral factorisation.
// fs should be >= 176.4 kHz for <=0.1 dB accuracy (see DESIGN_NOTES.md).
inline constexpr int kDesignGrid = 48;
// Frequency grid used by the fit; depends only on fs, so compute it once in prepare().
struct DesignGrid {
    double fs = 0;
    double w[kDesignGrid]{};   // rad/s
    double tn[kDesignGrid]{};  // tan(pi f / fs)
    void compute(double sampleRate);
};

SvfCoeffs designSection(const AnalogSection& s, const DesignGrid& grid);
SvfCoeffs designSection(const AnalogSection& s, double fs);

std::complex<double> evalSvf(const SvfCoeffs& c, double freqHz, double fs);

} // namespace peq
