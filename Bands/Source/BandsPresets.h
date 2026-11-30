#pragma once
#include "presets/FactoryPresets.h"
#include "BandsParameters.h"

namespace bands {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    // mode: 0 Compress, 1 Limit, 2 Expand, 3 Gate, 4 Upward; stereo: 0 Stereo, 1 Mid, 2 Side
    struct B { float lo, hi; int mode; float thr, ratio, range, atk, rel; int stereo = 0; };
    auto make = [](const char* name, std::vector<B> bs, std::vector<std::pair<juce::String, float>> extra = {}) {
        sa::Preset p { name, extra };
        for (int b = 0; b < kMaxBands; ++b) p.values.push_back({ bandId(b, "on"), 0.0f });
        for (size_t i = 0; i < bs.size(); ++i) {
            const auto& x = bs[i]; const int b = int(i);
            for (auto& v : std::vector<std::pair<juce::String, float>> {
                     { bandId(b, "on"), 1.0f }, { bandId(b, "lo"), x.lo }, { bandId(b, "hi"), x.hi }, { bandId(b, "mode"), float(x.mode) },
                     { bandId(b, "thresh"), x.thr }, { bandId(b, "ratio"), x.ratio }, { bandId(b, "range"), x.range },
                     { bandId(b, "attack"), x.atk }, { bandId(b, "release"), x.rel }, { bandId(b, "stereo"), float(x.stereo) } })
                p.values.push_back(v);
        }
        return p;
    };
    return {
        make("Vocal: Mud & Harsh Control", { { 200, 500, 0, -30, 3, 4, 10, 100 }, { 2500, 5000, 0, -32, 3, 4, 3, 60 } }),
        make("Vocal: Proximity Control", { { 20, 250, 0, -28, 4, 6, 10, 120 } }),
        make("Vocal: Multiband De-Ess", { { 5000, 10000, 0, -30, 6, 8, 0.5f, 40 } }),
        make("Drums: Drum Bus Glue", { { 20, 120, 0, -24, 2, 4, 30, 150 }, { 120, 2000, 0, -26, 2, 3, 20, 120 }, { 2000, 20000, 0, -28, 2, 3, 10, 100 } }),
        make("Drums: Kick Tighten", { { 20, 100, 0, -22, 4, 6, 15, 80 }, { 200, 500, 0, -30, 3, 4, 5, 80 } }),
        make("Drums: Snare Ring Tamer", { { 180, 260, 0, -32, 4, 6, 1, 120 } }),
        make("Drums: Room Upward", { { 100, 8000, 4, -40, 2, 6, 10, 150 } }),
        make("Bass: Even Low End", { { 20, 120, 0, -24, 4, 6, 20, 150 }, { 120, 400, 0, -26, 3, 4, 10, 100 } }),
        make("Guitar: Acoustic Boom", { { 80, 250, 0, -30, 4, 6, 10, 100 } }),
        make("Guitar: Electric Harshness", { { 2000, 5000, 0, -30, 3, 4, 3, 60 } }),
        make("Mix Bus: Gentle 3-Band", { { 20, 150, 0, -22, 1.5f, 2, 30, 200 }, { 150, 3000, 0, -22, 1.5f, 2, 20, 150 }, { 3000, 20000, 0, -24, 1.5f, 2, 10, 120 } }),
        make("Master: Transparent 4-Band", { { 20, 120, 0, -20, 1.5f, 2, 30, 200 }, { 120, 1200, 0, -20, 1.5f, 2, 20, 150 },
                                             { 1200, 6000, 0, -20, 1.5f, 2, 10, 120 }, { 6000, 20000, 0, -22, 1.5f, 2, 5, 100 } }, { { kPhase, 1.0f } }),
        make("Utility: Tame Side Lows", { { 20, 200, 0, -40, 8, 12, 10, 100, 2 } }),
        make("Utility: Low Rumble Gate", { { 20, 80, 3, -50, 4, 20, 1, 100 } }),
    };
}
} // namespace bands
