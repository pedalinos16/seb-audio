// CPU benchmark at 48 kHz stereo: every style, plus oversampling and character variants.
#include "dsp/PressEngine.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
int main() {
    using namespace press;
    const double fs = 48000; const int block = 512, secs = 4, n = int(fs) * secs;
    auto bench = [&](const PressParams& p, const char* label) {
        PressEngine e; e.prepare(fs, block, 2); e.setParams(p);
        std::mt19937 r(1); std::normal_distribution<double> g(0, 0.2); std::vector<double> L(block), R(block);
        const auto t0 = std::chrono::steady_clock::now();
        for (int s = 0; s < n; s += block) { for (int i = 0; i < block; ++i) { L[size_t(i)] = g(r); R[size_t(i)] = g(r); } double* ch[2] = {L.data(), R.data()}; e.process(ch, 2, block); }
        const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("%-34s %6.2f %% of one core, latency %d\n", label, 100 * dt / secs, e.latencySamples());
    };
    for (int st = 0; st < kNumStyles; ++st) { PressParams p; p.style = st; p.thresholdDb = -24; bench(p, kStyles[st].name); }
    for (int os = 1; os <= 5; ++os) { PressParams p; p.thresholdDb = -24; p.oversamplingLog2 = os; p.character = Character::Tube; char b[64]; std::snprintf(b, 64, "Clean + Tube, oversampling %dx", 1 << os); bench(p, b); }
    PressParams p; p.thresholdDb = -24; for (auto& b : p.sc) { b.enabled = true; b.type = ScType::Bell; b.gainDb = 6; } bench(p, "Clean + 6 side-chain EQ bands");
}
