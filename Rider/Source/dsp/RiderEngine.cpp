#include "RiderEngine.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace rider {
namespace {
inline double dbToLin(double d) { return std::exp(d * 0.11512925464970229); }
inline double msToDb(double ms) { return ms > 1e-20 ? -0.691 + 10.0 * std::log10(ms) : -200.0; }   // mean square -> LUFS-like
}

void KWeight::prepare(double fs) {
    {   // BS.1770 high shelf
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan(std::numbers::pi * f0 / fs), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        b[0][0] = (Vh + Vb * K / Q + K * K) / a0; b[0][1] = 2.0 * (K * K - Vh) / a0; b[0][2] = (Vh - Vb * K / Q + K * K) / a0;
        a[0][1] = 2.0 * (K * K - 1.0) / a0; a[0][2] = (1.0 - K / Q + K * K) / a0;
    }
    {   // RLB high pass
        const double f0 = 38.13547087602444, Q = 0.5003270373238773, K = std::tan(std::numbers::pi * f0 / fs);
        const double a0 = 1.0 + K / Q + K * K;
        b[1][0] = 1; b[1][1] = -2; b[1][2] = 1; a[1][1] = 2.0 * (K * K - 1.0) / a0; a[1][2] = (1.0 - K / Q + K * K) / a0;
    }
    reset();
}
double KWeight::run(double x) noexcept {
    for (int s = 0; s < 2; ++s) {
        const double y = b[s][0] * x + z[s][0];
        z[s][0] = b[s][1] * x - a[s][1] * y + z[s][1]; z[s][1] = b[s][2] * x - a[s][2] * y; x = y;
    }
    return x;
}

void RiderEngine::prepare(double sampleRate, int, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2);
    for (auto& k : kv) k.prepare(fs);
    for (auto& k : km) k.prepare(fs);
    for (auto& d : delay) d.assign(size_t(std::ceil(0.0505 * fs)) + 2, 0.0);
    hLen = std::max(1, int(fs / 100)); first = true;
    reset();
}
void RiderEngine::reset() noexcept {
    for (auto& k : kv) k.reset();
    for (auto& k : km) k.reset();
    msV = msF = msMs = msMl = 0; musicCount = 0; ride = rideS = 0; hang = 0; musicSeen = false; dpos = 0;
    for (auto& d : delay) std::fill(d.begin(), d.end(), 0.0);
}
int RiderEngine::latencyFor(const RiderParams& p) const noexcept { return int(std::lround(std::clamp(p.lookaheadMs, 0.0, 50.0) * 1e-3 * fs)); }

void RiderEngine::process(float* const* ch, int numCh, int n, const float* const* sc, int scCh) noexcept { processT(ch, numCh, n, sc, scCh); }
void RiderEngine::process(double* const* ch, int numCh, int n, const double* const* sc, int scCh) noexcept { processT(ch, numCh, n, sc, scCh); }

