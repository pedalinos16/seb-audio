#pragma once
#include "dsp/EqEngine.h"
#include <chrono>
#include <cmath>
#include <complex>
#include <numbers>
#include <thread>
#include <vector>

namespace peqtest {
using namespace peq;

struct RenderResult { std::vector<double> ir; int latency = 0; };

// Impulse response of the full engine (oversampling / kernels included), settled parameters.
inline RenderResult renderIRMode(double fs, const std::vector<BandParams>& bands, PhaseMode mode, int res = 2, int len = 1 << 16) {
    EqEngine e; e.prepare(fs, 512, 1);
    e.setPhaseMode(mode, res);
    for (int i = 0; i < kMaxBands; ++i) e.setBand(i, i < (int)bands.size() ? bands[size_t(i)] : BandParams::off());
    std::vector<double> warm(4096, 0.0);
    auto run = [&](int blocks) { for (int k = 0; k < blocks; ++k) { double* w[1] = {warm.data()}; e.process(w, 1, 4096); } };
    run(40);
    if (mode != PhaseMode::ZeroLatency) {
        // wait until the background designer has settled on the final kernel (no new kernel for 500 ms),
        // not just the first one: on a fast machine the first kernel can come from an earlier snapshot
        const auto t0 = std::chrono::steady_clock::now();
        auto lastChange = t0; uint32_t last = e.kernelCount();
        while (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(30)) {
            run(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            const auto now = std::chrono::steady_clock::now();
            if (e.kernelCount() != last) { last = e.kernelCount(); lastChange = now; }
            else if (last >= 1 && now - lastChange > std::chrono::milliseconds(500)) break;
        }
        run(40);
    }
    e.reset();
    std::vector<double> x(size_t(len), 0.0); x[0] = 1.0;
    for (int s = 0; s < len; s += 512) { double* q[1] = {x.data() + s}; e.process(q, 1, 512); }
    return { x, e.latencySamples() };
}

inline std::vector<double> renderIR(double fs, const std::vector<BandParams>& bands, int len = 1 << 16) {
    return renderIRMode(fs, bands, PhaseMode::ZeroLatency, 2, len).ir;
}

inline std::complex<double> dft(const std::vector<double>& h, double f, double fs) {
    std::complex<double> acc = 0, rot = std::polar(1.0, -2 * std::numbers::pi * f / fs), z = 1;
    for (double v : h) { acc += v * z; z *= rot; }
    return acc;
}

// max magnitude error in dB over 20 Hz..20 kHz (points where analog < -60 dB use abs error*100)
inline double maxMagErrorDb(double fs, const std::vector<BandParams>& bands, double* worstF = nullptr) {
    auto h = renderIR(fs, bands);
    double worst = 0;
    for (int j = 0; j < 120; ++j) {
        const double f = 20.0 * std::pow(1000.0, j / 119.0);
        std::complex<double> ha = 1.0; for (auto& b : bands) ha *= evalBandAnalog(b, f);
        const double hd = std::abs(dft(h, f, fs));
        double e = std::abs(ha) > 1e-3 ? std::abs(20 * std::log10(hd / std::abs(ha))) : std::abs(hd - std::abs(ha)) * 100.0;
        if (e > worst) { worst = e; if (worstF) *worstF = f; }
    }
    return worst;
}

struct MagPhaseErr { double magDb = 0, phaseDeg = 0, fMag = 0, fPhase = 0; };
// compare engine IR (latency removed) with the analog prototype; `linearPhase` compares against |H| only
inline MagPhaseErr magPhaseError(double fs, const std::vector<BandParams>& bands, PhaseMode mode, int res = 2,
                                 double minLevelDb = -40.0) {
    const auto r = renderIRMode(fs, bands, mode, res, mode == PhaseMode::Linear ? (1 << 17) : (1 << 16));
    MagPhaseErr e;
    for (int j = 0; j < 160; ++j) {
        const double f = 20.0 * std::pow(1000.0, j / 159.0);
        if (f > 0.4535 * fs) break;
        std::complex<double> ha = 1.0; for (auto& b : bands) ha *= evalBandAnalog(b, f);
        if (mode == PhaseMode::Linear) ha = std::abs(ha);
        const auto hd = dft(r.ir, f, fs) * std::polar(1.0, 2 * std::numbers::pi * f * r.latency / fs);
        if (20 * std::log10(std::abs(ha) + 1e-30) < minLevelDb) continue;
        const double m = std::abs(20 * std::log10(std::abs(hd) / std::abs(ha)));
        const double p = std::abs(std::arg(hd / ha)) * 180.0 / std::numbers::pi;
        if (m > e.magDb) { e.magDb = m; e.fMag = f; }
        if (p > e.phaseDeg) { e.phaseDeg = p; e.fPhase = f; }
    }
    return e;
}
} // namespace peqtest
