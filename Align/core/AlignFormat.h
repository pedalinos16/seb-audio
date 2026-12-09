#pragma once
// Display formatting for every Align value (house rule: always a unit, never raw floats or scientific notation, values
// that round to zero are shown as 0 without sign). Used by the parameters, the GUI scales and the CLI; tested in [format].
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace align::fmt {
inline std::string fixed(double v, int decimals) {
    if (!std::isfinite(v)) return "0";
    const double q = std::pow(10.0, decimals);
    double r = std::round(v * q) / q;
    if (std::fabs(r) < 0.5 / q) r = 0.0;          // no "-0", near-zero -> 0
    char b[64];
    std::snprintf(b, sizeof b, "%.*f", decimals, r);
    return b;
}
inline std::string percent(double v) { return fixed(v, 0) + " %"; }
inline std::string ms(double v) { return fixed(v, std::fabs(v) < 9.95 && std::fabs(v) >= 0.05 ? 1 : 0) + " ms"; }
inline std::string signedMs(double v) {
    const std::string s = ms(v);
    return (s[0] != '-' && s.rfind("0 ms", 0) != 0) ? "+" + s : s;
}
inline std::string cents(double v) {
    const std::string s = fixed(v, 0);
    return (s != "0" && s[0] != '-' ? "+" : "") + s + " ct";
}
inline std::string db(double v) {
    if (v <= -120.0) return "-inf dB";
    const std::string s = fixed(v, 1);
    return (s != "0.0" && s[0] != '-' ? "+" : "") + (s == "0.0" ? std::string("0") : s) + " dB";
}
// time position: "1:02.345" (minutes:seconds.milliseconds), negative times clamped to 0
inline std::string clock(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0.0005) seconds = 0;
    const long msTotal = long(std::llround(seconds * 1000.0));
    char b[64];
    std::snprintf(b, sizeof b, "%ld:%02ld.%03ld", msTotal / 60000, (msTotal / 1000) % 60, msTotal % 1000);
    return b;
}
// axis labels: seconds with as many decimals as the tick step needs
inline std::string seconds(double v, double step) {
    const int dec = step >= 1 ? 0 : step >= 0.1 ? 1 : 2;
    return fixed(v, dec) + " s";
}
inline std::string hz(double v) { return v >= 1000 ? fixed(v / 1000.0, 2) + " kHz" : fixed(v, 0) + " Hz"; }
// note name with octave (A4 = 440 Hz), e.g. "A4"
inline std::string note(double midi) {
    static const char* n[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int m = std::max(0, int(std::lround(midi)));
    return std::string(n[m % 12]) + std::to_string(m / 12 - 1);
}
}
