#pragma once
#include "presets/FactoryPresets.h"
#include "CrackleParameters.h"

namespace fixcrackle {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    // quality: 0 Low, 1 Medium, 2 High
    auto p = [](const char* n, float amount, float quality) { return sa::Preset { n, { { kAmount, amount }, { kQuality, quality } } }; };
    return {
        p("Vinyl: Light Crackle", 45, 1),
        p("Vinyl: Medium Crackle", 60, 2),
        p("Vinyl: Heavy Crackle", 80, 2),
        p("Shellac / 78 rpm", 85, 2),
        p("Tape: Static Crackle", 55, 1),
        p("Digital: Interface Crackle (Buffer Errors)", 70, 2),
        p("Speech: Old Recording", 60, 2),
        p("Live: Low CPU", 60, 0),
    };
}
} // namespace fixcrackle
