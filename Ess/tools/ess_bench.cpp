// Latency table and CPU at 48 kHz stereo for Ess.
#include "dsp/EssEngine.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

int main() {
    const double fs = 48000;
    std::printf("Latency @48 kHz (samples / ms):\n%-14s", "lookahead");
    const char* cfg[] = {"wide 1x", "wide 2x", "wide 4x", "split 1x", "split 2x", "split 4x"};
    for (auto c : cfg) std::printf("%12s", c);
    std::printf("\n");
    for (int mode = 0; mode < 2; ++mode)
        for (double la : {0.0, 2.0, 5.0, 10.0, 15.0}) {
            std::printf("%-6s %4.0f ms ", mode ? "vocal" : "allr", la);
            for (int k = 0; k < 6; ++k) {
                ess::EssParams p; p.mode = ess::DetectMode(mode); p.lookaheadMs = la; p.oversampling = k % 3; p.processing = k < 3 ? ess::Processing::Wide : ess::Processing::Split;
                ess::EssEngine e; e.prepare(fs, 512, 2);
                const int l = e.latencyFor(p);
                std::printf("%5d/%5.2f ", l, 1000.0 * l / fs);
            }
            std::printf("\n");
        }
    std::printf("\nCPU @48 kHz stereo (%% of one core):\n");
    std::mt19937 rng(1); std::normal_distribution<float> g(0, 0.1f);
    std::vector<float> L(512), R(512);
    for (int mode = 0; mode < 2; ++mode)
        for (int k = 0; k < 6; ++k) {
            ess::EssParams p; p.mode = ess::DetectMode(mode); p.thresholdDb = -30; p.oversampling = k % 3; p.processing = k < 3 ? ess::Processing::Wide : ess::Processing::Split;
            ess::EssEngine e; e.prepare(fs, 512, 2); e.setParams(p);
            const int blocks = int(fs * 5 / 512);
            auto t0 = std::chrono::steady_clock::now();
            for (int b = 0; b < blocks; ++b) { for (int i = 0; i < 512; ++i) { L[size_t(i)] = g(rng); R[size_t(i)] = g(rng); } float* ch[2] = {L.data(), R.data()}; e.process(ch, 2, 512); }
            const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 5.0;
            std::printf("  %-12s %-9s: %.2f %%\n", mode ? "Single Vocal" : "Allround", cfg[k], t * 100);
        }
}
