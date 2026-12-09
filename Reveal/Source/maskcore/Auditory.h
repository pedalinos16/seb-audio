#pragma once
// Reveal / maskcore - auditory scales, transfer functions and the loudness / partial-loudness laws.
// Pure C++, no JUCE, real-time safe after construction. Equations and sources: docs/psychoacoustic_model.md.
#include "MaskTuning.h"
#include <array>
#include <cmath>
#include <vector>

namespace maskcore {

constexpr int kMaxChannels = 400;  // ERB channels (default grid: 83; validation also runs 0.1-Cam grids)
constexpr int kMaxBark = 64;       // Bark channels (default grid: 50)

// ---- scales (Glasberg & Moore 1990) -------------------------------------------------------------------------------
inline double erbHz(double f) noexcept { return 24.7 * (4.37 * f / 1000.0 + 1.0); }
inline double hzToCam(double f) noexcept { return 21.4 * std::log10(4.37 * f / 1000.0 + 1.0); }
inline double camToHz(double c) noexcept { return (std::pow(10.0, c / 21.4) - 1.0) / 0.00437; }
// critical-band rate (Zwicker & Terhardt 1980)
inline double hzToBark(double f) noexcept {
    return 13.0 * std::atan(0.00076 * f) + 3.5 * std::atan((f / 7500.0) * (f / 7500.0));
}
double barkToHz(double z) noexcept;   // numerical inverse

inline double dbToPow(double db) noexcept { return std::pow(10.0, 0.1 * db); }
inline double powToDb(double p, double floorDb = -100.0) noexcept {
    return p > 1e-30 ? std::max(floorDb, 10.0 * std::log10(p)) : floorDb;
}

// ---- transfer functions (ANSI S3.4-2007) --------------------------------------------------------------------------
double outerEarFreeFieldDb(double f) noexcept;   // free field (frontal) -> eardrum
double middleEarDb(double f) noexcept;           // eardrum -> cochlea
double outerEarDiffuseDb(double f) noexcept;      // diffuse field -> eardrum (headphone listening)
inline double omeDb(double f, bool diffuse = false) noexcept { return (diffuse ? outerEarDiffuseDb(f) : outerEarFreeFieldDb(f)) + middleEarDb(f); }
double omeDbFast(double f, bool diffuse = false) noexcept;   // table version for the streaming analyser
double eThrqDb(double f, const MaskTuning& t) noexcept;   // internal threshold excitation (MGB97 / ANSI table)
double kDb(double f, const MaskTuning& t) noexcept;       // K(f) of MGB97 (masked threshold ratio, noise masker)

// ---- per-channel loudness law ---------------------------------------------------------------------------------------
// Constants of one auditory channel (all in linear power units, 0 dB = 1).
struct LoudnessChannel {
    double fc = 1000, eThrq = 2.36, G = 1, A = 4.72, alpha = 0.2, K = 0.5;
    double AtoAlpha = 1, thrqTerm = 0;   // A^alpha, (E_THRQ G + A)^alpha
    void init(double f, const MaskTuning& t) noexcept;
    // specific loudness of a signal in quiet (MGB97 eqs. 3-5 / ANSI S3.4-2007), sone per Cam (monaural)
    double specific(double e, const MaskTuning& t) const noexcept;
    // inverse of specific(): excitation that gives specific loudness n (bisection in dB where no closed form)
    double inverseSpecific(double n, const MaskTuning& t) const noexcept;
    // partial specific loudness of the signal (MGB97 eqs. 17-20) with noise excitation eNoise and threshold eThrn
    double partial(double eSig, double eNoise, double eThrn, const MaskTuning& t) const noexcept;
};

// ---- excitation pattern (roex filters, ANSI S3.4-2007 / Glasberg & Moore 1990) ------------------------------------
struct Component { double f; double I; double tonality; };   // frequency [Hz], intensity at the cochlea, 0..1

class ExcitationBank {
public:
    void init(const MaskTuning& t, double nyquist);
    int channels() const noexcept { return nch; }
    double fc(int i) const noexcept { return fcs[size_t(i)]; }
    const LoudnessChannel& law(int i) const noexcept { return laws[size_t(i)]; }
    // comps must be sorted by frequency. E: excitation per channel; tonal: excitation-weighted tonality (0..1)
    void excite(const Component* comps, int n, double* E, double* tonal) const noexcept;
    // level per ERB around every component (dB), used for the level-dependent lower roex slope
    void componentLevels(const Component* comps, int n, double* Xdb) const noexcept;
    double roex(double u) const noexcept {   // (1+u) e^-u via table
        if (u >= uMax) return 0.0;
        const double x = u * lutScale; const int i = int(x); const double fr = x - i;
        return lut[size_t(i)] + fr * (lut[size_t(i) + 1] - lut[size_t(i)]);
    }
    double camOf(int i) const noexcept { return camLo + camStep * i; }
    double step() const noexcept { return camStep; }
    // Level model: level-independent filter slopes (p_l = p_u), so that excitation ratios do not depend on calibration
    void setLevelIndependent(bool b) noexcept { levelIndependent = b; }
    // integration weight of channel i for loudness (Cam step inside the ANSI range, else 0)
    double loudWeight(int i) const noexcept { return lw[size_t(i)]; }
private:
    MaskTuning tune;
    bool levelIndependent = false;
    std::vector<double> lw;
    int nch = 0; double camLo = 0.75, camStep = 0.5, uMax = 60, lutScale = 64, pu1k = 1, eFloor = 0.01;
    std::vector<double> fcs, pu, puScale, lut;
    std::vector<LoudnessChannel> laws;
    mutable std::vector<double> xdb;   // scratch (sized in init)
};

// ---- Bark-scale comparison model (Zwicker; spreading after Terhardt 1979) ------------------------------------------
class BarkBank {
public:
    void init(const MaskTuning& t, double nyquist);
    int channels() const noexcept { return nch; }
    double zc(int i) const noexcept { return zLo + zStep * i; }
    double fc(int i) const noexcept { return fcs[size_t(i)]; }
    // excitation level per Bark channel (dB), components at the cochlea (comps sorted)
    void excite(const Component* comps, int n, double* Edb) const noexcept;
    double specific(int i, double eDb) const noexcept;   // Zwicker specific loudness, sone/Bark
    double step() const noexcept { return zStep; }
private:
    MaskTuning tune;
    int nch = 0; double zLo = 0.25, zStep = 0.5;
    std::vector<double> fcs, lTq;   // threshold excitation level per channel (dB at the cochlea)
};

// ---- loudness level (phon) via 1-kHz-tone table of the ERB model ---------------------------------------------------
class PhonTable {
public:
    void init(const ExcitationBank& bank, const MaskTuning& t);   // diotic 1 kHz tones -10..130 dB
    double phonFromSone(double sone) const noexcept;
    double soneFromPhon(double phon) const noexcept;
private:
    std::vector<double> lv, sn;
};

// steady-state helpers (free-field component list -> cochlea components, sorted)
void freeFieldToCochlea(const double* fHz, const double* dbSpl, const double* tonality, int n,
                        std::vector<Component>& out);
// total loudness (sone) of a steady spectrum, diotic presentation
double steadyLoudness(const ExcitationBank& bank, const MaskTuning& t, const std::vector<Component>& comps,
                      double* E = nullptr, double* Nspec = nullptr);

} // namespace maskcore
