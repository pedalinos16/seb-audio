#include "CompareEngine.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace compare {
namespace { inline double dbToLin(double d) { return std::exp(d * 0.11512925464970229); } }

Gains levelMatch(Match mode, bool all, int sel, double orig, const std::array<double, kSlots>& ref, const Gains& cur) {
    Gains g = cur;
    if (mode == Match::Off || orig <= -150) return g;
    auto has = [&](int s) { return ref[size_t(s)] > -150; };
    auto touched = [&](int s) { return all || s == sel; };
    if (mode == Match::ToOriginal) {
        g.orig = 0;
        for (int s = 0; s < kSlots; ++s) if (has(s) && touched(s)) g.ref[size_t(s)] = orig - ref[size_t(s)];
    } else if (mode == Match::ToQuietest) {
        double q = orig;
        for (int s = 0; s < kSlots; ++s) if (has(s) && touched(s)) q = std::min(q, ref[size_t(s)]);
        g.orig = q - orig;
        for (int s = 0; s < kSlots; ++s) if (has(s) && touched(s)) g.ref[size_t(s)] = q - ref[size_t(s)];
    } else {
        g.orig = kMinusFourteen - orig;
        for (int s = 0; s < kSlots; ++s) if (has(s) && touched(s)) g.ref[size_t(s)] = kMinusFourteen - ref[size_t(s)];
    }
    g.orig = std::clamp(g.orig, -48.0, 24.0);
    for (auto& v : g.ref) v = std::clamp(v, -48.0, 24.0);
    return g;
}

double CompareEngine::Svf::run(double x, int c, int mode) noexcept {
    const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = x - s2[c], v1 = a1 * s1[c] + a2 * v3, v2 = s2[c] + a2 * s1[c] + a3 * v3;
    s1[c] = 2 * v1 - s1[c]; s2[c] = 2 * v2 - s2[c];
    return mode == 0 ? v2 : x - k * v1 - v2;
}

void CompareEngine::prepare(double sampleRate, int maxBlock, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2);
    origMeter.prepare(fs, 2); refMeter.prepare(fs, 2);
    cap.assign(size_t(std::ceil(kAlignSeconds * fs)) + 1, 0.0f);
    for (auto* f : { &origFeed, &refFeed }) f->buf.assign(size_t(2 * f->size), 0.0f);
    scratchL.assign(size_t(std::max(1, maxBlock)), 0.0); scratchR = scratchL; refL = scratchL; refR = scratchL;
    reset();
}
void CompareEngine::reset() noexcept {
    origMeter.reset(); refMeter.reset(); capWrite = 0; xf = listenRef.load() ? 1 : 0; trackFade = 1; activeSlot = selected.load(); soloMix = 0;
    for (auto* s : { &soloHp[0], &soloHp[1], &soloLp[0], &soloLp[1] }) { s->s1[0] = s->s1[1] = s->s2[0] = s->s2[1] = 0; }
}

void CompareEngine::captureSnapshot(std::vector<float>& out, int64_t& hostPosOfFirst) const {
    const int64_t len = int64_t(cap.size());
    for (int tries = 0; tries < 4; ++tries) {
        const int64_t w0 = capWrite.load(std::memory_order_acquire), hp = capHostPos.load(std::memory_order_acquire);
        const int64_t n = std::min(w0, len - 1);
        out.resize(size_t(n));
        for (int64_t i = 0; i < n; ++i) out[size_t(i)] = cap[size_t((w0 - n + i) % len)];
        if (capWrite.load(std::memory_order_acquire) == w0) { hostPosOfFirst = hp - n; return; }
    }
}

