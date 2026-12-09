#pragma once
#include "maskcore/Auditory.h"
#include <juce_graphics/juce_graphics.h>

namespace reveal::ui {
// Frequency axis of the displays: ERB-number (default), Bark (critical-band rate) or logarithmic Hz.
enum class Axis { Erb = 0, Bark = 1, LogHz = 2 };
inline const char* axisName(Axis a) { return a == Axis::Erb ? "ERB" : a == Axis::Bark ? "Bark" : "Hz"; }
inline double axisUnit(Axis a, double f) {
    f = std::max(f, 1.0);
    switch (a) { case Axis::Erb: return maskcore::hzToCam(f); case Axis::Bark: return maskcore::hzToBark(f); case Axis::LogHz: break; }
    return std::log(f);
}
// 0..1 position of frequency f between 20 Hz and 20 kHz
inline float axisPos(Axis a, double f) {
    const double u0 = axisUnit(a, 20.0), u1 = axisUnit(a, 20000.0);
    return float((axisUnit(a, f) - u0) / (u1 - u0));
}
// tick frequencies with labels (always in Hz / kHz; the scale name is shown separately)
inline const double kTicks[] = { 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
inline juce::String tickLabel(double f) { return f >= 1000 ? juce::String(int(f / 1000)) + "k" : juce::String(int(f)); }

// severity colour for loudness loss (0 .. 24 dB): dark -> violet -> red -> yellow
inline juce::Colour lossColour(float db, float alpha = 1.0f) {
    const float x = juce::jlimit(0.0f, 1.0f, db / 24.0f);
    const juce::Colour c0 { 0xff1b1530 }, c1 { 0xff7b2cbf }, c2 { 0xffff4d4f }, c3 { 0xffffe066 };
    juce::Colour c = x < 0.33f ? c0.interpolatedWith(c1, x / 0.33f) : x < 0.66f ? c1.interpolatedWith(c2, (x - 0.33f) / 0.33f)
                                                                     : c2.interpolatedWith(c3, (x - 0.66f) / 0.34f);
    return c.withMultipliedAlpha(alpha);
}
} // namespace reveal::ui
