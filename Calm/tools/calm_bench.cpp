// CPU @48 kHz stereo for Calm (percent of one core) and latency per resolution.
#include "dsp/CalmEngine.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
int main() {
    const double fs = 48000; std::mt19937 rng(1); std::normal_distribution<float> g(0, 0.1f);
    std::vector<float> L(512), R(512);
    const char* rn[] = {"Low", "Normal", "High"};
    const char* modes[] = {"Minimum phase", "Low latency", "Linear phase"};
    for (int zl = 0; zl < 3; ++zl)
        for (int r = 0; r < 3; ++r) {
            auto p = calm::defaultParams(); p.resolution = r; p.lowLatency = zl == 1; p.phase = zl == 2 ? calm::Phase::Linear : calm::Phase::Minimum;
            calm::CalmEngine e; e.prepare(fs, 512, 2); e.setParams(p);
            const int blocks = int(fs * 5 / 512);
            auto t0 = std::chrono::steady_clock::now();
            for (int b = 0; b < blocks; ++b) { for (int i = 0; i < 512; ++i) { L[size_t(i)] = g(rng); R[size_t(i)] = g(rng); } float* ch[2] = {L.data(), R.data()}; e.process(ch, 2, 512); }
            const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 5.0;
            std::printf("%-13s %-7s: latency %5d samples (%5.1f ms), CPU %.2f %%\n", modes[zl], rn[r], e.latencySamples(), 1000.0 * e.latencySamples() / fs, t * 100);
        }
}
