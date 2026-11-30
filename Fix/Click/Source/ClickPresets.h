#pragma once
#include "presets/FactoryPresets.h"
#include "ClickParameters.h"

namespace fixclick {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    // mode: 0 Clicks, 1 Mouth Clicks
    auto p = [](const char* n, float mode, float sens, float widen, float skew) {
        return sa::Preset { n, { { kMode, mode }, { kSensitivity, sens }, { kWiden, widen }, { kSkew, skew } } };
    };
    return {
        p("Vocal: Mouth Clicks (Gentle)", 1, 5, 0.2f, 0),
        p("Vocal: Mouth Clicks (Strong)", 1, 7, 0.4f, 0),
        p("Speech: Podcast / Voice-Over Mouth Noise", 1, 6, 0.3f, 0),
        p("Digital: Edit Clicks & Dropouts", 0, 5, 0.1f, 20),
        p("Digital: Sync Errors (Strong)", 0, 7, 0.2f, 30),
        p("Vinyl: Clicks", 0, 6, 0.5f, -60),
        p("Vinyl: Heavy Damage", 0, 8, 1.0f, -80),
        p("Music: Gentle (Protect Transients)", 0, 3.5f, 0.1f, 0),
    };
}
} // namespace fixclick
