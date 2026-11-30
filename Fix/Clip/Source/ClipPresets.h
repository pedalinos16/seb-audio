#pragma once
#include "presets/FactoryPresets.h"
#include "ClipParameters.h"

namespace fixclip {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    auto p = [](const char* n, float autoT, float thr, float quality, float gain) { return sa::Preset { n, { { kAuto, autoT }, { kThreshold, thr }, { kQuality, quality }, { kGain, gain } } }; };
    return {
        p("Digital Clipping: Auto (Standard)", 1, -1, 3, -3),
        p("Digital Clipping: Light", 1, -1, 2, -1.5f),
        p("Digital Clipping: Heavy", 1, -1, 5, -9),
        p("Interview: Clipped Recorder (-0.1 dBFS)", 0, -0.2f, 3, -6),
        p("Soft Clipping: Preamp / Tape (Manual -3 dB)", 0, -3, 4, -6),
        p("Soft Clipping: Heavy (Manual -6 dB)", 0, -6, 5, -9),
        p("Mastering: Clipped Mix, Gentle", 1, -1, 3, -2),
        p("Live: Low CPU", 1, -1, 1, -3),
    };
}
} // namespace fixclip
