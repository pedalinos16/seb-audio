#pragma once
#include "AnalogPrototype.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace peq {
// Band solo: lets only the region a band acts on through (applied to the EQ output).
//   Bell / Notch / Band Pass -> band pass at the band frequency with the band's Q (unity gain at the centre)
//   Low Shelf / Low Cut      -> 24 dB/oct low pass at the band frequency;  High Shelf / High Cut -> 24 dB/oct high pass
//   Tilt Shelf               -> no filter
//   Mid / Side / Left / Right bands -> only that channel is heard (Mid / Side on both outputs as M+S / M-S with the other muted)
// Switching in and out (and between bands) crossfades over 20 ms; with solo off it is an exact pass-through.
class SoloFilter {
public:
    void prepare(double sampleRate) { fs = sampleRate; step = 1.0 / (0.02 * fs); reset(); }
    void reset() noexcept { for (auto& s : st) for (auto& v : s) v = 0; mix = 0; active = -1; }
    // band < 0: solo off
    template <typename T>
    void process(T* L, T* R, int n, int band, const BandParams& p) noexcept {
        if (band != active && mix <= 0.0) {   // switch target only while faded out
            active = band; params = p; for (auto& s : st) for (auto& v : s) v = 0;
        }
        if (band == active && band >= 0) params = p;   // follow frequency / Q changes of the soloed band
        if (active < 0 && mix <= 0.0) return;
        const double target = (band >= 0 && band == active) ? 1.0 : 0.0;
        const double f = std::clamp(params.freq, 10.0, 0.45 * fs);
        const double g = std::tan(std::numbers::pi * f / fs);
        const bool bp = params.type == BandType::Bell || params.type == BandType::Notch || params.type == BandType::BandPass;
        const bool lp = params.type == BandType::LowShelf || params.type == BandType::LowCut;
        const bool hpf = params.type == BandType::HighShelf || params.type == BandType::HighCut;
        const double k = bp ? 1.0 / std::clamp(params.q, 0.1, 40.0) : 1.0 / 0.7071067811865476;
        for (int i = 0; i < n; ++i) {
            mix = target > mix ? std::min(target, mix + step) : std::max(target, mix - step);
            const double xl = double(L[i]), xr = R ? double(R[i]) : xl;
            double a = xl, b = xr;   // channels to filter (L/R, or M/S)
            const auto pl = R ? params.placement : StereoPlacement::Stereo;
            if (pl == StereoPlacement::Mid || pl == StereoPlacement::Side) { a = 0.5 * (xl + xr); b = 0.5 * (xl - xr); }
            auto filt = [&](double x, int c) {
                if (bp) return k * svf(x, c, 0, g, k, 1);
                if (lp) return svf(svf(x, c, 0, g, k, 0), c, 1, g, k, 0);
                if (hpf) return svf(svf(x, c, 0, g, k, 2), c, 1, g, k, 2);
                return x;
            };
            double ya = filt(a, 0), yb = R ? filt(b, 1) : ya;
            double ol, orr;
            switch (pl) {
            case StereoPlacement::Mid: ol = ya; orr = ya; break;
            case StereoPlacement::Side: ol = yb; orr = -yb; break;
            case StereoPlacement::Left: ol = ya; orr = ya; break;
            case StereoPlacement::Right: ol = yb; orr = yb; break;
            case StereoPlacement::Stereo: default: ol = ya; orr = yb; break;
            }
            L[i] = T(xl + mix * (ol - xl));
            if (R) R[i] = T(xr + mix * (orr - xr));
        }
        if (target <= 0.0 && mix <= 0.0) active = -1;
    }
    bool isActive() const noexcept { return active >= 0 || mix > 0.0; }
private:
    // TPT state-variable filter; mode 0 lp, 1 bp, 2 hp
    double svf(double x, int c, int stage, double g, double k, int mode) noexcept {
        double& i1 = st[c][2 * stage]; double& i2 = st[c][2 * stage + 1];
        const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const double v3 = x - i2, v1 = a1 * i1 + a2 * v3, v2 = i2 + a2 * i1 + a3 * v3;
        i1 = 2 * v1 - i1; i2 = 2 * v2 - i2;
        return mode == 0 ? v2 : mode == 1 ? v1 : x - k * v1 - v2;
    }
    double fs = 48000, step = 1.0 / 960, mix = 0;
    int active = -1;
    BandParams params;
    double st[2][4]{};
};
} // namespace peq
