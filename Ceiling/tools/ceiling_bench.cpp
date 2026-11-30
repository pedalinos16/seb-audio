// CPU benchmark at 48 kHz, stereo, per oversampling factor and true-peak setting.
#include "dsp/CeilingEngine.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
int main() {
    using namespace ceiling;
    const double fs = 48000; const int block = 512, secs = 4, n = int(fs) * secs;
    for (int os = 0; os <= 5; ++os) for (bool tp : {false, true}) {
        CeilingParams p; p.gainDb = 8; p.ceilingDb = -1; p.oversamplingLog2 = os; p.truePeak = tp;
        CeilingEngine e; e.prepare(fs, block, 2); e.setParams(p);
        std::mt19937 r(1); std::normal_distribution<double> g(0, 0.2);
        std::vector<double> L(block), R(block);
        const auto t0 = std::chrono::steady_clock::now();
        for (int s = 0; s < n; s += block) { for (int i = 0; i < block; ++i) { L[size_t(i)] = g(r); R[size_t(i)] = g(r); } double* ch[2] = {L.data(), R.data()}; e.process(ch, 2, block); }
        const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("oversampling %2dx true peak %d: %6.2f %% of one core, latency %d samples\n", 1 << os, int(tp), 100 * dt / secs, e.latencySamples());
    }
}
