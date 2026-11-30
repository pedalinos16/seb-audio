#include "CrackleEngine.h"
#include <algorithm>
#include <cmath>

namespace fixcrackle {
namespace {
constexpr double kMaxEventMs = 0.3;              // crackle events are very short
constexpr double kMinGapGain = 8.0;              // repair only where the click clearly outweighs what the interpolation may cost
constexpr double kSensAt0 = 3.0, kSensAt100 = 9.0;   // click sensitivity (0..10) for amount 0 / 100 %
}

double CrackleEngine::sensitivityFor(double amount) noexcept { return kSensAt0 + (kSensAt100 - kSensAt0) * std::clamp(amount, 0.0, 100.0) / 100.0; }

fixclick::Params CrackleEngine::passParams(int k) const noexcept {
    fixclick::Params p;
    p.mode = fixclick::Mode::Clicks; p.sensitivity = sensitivityFor(cur.amount); p.maxLenMs = kMaxEventMs; p.widenMs = 0.0;
    p.link = cur.link; p.listen = fixclick::Listen::Off; p.minGapGain = kMinGapGain;
    p.bypass = cur.bypass || k > int(cur.quality);   // inactive passes only delay
    return p;
}

void CrackleEngine::prepare(double sampleRate, int block, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2); maxBlock = std::max(1, block);
    cur = pending; latency = 0;
    for (int k = 0; k < kPasses; ++k) { pass[size_t(k)].setParams(passParams(k)); pass[size_t(k)].prepare(fs, maxBlock, nch); latency += pass[size_t(k)].latencySamples(); }
    for (int c = 0; c < 2; ++c) { dry[size_t(c)].assign(size_t(latency), 0.0); work[size_t(c)].assign(size_t(maxBlock), 0.0); }
    reset();
}

void CrackleEngine::reset() noexcept {
    cur = pending;
    for (int k = 0; k < kPasses; ++k) { pass[size_t(k)].setParams(passParams(k)); pass[size_t(k)].reset(); }
    for (auto& d : dry) std::fill(d.begin(), d.end(), 0.0);
    dPos = 0; processed = 0; windowStart = 0; windowRepairs = totalRepairs();
}

template <typename T>
void CrackleEngine::processT(T* const* io, int numCh, int n) noexcept {
    cur = pending;
    const int nc = std::min(numCh, nch);
    for (int k = 0; k < kPasses; ++k) pass[size_t(k)].setParams(passParams(k));
    double pin = 0, pout = 0;
    for (int s = 0; s < n; s += maxBlock) {
        const int m = std::min(maxBlock, n - s);
        double* ch[2] {};
        for (int c = 0; c < nc; ++c) { for (int i = 0; i < m; ++i) { work[size_t(c)][size_t(i)] = double(io[c][s + i]); pin = std::max(pin, std::abs(work[size_t(c)][size_t(i)])); } ch[c] = work[size_t(c)].data(); }
        for (auto& p : pass) p.process(ch, nc, m);
        for (int i = 0; i < m; ++i) {
            for (int c = 0; c < nc; ++c) {
                const double x = double(io[c][s + i]), xd = dry[size_t(c)][size_t(dPos)]; dry[size_t(c)][size_t(dPos)] = x;
                const double y = work[size_t(c)][size_t(i)];
                const double out = cur.bypass ? xd : (cur.deltaOnly ? xd - y : y);
                io[c][s + i] = T(out); pout = std::max(pout, std::abs(out));
            }
            dPos = (dPos + 1) % latency;
        }
    }
    processed += n;
    if (processed - windowStart >= long(fs)) { const int r = totalRepairs(); repairsPerSecond.store(float((r - windowRepairs) * fs / double(processed - windowStart))); windowRepairs = r; windowStart = processed; }
    inPeakDb.store(float(20 * std::log10(pin + 1e-12))); outPeakDb.store(float(20 * std::log10(pout + 1e-12)));
}

template void CrackleEngine::processT<float>(float* const*, int, int) noexcept;
template void CrackleEngine::processT<double>(double* const*, int, int) noexcept;
} // namespace fixcrackle
