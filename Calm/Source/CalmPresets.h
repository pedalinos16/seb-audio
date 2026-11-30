#pragma once
#include "presets/FactoryPresets.h"
#include "CalmParameters.h"

namespace calm {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    // mode: 0 Soft, 1 Hard
    auto p = [](const char* n, float mode, float depth, float detail, float atk, float rel, float harm, std::vector<std::pair<juce::String, float>> x = {}) {
        sa::Preset r { n, { { kMode, mode }, { kDepth, depth }, { kDetail, detail }, { kAttack, atk }, { kRelease, rel }, { kHarmonic, harm } } };
        r.values.insert(r.values.end(), x.begin(), x.end()); return r;
    };
    return {
        p("Vocal: Smooth", 0, 4, 5, 3, 60, 60),
        p("Vocal: Harsh Fix", 1, 7, 6, 2, 40, 60),
        p("Vocal: Rap / Aggressive", 1, 6, 7, 1, 30, 40),
        p("Vocal: Sibilance & Air", 0, 5, 7, 1, 30, 50, { { kDetailTiltHi, 40.0f }, { kDetailTiltLo, -50.0f } }),
        p("Drums: Drum Bus", 0, 4, 4, 5, 80, 0),
        p("Drums: Overheads & Cymbals", 0, 5, 6, 2, 50, 0, { { kDetailTiltHi, 30.0f } }),
        p("Drums: Snare Ring", 1, 6, 8, 3, 90, 0),
        p("Guitar: Acoustic", 0, 5, 6, 4, 60, 50),
        p("Guitar: Electric Fizz", 1, 6, 7, 3, 50, 30, { { kDetailTiltLo, -40.0f } }),
        p("Bass: Mud Control", 0, 5, 3, 8, 120, 70, { { kDetailTiltHi, -40.0f } }),
        p("Keys: Piano", 0, 3, 5, 5, 80, 80),
        p("Mix Bus: Gentle", 0, 2.5f, 4, 10, 100, 50, { { kMix, 80.0f } }),
        p("Master: Transparent", 0, 2, 3, 10, 120, 60, { { kQuality, 1.0f }, { kPhase, 1.0f } }),
    };
}
} // namespace calm
