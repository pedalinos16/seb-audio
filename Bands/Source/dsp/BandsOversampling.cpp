#include "BandsEngine.h"
#include <algorithm>
#include <cmath>

namespace bands {

void BandsEngine::prepare(double sampleRate, int maxBlock, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2); maxBlk = std::max(16, maxBlock);
    for (int k = 0; k < 3; ++k) {
        cores[k].laQuant = 1 << k;
        cores[k].setParams(pending);
        cores[k].prepare(fs * (1 << k), maxBlk << k, nch);
    }
    const double pass = 0.4535 * fs;
    for (int c = 0; c < 2; ++c) {
        for (auto* h : { &up1[c], &dn1[c], &su1[c] }) h->setup(fs, pass);
        for (auto* h : { &up2[c], &dn2[c], &su2[c] }) h->setup(2 * fs, pass);
        in[c].assign(size_t(maxBlk), 0.0); mid[c].assign(size_t(2 * maxBlk), 0.0); os[c].assign(size_t(4 * maxBlk), 0.0);
        sMid[c].assign(size_t(2 * maxBlk), 0.0); sOs[c].assign(size_t(4 * maxBlk), 0.0);
    }
    // up + down pair delays: stage 1 at the host rate, stage 2 at 2x (half a host sample per 2x sample)
    osLat[0] = 0;
    osLat[1] = int(std::lround(dn1[0].pairLatencyBase()));
    const int l2 = int(std::lround(dn2[0].pairLatencyBase()));
    pad2 = (l2 % 2) != 0;
    osLat[2] = osLat[1] + (l2 + (pad2 ? 1 : 0)) / 2;
    activeOs = std::clamp(pending.oversampling, 0, 2); gate = 1;
    reset();
}

void BandsEngine::reset() noexcept {
    for (auto& c : cores) c.reset();
    z2[0] = z2[1] = zs2[0] = zs2[1] = 0;
    for (int c = 0; c < 2; ++c) for (auto* h : { &up1[c], &dn1[c], &su1[c], &up2[c], &dn2[c], &su2[c] }) h->reset();
}

int BandsEngine::latencyFor(const BandsParams& p) const noexcept {
    const int k = std::clamp(p.oversampling, 0, 2);
    return cores[k].latencyFor(p) / (1 << k) + osLat[k];
}

void BandsEngine::process(float* const* ch, int numCh, int n, const float* const* sc, int scCh) noexcept { processT(ch, numCh, n, sc, scCh); }
void BandsEngine::process(double* const* ch, int numCh, int n, const double* const* sc, int scCh) noexcept { processT(ch, numCh, n, sc, scCh); }

template <typename T>
void BandsEngine::processT(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept {
    for (int s = 0; s < n; s += maxBlk) {
        const int m = std::min(maxBlk, n - s);
        T* p[2] = { io[0] + s, numCh > 1 ? io[1] + s : nullptr };
        const T* q[2] = { sc ? sc[0] + s : nullptr, sc && scCh > 1 ? sc[1] + s : nullptr };
        chunk(p, numCh, m, sc ? q : nullptr, scCh);
    }
}

template <typename T>
void BandsEngine::chunk(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept {
    const int want = std::clamp(pending.oversampling, 0, 2);
    const double step = 1.0 / (0.01 * fs);
    if (want != activeOs && gate <= 0.0) {   // swap while silent
        activeOs = want;
        cores[activeOs].reset();
        for (int c = 0; c < 2; ++c) for (auto* h : { &up1[c], &dn1[c], &su1[c], &up2[c], &dn2[c], &su2[c] }) h->reset();
        z2[0] = z2[1] = zs2[0] = zs2[1] = 0;
    }
    const int k = activeOs, f = 1 << k, chs = std::min(numCh, nch);
    BandsCore& core = cores[k];
    core.setParams(pending);
    if (k == 0) {
        core.process(io, numCh, n, sc, scCh);
    } else {
        double* op[2] = { os[0].data(), os[1].data() };
        const double* sp[2] = { sOs[0].data(), sOs[1].data() };
        for (int c = 0; c < chs; ++c) {
            for (int i = 0; i < n; ++i) in[size_t(c)][size_t(i)] = double(io[c][i]);
            if (k == 1) up1[c].upsample(in[size_t(c)].data(), os[c].data(), n);
            else {
                up1[c].upsample(in[size_t(c)].data(), mid[c].data(), n);
                if (pad2) for (int i = 0; i < 2 * n; ++i) std::swap(mid[c][size_t(i)], z2[c]);
                up2[c].upsample(mid[c].data(), os[c].data(), 2 * n);
            }
        }
        const int sch = sc ? std::min(scCh, 2) : 0;
        for (int c = 0; c < sch; ++c) {
            for (int i = 0; i < n; ++i) in[size_t(c)][size_t(i)] = double(sc[c][i]);
            if (k == 1) su1[c].upsample(in[size_t(c)].data(), sOs[c].data(), n);
            else {
                su1[c].upsample(in[size_t(c)].data(), sMid[c].data(), n);
                if (pad2) for (int i = 0; i < 2 * n; ++i) std::swap(sMid[c][size_t(i)], zs2[c]);
                su2[c].upsample(sMid[c].data(), sOs[c].data(), 2 * n);
            }
        }
        core.process(op, chs, n * f, sch > 0 ? sp : nullptr, sch);
        for (int c = 0; c < chs; ++c) {
            if (k == 1) dn1[c].downsample(os[c].data(), in[size_t(c)].data(), n);
            else { dn2[c].downsample(os[c].data(), mid[c].data(), 2 * n); dn1[c].downsample(mid[c].data(), in[size_t(c)].data(), n); }
            for (int i = 0; i < n; ++i) io[c][i] = T(in[size_t(c)][size_t(i)]);
        }
    }
    // factor-switch fade
    if (want != activeOs || gate < 1.0) {
        for (int i = 0; i < n; ++i) {
            gate = std::clamp(gate + (want == activeOs ? step : -step), 0.0, 1.0);
            for (int c = 0; c < chs; ++c) io[c][i] = T(double(io[c][i]) * gate);
        }
    }
    for (int b = 0; b < kMaxBands; ++b) {
        bandGainDb[size_t(b)].store(core.bandGainDb[size_t(b)].load(std::memory_order_relaxed), std::memory_order_relaxed);
        bandLevelDb[size_t(b)].store(core.bandLevelDb[size_t(b)].load(std::memory_order_relaxed), std::memory_order_relaxed);
    }
    inPeakDb.store(core.inPeakDb.load()); outPeakDb.store(core.outPeakDb.load());
}

template void BandsEngine::processT<float>(float* const*, int, int, const float* const*, int) noexcept;
template void BandsEngine::processT<double>(double* const*, int, int, const double* const*, int) noexcept;
} // namespace bands