template <typename T>
void RiderEngine::processT(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept {
    cur = pending;
    const auto& sp = kSpeeds[cur.fast ? 1 : 0];
    const bool stereo = numCh >= 2 && nch >= 2;
    const double cV = 1.0 - std::exp(-1.0 / (sp.detectMs * 1e-3 * fs)), cF = 1.0 - std::exp(-1.0 / (kFastMs * 1e-3 * fs));
    const double cMs = 1.0 - std::exp(-1.0 / (kMusicShortMs * 1e-3 * fs)), cMl = 1.0 - std::exp(-1.0 / (kMusicLongMs * 1e-3 * fs));
    const double cR = 1.0 - std::exp(-1.0 / (sp.rideMs * 1e-3 * fs)), maxStep = sp.maxRateDbPerS / fs;
    const double sC = 1.0 - std::exp(-1.0 / (0.02 * fs));
    const int hangN = int(sp.hangMs * 1e-3 * fs);
    const int la = latencyFor(cur), dlen = int(delay[0].size());
    const double lo = std::clamp(cur.rangeMinDb, -kFaderRangeDb, 0.0), hi = std::clamp(cur.rangeMaxDb, 0.0, kFaderRangeDb);
    const bool haveMusic = cur.useMusic && sc != nullptr && scCh > 0;
    if (first) { outS = dbToLin(cur.outDb); bypassMix = cur.bypass ? 1 : 0; first = false; }
    double inPk = 0, outPk = 0, tEff = cur.targetDb;
    for (int i = 0; i < n; ++i) {
        const double x0 = double(io[0][i]), x1 = stereo ? double(io[1][i]) : x0;
        inPk = std::max({inPk, std::abs(x0), std::abs(x1)});
        // vocal level (K-weighted RMS, channels summed like BS.1770)
        const double k0 = kv[0].run(x0), k1 = stereo ? kv[1].run(x1) : 0.0;
        msV += cV * ((k0 * k0 + k1 * k1) - msV); msF += cF * ((k0 * k0 + k1 * k1) - msF);
        const double vDb = msToDb(msV), fDb = msToDb(msF);
        // music level (side chain): short vs. long term
        if (haveMusic) {
            const double m0 = km[0].run(double(sc[0][i])), m1 = scCh > 1 ? km[1].run(double(sc[1][i])) : 0.0;
            const double e = m0 * m0 + m1 * m1;
            if (!musicSeen && e > 1e-12) { msMs = msMl = e; musicSeen = true; musicCount = 0; }
            musicCount += 1.0;   // warm-up: plain running mean until the windows are filled
            msMs += std::max(cMs, 1.0 / musicCount) * (e - msMs); msMl += std::max(cMl, 1.0 / musicCount) * (e - msMl);
        }
        tEff = cur.targetDb;
        if (haveMusic && musicSeen && msMl > 1e-12) {
            const double amount = std::clamp((cur.musicSensDb + 12.0) / 24.0, 0.0, 1.0);
            tEff += std::clamp(amount * (msToDb(msMs) - msToDb(msMl)), -kMusicMaxShiftDb, kMusicMaxShiftDb);
        }
        // vocal detection with hang time
        const bool above = vDb > cur.targetDb - kDetectBelowTargetDb - cur.vocalSensDb;
        if (above) hang = hangN; else if (hang > 0) --hang;
        const bool active = above || hang > 0;
        // ride: towards (target - level) while the vocal is present, hold otherwise; rate-limited, then smoothed
        double want = ride;
        if (cur.mode == AutoMode::Read) want = cur.faderDb;
        else if (cur.touch) want = cur.faderDb;
        else if (active && above && fDb > vDb - kDecayGuardDb) want = std::clamp(tEff - vDb, lo, hi);
        want = std::clamp(want, -kFaderRangeDb, kFaderRangeDb);
        if (cur.mode == AutoMode::Read || cur.touch) ride = want;   // follow automation / hand exactly
        else ride += std::clamp(want - ride, -maxStep, maxStep);
        rideS = (cur.mode == AutoMode::Read || cur.touch) ? ride : rideS + cR * (ride - rideS);
        // audio (optional lookahead delay)
        delay[0][size_t(dpos)] = x0; delay[1][size_t(dpos)] = x1;
        const int rp = (dpos - la + dlen) % dlen;
        const double a0 = delay[0][size_t(rp)], a1 = delay[1][size_t(rp)];
        dpos = (dpos + 1) % dlen;
        outS += sC * (dbToLin(cur.outDb) - outS);
        bypassMix += std::clamp((cur.bypass ? 1.0 : 0.0) - bypassMix, -1.0 / (0.01 * fs), 1.0 / (0.01 * fs));
        const double g = dbToLin(rideS) * outS;
        const double y0 = a0 + (1.0 - bypassMix) * (a0 * g - a0), y1 = a1 + (1.0 - bypassMix) * (a1 * g - a1);
        io[0][i] = T(y0); if (stereo) io[1][i] = T(y1);
        outPk = std::max({outPk, std::abs(y0), std::abs(y1)});
        // history
        hVocal = std::max(hVocal, vDb); hMusic = haveMusic ? std::max(hMusic, msToDb(msMs)) : -120.0; hTarget = tEff; hRide = rideS; hActive = hActive || active;
        if (++hCount >= hLen) {
            const int w = histWrite.load(std::memory_order_relaxed);
            hist[size_t(w % kHist)] = { float(hVocal), float(hMusic), float(hTarget), float(hRide), hActive };
            histWrite.store(w + 1, std::memory_order_release); hCount = 0; hVocal = hMusic = -120; hActive = false;
        }
    }
    rideDb.store(float(rideS)); vocalDb.store(float(msToDb(msV))); musicDb.store(float(haveMusic ? msToDb(msMs) : -120.0));
    targetEffDb.store(float(tEff)); vocalActive.store(hang > 0); musicConnected.store(haveMusic);
    inPeakDb.store(float(20 * std::log10(std::max(inPk, 1e-12)))); outPeakDb.store(float(20 * std::log10(std::max(outPk, 1e-12))));
}
template void RiderEngine::processT<float>(float* const*, int, int, const float* const*, int) noexcept;
template void RiderEngine::processT<double>(double* const*, int, int, const double* const*, int) noexcept;
}
