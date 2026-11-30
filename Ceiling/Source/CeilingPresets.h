#pragma once
#include "presets/FactoryPresets.h"
#include "CeilingParameters.h"

namespace ceiling {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    // style: 0 Transparent, 1 Punchy, 2 Dynamic, 3 Allround, 4 Aggressive, 5 Modern, 6 Bus, 7 Safe; oversampling 0 Off .. 5 32x
    auto p = [](const char* n, float style, float gain, float ceil, float tp, float os, std::vector<std::pair<juce::String, float>> x = {}) {
        sa::Preset r { n, { { kStyle, style }, { kGain, gain }, { kCeiling, ceil }, { kTruePeak, tp }, { kOversampling, os } } };
        r.values.insert(r.values.end(), x.begin(), x.end()); return r;
    };
    return {
        p("Master: Streaming (-1 dBTP)", 5, 4, -1.0f, 1, 2),
        p("Master: Transparent", 0, 3, -1.0f, 1, 2),
        p("Master: Loud Pop / Rock", 3, 8, -1.0f, 1, 2),
        p("Master: EDM / Club", 4, 10, -0.5f, 1, 3),
        p("Master: Dynamic / Acoustic", 2, 3, -1.0f, 1, 2),
        p("Master: Punchy Hip-Hop", 1, 7, -1.0f, 1, 2),
        p("Master: CD 16-bit Final", 5, 5, -0.3f, 1, 2, { { kDither, 1.0f }, { kShaping, 1.0f } }),
        p("Master: Broadcast Safe", 7, 2, -2.0f, 1, 2),
        p("Drums: Drum Bus Glue", 6, 4, -1.0f, 0, 1),
        p("Drums: Transient Catcher", 1, 3, -3.0f, 0, 1, { { kAttack, 0.0f }, { kRelease, 30.0f } }),
        p("Bass: Even Bass", 6, 4, -2.0f, 0, 1, { { kRelease, 200.0f } }),
        p("Vocal: Peak Safety", 7, 0, -3.0f, 0, 1, { { kRelease, 50.0f } }),
    };
}
} // namespace ceiling
