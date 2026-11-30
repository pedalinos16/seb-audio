#pragma once
#include "presets/FactoryPresets.h"
#include "EssParameters.h"

namespace ess {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    // mode: 0 Allround, 1 Single Vocal; processing: 0 Wide Band, 1 Split Band, 2 Spectral
    auto p = [](const char* n, float mode, float thr, float range, float hp, float lp, float proc, float autoT, std::vector<std::pair<juce::String, float>> x = {}) {
        sa::Preset r { n, { { kMode, mode }, { kThreshold, thr }, { kRange, range }, { kHp, hp }, { kLp, lp }, { kProcessing, proc }, { kAutoThreshold, autoT } } };
        r.values.insert(r.values.end(), x.begin(), x.end()); return r;
    };
    return {
        p("Vocal: Female Lead", 1, -32, 8, 6500, 16000, 1, 0),
        p("Vocal: Male Lead", 1, -32, 8, 4800, 12000, 1, 0),
        p("Vocal: Gentle (Spectral)", 1, -28, 5, 5500, 16000, 2, 0),
        p("Vocal: Strong", 1, -38, 12, 5000, 16000, 0, 0),
        p("Vocal: S & SH", 1, -34, 9, 2200, 12000, 1, 0),
        p("Vocal: Rap", 1, -30, 8, 5000, 14000, 1, 0, { { kLookahead, 5.0f } }),
        p("Vocal: Backing Vocals", 1, -36, 10, 5500, 16000, 0, 0),
        p("Vocal: Dynamic Performance (Auto)", 1, -12, 8, 5500, 16000, 1, 1),
        p("Speech: Podcast", 1, -30, 10, 4500, 10000, 0, 0),
        p("Drums: Hi-Hats & Cymbals", 0, -24, 6, 7000, 16000, 1, 0),
        p("Guitar: Acoustic Strings", 0, -26, 5, 3500, 9000, 1, 0),
        p("Mix Bus: Smooth Highs", 0, -20, 3, 6000, 20000, 1, 0),
        p("Master: Subtle De-Harsh", 0, -18, 2, 5000, 12000, 2, 0),
    };
}
} // namespace ess
