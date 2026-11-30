#include "ClipEngine.h"
#include "ClipTuning.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace fixclip {
using namespace tuning;
namespace {
bool levinson(const double* r, int p, double* a, double* tmp) {
    if (!(r[0] > 1e-20)) return false;
    double err = r[0];
    for (int i = 0; i <= p; ++i) a[i] = 0;
    a[0] = 1;
    for (int i = 1; i <= p; ++i) {
        double acc = r[i]; for (int j = 1; j < i; ++j) acc += a[j] * r[i - j];
        const double k = -acc / err;
        for (int j = 0; j <= i; ++j) tmp[j] = a[j];
        for (int j = 1; j < i; ++j) a[j] = tmp[j] + k * tmp[i - j];
        a[i] = k; err *= (1 - k * k);
        if (!(err > 0)) return false;
    }
    return true;
}
}

void ClipEngine::prepare(double sampleRate, int, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, kMaxCh);
    const int mul = fs <= 50000 ? 1 : (fs <= 100000 ? 2 : 4);
    H = kFrame * mul; C = kContext * mul; p = std::min(kOrder * mul, 64);
    delay = 2 * H + C;   // one extra frame: the output gain knows the restored peaks before they are output
    int64_t size = 1; while (size < int64_t(4 * (H + 2 * C))) size <<= 1;
    mask = size - 1;
    for (int c = 0; c < kMaxCh; ++c) { ring[c].assign(size_t(size), 0.0); orig[c].assign(size_t(size), 0.0); clipFlag[c].assign(size_t(size), 0); }
    const size_t nF = size_t(H + 2 * C);
    win.resize(nF); xs.resize(nF); r.resize(size_t(p + 1)); a.resize(size_t(p + 1)); tmp.resize(size_t(p + 1));
    band.resize(nF * size_t(p + 1)); rhs.resize(nF + size_t(p)); est.resize(nF);
    unk.reserve(nF); keep.assign(nF, 0); freeU.reserve(nF); nextU.reserve(nF);
    for (size_t i = 0; i < nF; ++i) win[i] = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * (double(i) + 0.5) / double(nF));
    peakBlockLen = std::max(1, int(0.01 * fs)); peakBlocks.assign(size_t(std::max(1.0, kAutoWindowSec / 0.01)), 0.0);
    gainCoef = 1 - std::exp(-1.0 / (H / 5.0));   // the gain reaches its target within one frame (the extra delay)
    reset();
}

void ClipEngine::reset() noexcept {
    cur = pending;
    for (int c = 0; c < kMaxCh; ++c) { std::fill(ring[c].begin(), ring[c].end(), 0.0); std::fill(orig[c].begin(), orig[c].end(), 0.0); std::fill(clipFlag[c].begin(), clipFlag[c].end(), uint8_t(0)); }
    written = 0; nextFrame = 0; std::fill(peakBlocks.begin(), peakBlocks.end(), 0.0); peakPos = peakCount = 0; blockMax = 0; theta = 1.0;
    gainTarget = std::pow(10.0, cur.outputGainDb / 20); gain = gainTarget; restoredPeak = 0; clipCount = statStart = statClipped = 0;
}

