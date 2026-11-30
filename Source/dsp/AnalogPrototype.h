#pragma once
#include <complex>

namespace peq {

enum class BandType { Bell, LowShelf, HighShelf, LowCut, HighCut, Notch, BandPass, TiltShelf };
enum class StereoPlacement { Stereo, Left, Right, Mid, Side };
enum class QMode { Proportional, Constant };

// Single place to calibrate the Q convention against a reference (null tests).
inline constexpr QMode kQMode = QMode::Proportional;
inline constexpr double kMaxShelfQ = 10.0;

// Dynamic EQ settings of a band (Phase B).
struct DynParams {
    bool enabled = false;
    double rangeDb = 0.0;        // max gain offset (negative = compress/cut, positive = expand/boost)
    double thresholdDb = -20.0;  // detector threshold (dBFS of the band-passed detector signal)
    bool autoThreshold = false;  // threshold follows the slow average band level
    double attackMs = 10.0, releaseMs = 100.0, kneeDb = 6.0;
    bool sidechain = false;      // detect from the external sidechain input
};

struct BandParams {
    bool enabled = true;
    BandType type = BandType::Bell;
    double freq = 1000.0, gainDb = 0.0, q = 1.0;
    int slopeDbPerOct = 12;
    StereoPlacement placement = StereoPlacement::Stereo;
    DynParams dyn;
    static BandParams off() { BandParams p; p.enabled = false; return p; }
};

inline bool hasGain(BandType t) {
    return t == BandType::Bell || t == BandType::LowShelf || t == BandType::HighShelf || t == BandType::TiltShelf;
}

// Zero structure of a section, used to constrain the digital numerator fit.
enum class ZeroKind { General, DoubleDC, SingleDC, Notch };

// One analog section (1st or 2nd order). Denominator is monic:
//   order 2: s^2 + (wp/qp) s + wp^2      order 1: s + wp
// Numerator: n2 s^2 + n1 s + n0 (order 1 uses n1, n0).
struct AnalogSection {
    int order = 2;
    double wp = 1.0, qp = 0.7071067811865476;
    double n2 = 0, n1 = 0, n0 = 0;
    ZeroKind zeros = ZeroKind::General;
    double wz = 0; // notch zero frequency (rad/s)
    double scale = 1.0;
    std::complex<double> eval(double w) const; // H(jw), w in rad/s
};

inline constexpr int kMaxSections = 8;

// Returns number of sections written (0 = identity).
int designAnalog(const BandParams& p, AnalogSection* out);
std::complex<double> evalBandAnalog(const BandParams& p, double freqHz);

} // namespace peq
