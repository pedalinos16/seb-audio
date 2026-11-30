#pragma once
#include "presets/FactoryPresets.h"
#include "Parameters.h"

namespace peq {
inline std::vector<sa::Preset> factoryPresets() {
    using V = std::vector<std::pair<juce::String, float>>;
    // band shapes: 0 Bell, 1 Low Shelf, 2 High Shelf, 3 Low Cut, 4 High Cut, 5 Notch, 6 Band Pass, 7 Tilt
    auto slopeIdx = [](int s) { const int t[] = { 6, 12, 18, 24, 36, 48, 72, 96 }; for (int i = 0; i < 8; ++i) if (t[i] == s) return i; return 1; };
    struct B { int type; float f, g, q; int slope = 12; int place = 0; bool dyn = false; float range = 0, thr = -30, atk = 10, rel = 120; };
    auto make = [&](const char* name, std::vector<B> bands, V extra = {}) {
        sa::Preset p { name, extra };
        for (size_t i = 0; i < bands.size(); ++i) {
            const auto& b = bands[i]; const int n = int(i);
            V v { { params::id(n, "on"), 1.0f }, { params::id(n, "type"), float(b.type) }, { params::id(n, "freq"), b.f },
                  { params::id(n, "gain"), b.g }, { params::id(n, "q"), b.q }, { params::id(n, "slope"), float(slopeIdx(b.slope)) },
                  { params::id(n, "place"), float(b.place) } };
            if (b.dyn) for (auto& x : V { { params::id(n, "dyn"), 1.0f }, { params::id(n, "range"), b.range }, { params::id(n, "thr"), b.thr },
                                          { params::id(n, "atk"), b.atk }, { params::id(n, "rel"), b.rel } }) v.push_back(x);
            p.values.insert(p.values.end(), v.begin(), v.end());
        }
        return p;
    };
    const float Q = 0.707f;
    return {
        make("Vocal: Clean Lead", { { 3, 80, 0, Q, 24 }, { 0, 250, -2, 1.2f }, { 0, 3500, 2, 1.0f }, { 2, 12000, 2.5f, Q } }),
        make("Vocal: Warm Lead", { { 3, 70, 0, Q, 18 }, { 0, 180, 1.5f, 0.9f }, { 0, 2800, -1.5f, 2.0f }, { 2, 10000, 1.5f, Q } }),
        make("Vocal: Air & Presence", { { 3, 100, 0, Q, 24 }, { 0, 5000, 2.5f, 0.8f }, { 2, 14000, 3, Q } }),
        make("Vocal: Dynamic De-Box", { { 3, 90, 0, Q, 24 }, { 0, 450, 0, 1.5f, 12, 0, true, -4, -32, 10, 120 }, { 0, 3000, 0, 2.0f, 12, 0, true, -3, -34, 3, 80 } }),
        make("Vocal: Backing Vocals", { { 3, 150, 0, Q, 24 }, { 0, 400, -3, 1.0f }, { 2, 9000, 2, Q }, { 4, 16000, 0, Q, 12 } }),
        make("Vocal: Podcast / Speech", { { 3, 90, 0, Q, 24 }, { 0, 200, -2.5f, 1.0f }, { 0, 4000, 2, 1.0f }, { 4, 14000, 0, Q, 12 } }),
        make("Drums: Kick Punch", { { 3, 30, 0, Q, 24 }, { 0, 60, 3, 1.2f }, { 0, 350, -4, 1.5f }, { 0, 4000, 3, 1.5f } }),
        make("Drums: Snare Body & Crack", { { 3, 80, 0, Q, 18 }, { 0, 200, 2, 1.2f }, { 0, 900, -2.5f, 2.0f }, { 0, 5000, 2.5f, 1.0f } }),
        make("Drums: Toms", { { 3, 60, 0, Q, 18 }, { 0, 100, 2, 1.0f }, { 0, 500, -4, 1.5f }, { 0, 4000, 2, 1.2f } }),
        make("Drums: Overheads", { { 3, 180, 0, Q, 18 }, { 0, 400, -2, 1.0f }, { 2, 10000, 2, Q } }),
        make("Drums: Drum Bus", { { 1, 80, 1.5f, Q }, { 0, 400, -1.5f, 0.9f }, { 2, 12000, 1.5f, Q } }),
        make("Guitar: Acoustic", { { 3, 90, 0, Q, 24 }, { 0, 200, -3, 1.2f }, { 0, 5000, 1.5f, 1.0f }, { 2, 12000, 2, Q } }),
        make("Guitar: Electric Rhythm", { { 3, 100, 0, Q, 24 }, { 0, 400, -2, 1.2f }, { 0, 2500, 1.5f, 1.0f }, { 4, 9000, 0, Q, 12 } }),
        make("Guitar: Electric Lead", { { 3, 120, 0, Q, 18 }, { 0, 800, 1.5f, 0.8f }, { 0, 3000, 2, 1.0f }, { 4, 10000, 0, Q, 12 } }),
        make("Bass: Electric Bass", { { 3, 35, 0, Q, 24 }, { 0, 80, 2, 1.0f }, { 0, 250, -2.5f, 1.2f }, { 0, 800, 1.5f, 1.0f } }),
        make("Bass: Synth Bass", { { 3, 28, 0, Q, 24 }, { 0, 50, 1.5f, 1.0f }, { 0, 300, -2, 1.0f } }),
        make("Keys: Piano", { { 3, 50, 0, Q, 18 }, { 0, 300, -2, 1.0f }, { 2, 6000, 1.5f, Q } }),
        make("Keys: Pad Clean-Up", { { 3, 150, 0, Q, 24 }, { 0, 500, -2, 1.0f }, { 4, 14000, 0, Q, 12 } }),
        make("Mix Bus: Gentle Smile", { { 1, 80, 1, Q }, { 0, 400, -1, 0.8f }, { 2, 12000, 1.5f, Q } }),
        make("Master: Low Cut & Air", { { 3, 25, 0, Q, 24 }, { 2, 14000, 1, Q } }),
        make("Master: Linear Phase Tone", { { 1, 100, 0.8f, Q }, { 0, 300, -0.8f, 0.8f }, { 2, 10000, 1, Q } }, { { params::kPhaseMode, 2.0f } }),
        make("Utility: Mono Bass (Side Low Cut)", { { 3, 120, 0, Q, 24, 4 } }),
    };
}
} // namespace peq
