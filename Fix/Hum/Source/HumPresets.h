#pragma once
#include "presets/FactoryPresets.h"
#include "HumParameters.h"

namespace fixhum {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    // base: 0 Auto, 1 50 Hz, 2 60 Hz, 3 Manual
    auto p = [](const char* n, float harm, float fund, float harmDb, float slope, float q, float protect, std::vector<std::pair<juce::String, float>> x = {}) {
        sa::Preset r { n, { { kHarmonics, harm }, { kFundamental, fund }, { kHarmonicsDb, harmDb }, { kSlope, slope }, { kQ, q }, { kProtect, protect } } };
        r.values.insert(r.values.end(), x.begin(), x.end()); return r;
    };
    return {
        p("Standard: Auto Detect", 16, 50, 40, 2, 25, 0),
        p("Standard: Gentle", 8, 30, 20, 3, 35, 1),
        p("Standard: Strong Buzz", 32, 55, 50, 1, 20, 0),
        p("Vocal: Dialogue / Podcast", 20, 50, 40, 2, 25, 0),
        p("Vocal: Singing (Protect Notes)", 12, 45, 35, 3, 35, 1),
        p("Guitar: Amp / Pickup Buzz", 24, 45, 40, 1.5f, 25, 1),
        p("Bass: DI Hum (Fundamental Only)", 3, 45, 25, 6, 40, 1),
        p("Field Recording: Mains Hum", 12, 45, 35, 3, 25, 0),
        p("Mastering: Linear Phase", 12, 35, 25, 3, 30, 1, { { kLinear, 1.0f } }),
        p("Video: 60 Hz (US / Japan East)", 16, 50, 40, 2, 25, 0, { { kBase, 2.0f } }),
        p("Video: 50 Hz (Europe)", 16, 50, 40, 2, 25, 0, { { kBase, 1.0f } }),
    };
}
} // namespace fixhum
