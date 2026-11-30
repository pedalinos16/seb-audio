#pragma once
#include "presets/FactoryPresets.h"
#include "BreathParameters.h"

namespace fixbreath {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    // mode: 0 Gain, 1 Target
    auto p = [](const char* n, float mode, float gain, float target, float fade, float sens) {
        return sa::Preset { n, { { kMode, mode }, { kGain, gain }, { kTarget, target }, { kFade, fade }, { kSensitivity, sens } } };
    };
    return {
        p("Vocal: Natural (Target)", 1, -15, -45, 40, 50),
        p("Vocal: Pop Lead (Lower Breaths)", 0, -12, -50, 30, 50),
        p("Vocal: Ballad (Keep a Little Air)", 0, -6, -50, 50, 45),
        p("Vocal: Backing Vocals (Remove)", 0, -30, -50, 20, 60),
        p("Speech: Podcast", 1, -15, -50, 30, 50),
        p("Speech: Audiobook (Quiet Breaths)", 1, -15, -55, 40, 55),
        p("Speech: Voice-Over (Remove)", 0, -35, -60, 15, 60),
        p("Instrument: Wind / Brass Breaths", 0, -10, -50, 40, 40),
    };
}
} // namespace fixbreath
