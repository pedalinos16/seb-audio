// CPU benchmark: 6 bands, stereo, 48 kHz, per processing mode.
#include "dsp/BandsEngine.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
int main() {
    using namespace bands;
    const double fs = 48000; const int block = 256, secs = 10, n = int(fs) * secs;
    const char* names[] = { "Dynamic Phase", "Linear Phase", "Minimum Phase" };
    for (int m = 0; m < 3; ++m) for (int os = 0; os < 3; ++os) {
        BandsParams p; p.phase = PhaseMode(m); p.oversampling = os; const double e[] = { 20, 120, 500, 2000, 6000, 12000, 20000 };
        for (int b = 0; b < kMaxBands; ++b) { auto& s = p.bands[size_t(b)]; s.enabled = true; s.loHz = e[b]; s.hiHz = e[b + 1]; s.thresholdDb = -30; s.lookaheadMs = 2; }
        BandsEngine eng; eng.prepare(fs, block, 2); eng.setParams(p);
        std::mt19937 r(1); std::normal_distribution<double> g(0, 0.2);
        std::vector<double> L(block), R(block);
        const auto t0 = std::chrono::steady_clock::now();
        for (int s = 0; s < n; s += block) { for (int i = 0; i < block; ++i) { L[size_t(i)] = g(r); R[size_t(i)] = g(r); } double* ch[2] = { L.data(), R.data() }; eng.process(ch, 2, block); }
        const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("%-14s os %dx: %.2f %% of one core (realtime factor %.0fx)\n", names[m], 1 << os, 100 * dt / secs, secs / dt);
    }
}
