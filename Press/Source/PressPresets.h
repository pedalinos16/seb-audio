#pragma once
#include "presets/FactoryPresets.h"
#include "PressParameters.h"

namespace press {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    // style: 0 Clean 1 Classic 2 Opto 3 Vocal 4 Mastering 5 Bus 6 Punch 7 Pumping 8 Versatile 9 Smooth 10 Op-El 11 Vari-Mu 12 Upward 13 TTM
    // character: 0 Off 1 Tube 2 Diode 3 Bright
    using V = std::vector<std::pair<juce::String, float>>;
    auto p = [](const char* n, float style, float thr, float ratio, float atk, float rel, V x = {}) {
        sa::Preset r { n, { { kStyle, style }, { kThreshold, thr }, { kRatio, ratio }, { kAttack, atk }, { kRelease, rel }, { kAutoGain, 1.0f } } };
        r.values.insert(r.values.end(), x.begin(), x.end()); return r;
    };
    const V scLowCut { { scId(0, "on"), 1.0f }, { scId(0, "type"), 3.0f }, { scId(0, "freq"), 90.0f } };
    auto with = [](V a, const V& b) { a.insert(a.end(), b.begin(), b.end()); return a; };
    return {
        p("Vocal: Lead Pop", 3, -22, 3, 5, 80),
        p("Vocal: Smooth Leveler", 2, -24, 3, 15, 200, { { kAutoRelease, 1.0f } }),
        p("Vocal: Aggressive Rap", 6, -26, 5, 2, 60, { { kCharacter, 1.0f }, { kDrive, 4.0f } }),
        p("Vocal: Warm Tube", 10, -22, 3, 10, 150, { { kCharacter, 1.0f }, { kDrive, 6.0f } }),
        p("Vocal: Parallel Thickener", 1, -34, 8, 3, 80, { { kMix, 40.0f } }),
        p("Drums: Kick Punch", 6, -18, 4, 25, 70),
        p("Drums: Snare Snap", 6, -20, 4, 15, 60),
        p("Drums: Drum Bus Glue", 5, -20, 2, 30, 150, with({ { kAutoRelease, 1.0f } }, scLowCut)),
        p("Drums: Room Crush", 7, -36, 10, 1, 120, { { kMix, 30.0f }, { kCharacter, 2.0f }, { kDrive, 8.0f } }),
        p("Drums: Parallel Smash", 1, -32, 6, 2, 100, { { kMix, 35.0f } }),
        p("Bass: Even Bass", 2, -24, 4, 10, 120),
        p("Bass: Punchy Bass", 6, -20, 4, 20, 80),
        p("Guitar: Acoustic", 9, -22, 2.5f, 15, 150),
        p("Guitar: Electric Sustain", 1, -26, 4, 20, 200),
        p("Keys: Piano Gentle", 0, -20, 2, 20, 150, { { kKnee, 12.0f } }),
        p("Mix Bus: Glue 2:1", 5, -16, 2, 30, 150, with({ { kAutoRelease, 1.0f } }, scLowCut)),
        p("Master: Transparent", 4, -14, 1.5f, 30, 200, { { kKnee, 12.0f }, { kAutoRelease, 1.0f }, { kLookahead, 2.0f }, { kLookaheadMax, 2.0f } }),
        p("Master: Vari-Mu Warmth", 11, -16, 2, 20, 300),
        p("FX: Sidechain Pump", 7, -30, 10, 0.5f, 150, { { kSidechain, 1.0f }, { kAutoGain, 0.0f } }),
        p("FX: Upward Detail", 12, -30, 2, 10, 150),
    };
}
} // namespace press