// least squares for the unknown samples `u` (frame-relative) given all others: minimise the AR prediction error over
// the rows touching them; M_ij = R(|u_i - u_j|) is banded (half bandwidth p) also in the compressed index
bool ClipEngine::solve(int c, int64_t F0, int nF, const std::vector<int>& u, double) noexcept {
    const int m = int(u.size()); if (m == 0) return true;
    double Ra[65]; for (int d = 0; d <= p; ++d) { double s = 0; for (int k = 0; k + d <= p; ++k) s += a[size_t(k)] * a[size_t(k + d)]; Ra[d] = s; }
    // known part of the prediction errors of the rows t in [u0, u_last + p]
    const int t0 = u.front(), t1 = std::min(nF - 1, u.back() + p), nT = t1 - t0 + 1;
    std::fill(keep.begin(), keep.begin() + nF, 0); for (int i : u) keep[size_t(i)] = 1;
    for (int t = 0; t < nT; ++t) {
        const int n = t0 + t; double s = 0;
        for (int k = 0; k <= p; ++k) { const int q = n - k; if (q < 0) break; if (!keep[size_t(q)]) s += a[size_t(k)] * xs[size_t(q)]; }
        est[size_t(t)] = s;
    }
    for (int i = 0; i < m; ++i) { double s = 0; for (int d = 0; d <= p && u[size_t(i)] + d <= t1; ++d) s += a[size_t(d)] * est[size_t(u[size_t(i)] + d - t0)]; rhs[size_t(i)] = -s; }
    const int W = p + 1;
    auto L = [&](int i, int j) -> double& { return band[size_t(i) * size_t(W) + size_t(j - i + p)]; };
    const double reg = 1e-9 * Ra[0];
    for (int i = 0; i < m; ++i)
        for (int j = std::max(0, i - p); j <= i; ++j) {
            const int dist = u[size_t(i)] - u[size_t(j)];
            double s = (dist <= p ? Ra[dist] : 0.0) + (i == j ? reg : 0.0);
            for (int k = std::max({ 0, i - p, j - p }); k < j; ++k) s -= L(i, k) * L(j, k);
            if (i == j) { if (!(s > 0)) return false; L(i, i) = std::sqrt(s); }
            else L(i, j) = s / L(j, j);
        }
    for (int i = 0; i < m; ++i) { double s = rhs[size_t(i)]; for (int k = std::max(0, i - p); k < i; ++k) s -= L(i, k) * rhs[size_t(k)]; rhs[size_t(i)] = s / L(i, i); }
    for (int i = m - 1; i >= 0; --i) { double s = rhs[size_t(i)]; for (int k = i + 1; k <= std::min(m - 1, i + p); ++k) s -= L(k, i) * rhs[size_t(k)]; rhs[size_t(i)] = s / L(i, i); }
    (void) c; (void) F0;
    return true;   // estimates in rhs[0..m)
}

void ClipEngine::frame(int64_t s) noexcept {
    const int64_t F0 = s - C; const int nF = H + 2 * C;
    const int lo = C, hi = std::min(nF, C + H + C / 2);   // unknowns: clipped samples from the frame start to half the right context
    for (int c = 0; c < nch; ++c) {
        // clipped samples (flags set at write time); none in the committed part -> nothing to do
        bool any = false; for (int i = C; i < C + H && !any; ++i) any = clipFlag[c][size_t((F0 + i) & mask)] != 0;
        if (!any) continue;
        for (int i = 0; i < nF; ++i) xs[size_t(i)] = at(c, F0 + i);
        std::vector<int>& U = unk; U.clear();
        for (int i = lo; i < hi; ++i) if (clipFlag[c][size_t((F0 + i) & mask)]) U.push_back(i);
        const double th = theta;
        for (int it = 0; it < std::clamp(cur.quality, 1, 8); ++it) {
            // AR model of the frame with the current estimates
            for (int k = 0; k <= p; ++k) r[size_t(k)] = 0;
            for (int k = 0; k <= p; ++k) { double sum = 0; for (int i = k; i < nF; ++i) sum += xs[size_t(i)] * win[size_t(i)] * xs[size_t(i - k)] * win[size_t(i - k)]; r[size_t(k)] = sum; }
            r[0] *= 1 + kRegularisation;
            if (!levinson(r.data(), p, a.data(), tmp.data())) break;
            // constrained solve: each estimate must lie between its clipped value (same sign) and kMaxRestore times it;
            // violators are pinned to the bound and the rest re-solved (active set)
            freeU.assign(U.begin(), U.end());
            for (int pass = 0; pass < kActiveSetIters && !freeU.empty(); ++pass) {
                if (!solve(c, F0, nF, freeU, th)) break;
                int viol = 0; nextU.clear();
                for (size_t k = 0; k < freeU.size(); ++k) {
                    const int i = freeU[k]; const double o = atOrig(c, F0 + i), sg = o < 0 ? -1.0 : 1.0, lower = std::abs(o), up = kMaxRestore * lower;
                    const double v = rhs[k];
                    if (!std::isfinite(v) || sg * v < lower) { xs[size_t(i)] = o; ++viol; }
                    else if (sg * v > up) { xs[size_t(i)] = sg * up; ++viol; }
                    else { xs[size_t(i)] = v; nextU.push_back(i); }
                }
                if (viol == 0) break;
                freeU.swap(nextU);
            }
        }
        for (int i : U) { at(c, F0 + i) = xs[size_t(i)]; if (i >= C && i < C + H) restoredPeak = std::max(restoredPeak, std::abs(xs[size_t(i)])); }
    }
}

