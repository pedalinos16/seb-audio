#pragma once
#include "presets/FactoryPresets.h"
#include "RiderParameters.h"

namespace rider {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    // speed (attack): 0 Slow, 1 Fast
    auto p = [](const char* n, float target, float rmin, float rmax, float speed, std::vector<std::pair<juce::String, float>> x = {}) {
        sa::Preset r { n, { { kTarget, target }, { kRangeMin, rmin }, { kRangeMax, rmax }, { kAttack, speed } } };
        r.values.insert(r.values.end(), x.begin(), x.end()); return r;
    };
    return {
        p("Vocal: Pop Lead", -18, -6, 6, 0),
        p("Vocal: Ballad", -20, -8, 8, 0, { { kMusicSens, 3.0f } }),
        p("Vocal: Rap / Fast", -16, -6, 6, 1, { { kLookahead, 10.0f } }),
        p("Vocal: Rock / Dense Mix", -15, -9, 9, 1, { { kMusicSens, 6.0f } }),
        p("Vocal: Backing Vocals", -22, -4, 4, 0),
        p("Vocal: Gentle Touch-Up", -18, -3, 3, 0),
        p("Speech: Podcast", -20, -10, 10, 1, { { kUseMusic, 0.0f }, { kLookahead, 20.0f } }),
        p("Speech: Voice-Over", -18, -12, 12, 0, { { kUseMusic, 0.0f } }),
    };
}
} // namespace rider