template <typename T>
void CompareEngine::process(T* const* io, int numCh, int n, bool playing, int64_t hostPos, const T* const* send, int sendCh) noexcept {
    if (resetMeters.exchange(false)) { origMeter.reset(); refMeter.reset(); }
    const bool stereo = numCh >= 2;
    // chunk to the scratch size
    const int maxB = int(scratchL.size());
    if (n > maxB) { for (int s = 0; s < n; s += maxB) { const int m = std::min(maxB, n - s); T* p[2] = { io[0] + s, stereo ? io[1] + s : nullptr };
        const T* q[2] = { send ? send[0] + s : nullptr, send && sendCh > 1 ? send[1] + s : nullptr }; process(p, numCh, m, playing, hostPos + s, send ? q : nullptr, sendCh); } return; }
    const double fadeStep = 1.0 / (kSwitchFadeMs * 1e-3 * fs), sC = 1.0 - std::exp(-1.0 / (0.02 * fs));
    const int want = std::clamp(selected.load(), 0, kSlots - 1);
    if (const int64_t sk = seekTo.exchange(-1); sk >= 0) freePos = sk;
    const bool mir = mirror.load();
    // solo band filter
    const double lo = std::clamp(double(soloLo.load()), 10.0, 0.45 * fs), hi = std::clamp(double(soloHi.load()), lo * 1.01, 0.45 * fs);
    // 4th-order Butterworth high pass at lo and low pass at hi (stage Qs 0.541 / 1.307)
    for (auto* s : { &soloHp[0], &soloHp[1] }) s->g = std::tan(std::numbers::pi * lo / fs);
    for (auto* s : { &soloLp[0], &soloLp[1] }) s->g = std::tan(std::numbers::pi * hi / fs);
    soloHp[0].k = soloLp[0].k = 1.0 / 0.5411961001461970; soloHp[1].k = soloLp[1].k = 1.0 / 1.3065629648763766;
    const bool solo = soloOn.load();
    double opk = 0, rpk = 0;
    for (int i = 0; i < n; ++i) {
        const double x0 = double(io[0][i]), x1 = stereo ? double(io[1][i]) : x0;
        scratchL[size_t(i)] = x0; scratchR[size_t(i)] = x1;
        opk = std::max({opk, std::abs(x0), std::abs(x1)});
        // track switch: fade the reference out, swap, fade in
        if (want != activeSlot) { trackFade -= fadeStep; if (trackFade <= 0) { trackFade = 0; activeSlot = want; } }
        else trackFade = std::min(1.0, trackFade + fadeStep);
        const Slot& sl = slots[size_t(activeSlot)];
        double r0 = 0, r1 = 0;
        if (activeSlot == kSendSlot) { if (send && sendCh > 0) { r0 = double(send[0][i]); r1 = sendCh > 1 ? double(send[1][i]) : r0; } }
        else if (const Track* t = sl.track.load(std::memory_order_acquire); t && playing) {
            int64_t pos;
            if (mir) pos = hostPos + i + sl.align.load(std::memory_order_relaxed);
            else {
                const int64_t ls = sl.loopStart.load(std::memory_order_relaxed), le = sl.loopEnd.load(std::memory_order_relaxed);
                if (ls >= 0 && le > ls && (freePos >= le || freePos < ls)) freePos = ls + ((freePos - ls) % (le - ls) + (le - ls)) % (le - ls);
                pos = freePos++;
            }
            if (pos >= 0 && pos < t->length()) { r0 = t->L[size_t(pos)]; r1 = t->R[size_t(pos)]; }
            if (i == n - 1) refPos.store(pos, std::memory_order_relaxed);
        }
        gO += sC * (dbToLin(origGainDb.load(std::memory_order_relaxed)) - gO);
        gR += sC * (dbToLin(sl.gainDb.load(std::memory_order_relaxed)) - gR);
        r0 *= gR * trackFade; r1 *= gR * trackFade;
        refL[size_t(i)] = r0; refR[size_t(i)] = r1;
        rpk = std::max({rpk, std::abs(r0), std::abs(r1)});
        const double target = listenRef.load(std::memory_order_relaxed) ? 1.0 : 0.0;
        xf = target > xf ? std::min(target, xf + fadeStep) : std::max(target, xf - fadeStep);
        double y0, y1;
        if (mixBoth.load(std::memory_order_relaxed)) { y0 = x0 * gO + r0; y1 = x1 * gO + r1; }
        else { y0 = x0 * gO * (1 - xf) + r0 * xf; y1 = x1 * gO * (1 - xf) + r1 * xf; }
        // frequency solo band
        soloMix = solo ? std::min(1.0, soloMix + fadeStep) : std::max(0.0, soloMix - fadeStep);
        if (soloMix > 0) {
            double b0 = soloLp[1].run(soloLp[0].run(soloHp[1].run(soloHp[0].run(y0, 0, 1), 0, 1), 0, 0), 0, 0);
            double b1 = soloLp[1].run(soloLp[0].run(soloHp[1].run(soloHp[0].run(y1, 1, 1), 1, 1), 1, 0), 1, 0);
            y0 += soloMix * (b0 - y0); y1 += soloMix * (b1 - y1);
        }
        io[0][i] = T(y0); if (stereo) io[1][i] = T(y1);
        // capture the original (mono) for track align
        const int64_t w = capWrite.load(std::memory_order_relaxed);
        cap[size_t(w % int64_t(cap.size()))] = float(0.5 * (x0 + x1));
        capHostPos.store(hostPos + i + 1, std::memory_order_relaxed);
        capWrite.store(w + 1, std::memory_order_release);
    }
    // meters and analysis feeds
    const double* o[2] = { scratchL.data(), scratchR.data() }; const double* r[2] = { refL.data(), refR.data() };
    if (playing || true) { origMeter.process(o, 2, n); refMeter.process(r, 2, n); }
    origPeakDb.store(float(20 * std::log10(std::max(opk, 1e-12)))); refPeakDb.store(float(20 * std::log10(std::max(rpk, 1e-12))));
    auto feed = [n](Feed& f, const double* L, const double* R) {
        int64_t w = f.write.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i) { const size_t k = size_t(w % f.size); f.buf[2 * k] = float(L[i]); f.buf[2 * k + 1] = float(R[i]); ++w; }
        f.write.store(w, std::memory_order_release);
    };
    feed(origFeed, scratchL.data(), scratchR.data()); feed(refFeed, refL.data(), refR.data());
    epoch.fetch_add(1, std::memory_order_release);
}
template void CompareEngine::process<float>(float* const*, int, int, bool, int64_t, const float* const*, int) noexcept;
template void CompareEngine::process<double>(double* const*, int, int, bool, int64_t, const double* const*, int) noexcept;
}
