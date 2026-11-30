#pragma once
#include "presets/FactoryPresets.h"
#include "PlosiveParameters.h"

namespace fixplosive {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    // mode: 0 Gentle, 1 Strong
    auto p = [](const char* n, float sens, float strength, float limit, float mode) {
        return sa::Preset { n, { { kSensitivity, sens }, { kStrength, strength }, { kLimit, limit }, { kMode, mode } } };
    };
    return {
        p("Speech: Podcast", 50, 70, 200, 0),
        p("Speech: Close-Miked Voice-Over", 60, 80, 250, 1),
        p("Speech: Lavalier / Interview", 55, 70, 180, 0),
        p("Vocal: Pop Lead", 45, 65, 160, 0),
        p("Vocal: Rap / Close Mic", 60, 85, 220, 1),
        p("Vocal: Breathy / Intimate", 55, 60, 150, 0),
        p("Vocal: Strong Pops", 75, 100, 300, 1),
        p("Wind Instruments: Breath Pops", 50, 60, 250, 0),
        p("Utility: Wind Gusts (Outdoor)", 70, 90, 400, 1),
    };
}
} // namespace fixplosive
