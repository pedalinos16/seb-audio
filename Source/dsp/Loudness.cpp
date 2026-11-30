#include "Loudness.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace peq {
namespace {
inline double lufs(double e) { return e > 0 ? -0.691 + 10.0 * std::log10(e) : -200.0; }
}

void LoudnessMeter::prepare(double sampleRate, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2);
    subLen = std::max(1, int(std::lround(0.1 * fs)));
    // K-weighting stage 1: high shelf (BS.1770 constants, re-derived for this rate)
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan(std::numbers::pi * f0 / fs), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        for (auto& b : pre) { b.b0 = (Vh + Vb * K / Q + K * K) / a0; b.b1 = 2.0 * (K * K - Vh) / a0; b.b2 = (Vh - Vb * K / Q + K * K) / a0;
                              b.a1 = 2.0 * (K * K - 1.0) / a0; b.a2 = (1.0 - K / Q + K * K) / a0; }
    }
    // stage 2: RLB high-pass
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773, K = std::tan(std::numbers::pi * f0 / fs);
        const double a0 = 1.0 + K / Q + K * K;
        for (auto& b : rlb) { b.b0 = 1.0; b.b1 = -2.0; b.b2 = 1.0; b.a1 = 2.0 * (K * K - 1.0) / a0; b.a2 = (1.0 - K / Q + K * K) / a0; }
    }
    mHistE.assign(kBins, 0.0); sHistE.assign(kBins, 0.0); mHistN.assign(kBins, 0); sHistN.assign(kBins, 0);
    reset();
}

void LoudnessMeter::reset() noexcept {
    for (int c = 0; c < 2; ++c) { pre[c].z1 = pre[c].z2 = rlb[c].z1 = rlb[c].z2 = 0; tp[c].reset(); }
    acc = 0; subPos = 0; sub.fill(0); subCount = 0; subIdx = 0; tpMax = 0;
    std::fill(mHistE.begin(), mHistE.end(), 0.0); std::fill(sHistE.begin(), sHistE.end(), 0.0);
    std::fill(mHistN.begin(), mHistN.end(), 0u); std::fill(sHistN.begin(), sHistN.end(), 0u);
    momentary = shortTerm = integrated = truePeakDb = maxMomentary = maxShortTerm = -200.0; range = 0.0;
}

template <typename T>
void LoudnessMeter::processAny(const T* const* ch, int numCh, int n) noexcept {
    const int c2 = std::min(numCh, nch);
    for (int i = 0; i < n; ++i) {
        for (int c = 0; c < c2; ++c) {
            const double x = double(ch[c][i]);
            const double y = rlb[c].run(pre[c].run(x));
            acc += y * y;
            tpMax = std::max(tpMax, tp[c].push(x));
        }
        if (++subPos >= subLen) { subPos = 0; endSubBlock(); }
    }
    truePeakDb.store(tpMax > 0 ? 20.0 * std::log10(tpMax) : -200.0, std::memory_order_relaxed);
}
template void LoudnessMeter::processAny<float>(const float* const*, int, int) noexcept;
template void LoudnessMeter::processAny<double>(const double* const*, int, int) noexcept;
void LoudnessMeter::process(const double* const* ch, int numCh, int n) noexcept { processAny(ch, numCh, n); }

void LoudnessMeter::endSubBlock() noexcept {
    sub[size_t(subIdx)] = acc / subLen; acc = 0;
    subIdx = (subIdx + 1) % int(sub.size()); subCount = std::min(subCount + 1, int(sub.size()) + 1);
    auto meanOf = [&](int k) { double s = 0; for (int j = 1; j <= k; ++j) s += sub[size_t((subIdx - j + 30) % 30)]; return s / k; };
    if (subCount >= 4) {
        const double e = meanOf(4), l = lufs(e);
        momentary.store(l, std::memory_order_relaxed);
        maxMomentary.store(std::max(maxMomentary.load(std::memory_order_relaxed), l), std::memory_order_relaxed);
        if (l > kBinLo) { const int b = std::min(kBins - 1, int((l - kBinLo) / kBinW)); mHistE[size_t(b)] += e; ++mHistN[size_t(b)]; }
        integrated.store(integratedNow(), std::memory_order_relaxed);
    }
    if (subCount >= 30) {
        const double e = meanOf(30), l = lufs(e);
        shortTerm.store(l, std::memory_order_relaxed);
        maxShortTerm.store(std::max(maxShortTerm.load(std::memory_order_relaxed), l), std::memory_order_relaxed);
        if (l > kBinLo) { const int b = std::min(kBins - 1, int((l - kBinLo) / kBinW)); sHistE[size_t(b)] += e; ++sHistN[size_t(b)]; }
        range.store(rangeNow(), std::memory_order_relaxed);
    } else if (subCount >= 4) {
        shortTerm.store(lufs(meanOf(subCount)), std::memory_order_relaxed);
    }
}

double LoudnessMeter::integratedNow() const noexcept {
    double e = 0; unsigned n = 0;
    for (int b = 0; b < kBins; ++b) { e += mHistE[size_t(b)]; n += mHistN[size_t(b)]; }
    if (n == 0) return -200.0;
    const double rel = lufs(e / n) - 10.0;
    double e2 = 0; unsigned n2 = 0;
    for (int b = 0; b < kBins; ++b) {
        const double lb = kBinLo + (b + 0.5) * kBinW;   // bin centre; blocks are binned by their own loudness
        if (lb > rel) { e2 += mHistE[size_t(b)]; n2 += mHistN[size_t(b)]; }
    }
    return n2 ? lufs(e2 / n2) : -200.0;
}

double LoudnessMeter::rangeNow() const noexcept {
    double e = 0; unsigned n = 0;
    for (int b = 0; b < kBins; ++b) { e += sHistE[size_t(b)]; n += sHistN[size_t(b)]; }
    if (n == 0) return 0.0;
    const double rel = lufs(e / n) - 20.0;
    unsigned tot = 0; int first = 0;
    for (int b = 0; b < kBins; ++b) if (kBinLo + (b + 0.5) * kBinW > rel) { if (tot == 0) first = b; tot += sHistN[size_t(b)]; }
    if (tot < 2) return 0.0;
    auto pct = [&](double q) {   // nearest-rank percentile over the gated values
        const unsigned want = unsigned(std::ceil(q * tot)); unsigned c = 0;
        for (int b = first; b < kBins; ++b) { c += sHistN[size_t(b)]; if (c >= std::max(1u, want)) return kBinLo + (b + 0.5) * kBinW; }
        return kBinLo + kBins * kBinW;
    };
    return pct(0.95) - pct(0.10);
}
} // namespace peq
