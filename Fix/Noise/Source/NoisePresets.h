#pragma once
#include "presets/FactoryPresets.h"
#include "NoiseParameters.h"

namespace fixnoise {
inline std::vector<sa::Preset> factoryPresets() {
    using namespace params;
    // curve: extra reduction at 100 / 200 / 400 / 800 / 1.6 k / 3.2 k / 6.4 k / 12.8 kHz
    auto p = [](const char* n, float mode, float red, float tonal, float thr, float art, std::array<float, 8> c) {
        sa::Preset x { n, { { kMode, mode }, { kReduction, red }, { kTonal, tonal }, { kThreshold, thr }, { kArtifact, art } } };
        for (int i = 0; i < 8; ++i) if (std::abs(c[size_t(i)]) > 1e-6f) x.values.push_back({ curveId(i), c[size_t(i)] });
        return x;
    };
    return {
        p("Voice: Light (6 dB)", 0, 6, 12, 0, 50, {}),
        p("Voice: Standard (12 dB)", 0, 12, 20, 0, 50, {}),
        p("Voice: Strong (20 dB)", 0, 20, 30, 2, 70, {}),
        p("Voice: Room Tone / Air Conditioning", 0, 12, 30, 0, 60, { 3, 2, 0, 0, 0, 0, 0, 0 }),
        p("Hiss: Tape / Preamp", 0, 10, 20, 0, 60, { -6, -6, -4, -2, 0, 2, 3, 3 }),
        p("Hum + Fan: Computer / Projector", 0, 10, 30, 0, 50, {}),
        p("Music: Gentle (learn a noise-only passage)", 1, 6, 12, 0, 70, {}),
        p("Music: Standard (learn a noise-only passage)", 1, 10, 18, 0, 70, {}),
        p("Field Recording: Broadband", 0, 9, 15, 0, 60, { 0, 0, 0, 0, 0, 0, 2, 3 }),
    };
}
} // namespace fixnoise
