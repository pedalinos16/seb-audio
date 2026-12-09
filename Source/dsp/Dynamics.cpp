#include "Dynamics.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace peq {

void BandDetector::prepare(double sampleRate) { fs = sampleRate; reset(); }

void BandDetector::reset() {
    i1[0] = i1[1] = i2[0] = i2[1] = 0; ms = 0; pk = 0; env = 0; slowPow = 1e-6; offset = 0; running = false; lastLevelDb = -120;
}

double BandDetector::gainComputer(double levelDb, double thresholdDb, double kneeDb, double rangeDb) noexcept {
    const double over = levelDb - thresholdDb;
    double o;
    if (kneeDb > 0 && std::abs(over) < 0.5 * kneeDb) o = (over + 0.5 * kneeDb) * (over + 0.5 * kneeDb) / (2.0 * kneeDb);
    else o = std::max(0.0, over);
    const double mag = std::min(std::abs(rangeDb), o);
    return rangeDb < 0 ? -mag : mag;
}

double BandDetector::process(const double* a, const double* b, int n, double freq, double q, const DynParams& d) noexcept {
    const bool on = d.enabled && std::abs(d.rangeDb) > 1e-9;
    if (!on) {
        // release any remaining offset smoothly, then go idle
        if (std::abs(offset) > 0.0) {
            const double rel = std::exp(-n / (std::max(1.0, d.releaseMs) * 1e-3 * fs));
            offset *= rel;
            if (std::abs(offset) < 1e-4) offset = 0.0;
        }
        running = false;
        return offset;
    }
    if (!running) { i1[0] = i1[1] = i2[0] = i2[1] = 0; ms = 0; pk = 0; env = 0; running = true; }

    const double g = std::tan(std::numbers::pi * std::clamp(freq, 10.0, 0.45 * fs) / fs);
    const double k = 1.0 / std::clamp(q, 0.1, 40.0);
    const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1;
    const double cMs = 1.0 - std::exp(-1.0 / (0.005 * fs));
    const double cAtk = 1.0 - std::exp(-1.0 / (std::max(0.01, d.attackMs) * 1e-3 * fs));
    const double cRel = 1.0 - std::exp(-1.0 / (std::max(1.0, d.releaseMs) * 1e-3 * fs));
    const double cSlow = 1.0 - std::exp(-1.0 / (3.0 * fs));
    const double pkDecay = std::exp(-1.0 / (0.03 * fs)); // peak hold release 30 ms
    const int nc = b ? 2 : 1;
    for (int j = 0; j < n; ++j) {
        double peak = 0, pw = 0;
        for (int c = 0; c < nc; ++c) {
            const double x = c == 0 ? a[j] : b[j];
            const double v3 = x - i2[c];
            const double v1 = a1 * i1[c] + a2 * v3;
            const double v2 = i2[c] + g * v1;
            i1[c] = 2.0 * v1 - i1[c]; i2[c] = 2.0 * v2 - i2[c];
            const double bp = k * v1; // unity gain at centre
            peak = std::max(peak, std::abs(bp)); pw = std::max(pw, bp * bp);
        }
        ms += cMs * (pw - ms);
        pk = std::max(peak, pk * pkDecay);
        const double lvl = 0.5 * (pk + std::sqrt(2.0 * ms));
        env += (lvl > env ? cAtk : cRel) * (lvl - env);
        slowPow += cSlow * (pw - slowPow);
    }
    lastLevelDb = 20.0 * std::log10(std::max(env, 1e-6)) + kDynDetectorOffsetDb;
    const double thr = d.autoThreshold ? 10.0 * std::log10(std::max(2.0 * slowPow, 1e-12)) : d.thresholdDb;
    offset = gainComputer(lastLevelDb, thr, d.kneeDb, d.rangeDb);
    return offset;
}

} // namespace peq