template <typename T>
void ClipEngine::processT(T* const* io, int numCh, int n) noexcept {
    const int nc = std::min(numCh, nch);
    double pin = 0, pout = 0;
    for (int j = 0; j < n; ++j) {
        // ---- input: store, update the auto clip level, flag clipped runs (needs kMinRun samples: flag with a delay)
        for (int c = 0; c < nch; ++c) {
            const double v = c < nc ? double(io[c][j]) : 0.0;
            at(c, written) = v; atOrig(c, written) = v; clipFlag[c][size_t(written & mask)] = 0;
            pin = std::max(pin, std::abs(v)); blockMax = std::max(blockMax, std::abs(v));
            if (c < nc && std::abs(v) > 0.003981) {   // > -48 dBFS
                const int b = std::clamp(int((20 * std::log10(std::abs(v)) + 48) * 4), 0, kHistBins - 1); histogram[size_t(b)].fetch_add(1, std::memory_order_relaxed);
            }
        }
        if (++peakCount >= peakBlockLen) { peakBlocks[size_t(peakPos)] = blockMax; peakPos = (peakPos + 1) % int(peakBlocks.size()); blockMax = 0; peakCount = 0; }
        if (cur.autoThreshold) {
            double pk = blockMax; for (double b : peakBlocks) pk = std::max(pk, b);
            theta = pk > std::pow(10.0, kAutoMinLevelDb / 20) ? pk * std::pow(10.0, -kAutoMarginDb / 20) : 1e9;
        } else theta = std::pow(10.0, cur.thresholdDb / 20) * std::pow(10.0, -kAutoMarginDb / 20);
        for (int c = 0; c < nch; ++c) {
            const double s0 = atOrig(c, written);
            if (cur.autoThreshold) {   // digital clipping: kMinRun equal samples (flat top) at the running peak, one sign
                bool run = true;
                for (int k = 0; k < kMinRun && run; ++k) { const double v = atOrig(c, written - k); run = std::abs(v) >= theta && std::abs(std::abs(v) - std::abs(s0)) <= kFlatTol * std::abs(s0) && (v > 0) == (s0 > 0); }
                if (run) for (int k = 0; k < kMinRun; ++k) clipFlag[c][size_t((written - k) & mask)] = uint8_t(1 | (s0 < 0 ? 2 : 0));
            } else if (std::abs(s0) >= theta) clipFlag[c][size_t(written & mask)] = uint8_t(1 | (s0 < 0 ? 2 : 0));   // manual: soft clipping too
        }
        if (written == nextFrame + H + C) { cur = pending; if (!cur.bypass) frame(nextFrame); nextFrame += H; }
        // ---- output (restored peaks are known one frame ahead: the gain is already down when they arrive)
        const int64_t o = written - delay;
        for (int c = 0; c < nc; ++c) if (clipFlag[c][size_t(o & mask)]) { ++clipCount; if (clippedLog && c == 0 && clippedLog->size() < clippedLog->capacity()) clippedLog->push_back(o); }
        if (cur.autoGain && restoredPeak > 0) gainTarget = std::min(gainTarget, std::pow(10.0, -kAutoGainMarginDb / 20) / restoredPeak);
        const double want = std::min(std::pow(10.0, cur.outputGainDb / 20), cur.autoGain ? gainTarget : 1e9);
        gain += gainCoef * (want - gain);
        for (int c = 0; c < nc; ++c) {
            const double x = atOrig(c, o), y = at(c, o);
            const double out = cur.bypass ? x : (cur.deltaOnly ? (y - x) * gain : y * gain);
            io[c][j] = T(out); pout = std::max(pout, std::abs(out));
        }
        ++written;
    }
    statClipped = clipCount;
    if (written - statStart >= int64_t(fs)) { clippedPercent.store(float(100.0 * double(clipCount) / double(std::max<int64_t>(1, (written - statStart) * nc)))); clipCount = 0; statStart = written; }
    clippedSamples.store(int(statClipped));
    clipLevelDb.store(float(theta < 1e8 ? 20 * std::log10(theta) : -120)); gainDb.store(float(20 * std::log10(gain)));
    restoredPeakDb.store(float(20 * std::log10(restoredPeak + 1e-12))); inPeakDb.store(float(20 * std::log10(pin + 1e-12))); outPeakDb.store(float(20 * std::log10(pout + 1e-12)));
}

template void ClipEngine::processT<float>(float* const*, int, int) noexcept;
template void ClipEngine::processT<double>(double* const*, int, int) noexcept;
} // namespace fixclip
