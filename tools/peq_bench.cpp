// CPU benchmark at 48 kHz stereo for every phase mode (percent of one core).
#include "dsp/EqEngine.h"
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

static double runSeconds(peq::PhaseMode mode, int res, int nb, peq::BandType t, int slope, bool modulate) {
    const double fs = 48000; peq::EqEngine e; e.prepare(fs, 512, 2); e.setPhaseMode(mode, res);
    std::vector<float> L(512, 0.01f), R(512, 0.01f); float* ch[2] = {L.data(), R.data()};
    auto setBands = [&](int b) {
        for (int i = 0; i < peq::kMaxBands; ++i) {
            peq::BandParams p; p.enabled = i < nb; p.type = t; p.slopeDbPerOct = slope;
            p.freq = 200.0 * (i + 1) * (modulate ? 1.0 + 0.3 * ((b % 50) / 50.0) : 1.0); p.gainDb = 6; p.q = 1;
            e.setBand(i, p);
        }
    };
    setBands(0);
    for (int b = 0; b < 50; ++b) e.process(ch, 2, 512);                 // warm-up, let kernels arrive
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const int blocks = int(fs * 5 / 512);
    auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < blocks; ++b) { setBands(b); e.process(ch, 2, 512); }
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 5.0;
}

int main() {
    const char* names[] = {"Zero Latency", "Natural Phase", "Linear (High)"};
    std::printf("48 kHz stereo, audio-thread CPU %% of one core (background kernel design not included)\n");
    for (int m = 0; m < 3; ++m) {
        const auto mode = peq::PhaseMode(m);
        const double base = runSeconds(mode, 2, 0, peq::BandType::Bell, 12, false);
        const double bell = runSeconds(mode, 2, 24, peq::BandType::Bell, 12, false);
        const double bellMod = runSeconds(mode, 2, 24, peq::BandType::Bell, 12, true);
        const double cut = runSeconds(mode, 2, 24, peq::BandType::LowCut, 96, false);
        std::printf("%-14s: 0 bands %.2f %% | per Bell %.3f %% (modulated %.3f %%) | per LowCut96 %.3f %%\n", names[m], base * 100,
                    (bell - base) * 100 / 24, (bellMod - base) * 100 / 24, (cut - base) * 100 / 24);
    }
    for (int r = 0; r < 5; ++r) {
        const double t = runSeconds(peq::PhaseMode::Linear, r, 8, peq::BandType::Bell, 12, false);
        std::printf("Linear res %d (%d taps): %.2f %% total (independent of band count)\n", r, peq::LinearPhaseEngine::tapsFor(48000, r), t * 100);
    }
}
