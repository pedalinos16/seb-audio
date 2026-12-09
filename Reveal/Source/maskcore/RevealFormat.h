#pragma once
// Reveal - value formatting for parameters and read-outs (house rule: never raw floats or scientific notation,
// values that round to zero are shown as 0, always with a unit). Pure C++ so that it can be unit-tested.
#include <cmath>
#include <cstdio>
#include <string>

namespace reveal::fmt {

// fixed-point text with `dec` decimals; -0.0 becomes 0.0; non-finite values and absurd magnitudes are clamped
inline std::string num(double v, int dec) {
    if (!std::isfinite(v)) v = 0.0;
    v = std::fmax(-1.0e9, std::fmin(1.0e9, v));
    const double s = std::pow(10.0, dec);
    double r = std::round(v * s) / s;
    r += 0.0;   // -0 + 0 = +0: removes the sign of a negative zero
    char b[48];
    std::snprintf(b, sizeof b, "%.*f", dec, r);
    return b;
}
inline std::string withUnit(const std::string& n, const char* unit) { return n + " " + unit; }

inline std::string db(double v, int dec = 1) { return withUnit(num(v, dec), "dB"); }
inline std::string dbSigned(double v, int dec = 1) {
    const std::string n = num(v, dec);
    return withUnit((n[0] != '-' && n != num(0.0, dec) ? "+" : "") + n, "dB");
}
inline std::string dbSpl(double v) { return withUnit(num(v, 0), "dB SPL"); }
inline std::string percent(double v) { return withUnit(num(v, 0), "%"); }
inline std::string hz(double f) {
    if (f < 1000.0) return withUnit(num(f, 0), "Hz");
    return withUnit(num(f / 1000.0, f < 10000.0 ? 2 : 1), "kHz");
}
inline std::string ms(double v) {
    if (v >= 1000.0) return withUnit(num(v / 1000.0, 2), "s");
    return withUnit(num(v, v < 10.0 ? 1 : 0), "ms");
}
inline std::string sone(double s) {
    if (!(s > 0.0)) s = 0.0;
    const int dec = s < 10.0 ? 2 : (s < 100.0 ? 1 : 0);
    return withUnit(num(s, dec), "sone");
}
inline std::string phon(double p) { return withUnit(num(std::fmax(0.0, p), 0), "phon"); }

} // namespace reveal::fmt
