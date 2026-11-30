#include "BreathEngine.h"
#include "BreathTuning.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace fixbreath {
using namespace tuning;

void BreathEngine::prepare(double sampleRate, int, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2);
    det.prepare(fs); det.setBand(kHfBandLo, std::min(kHfBandHi, 0.45 * fs));
    hop = std::max(1, int(std::lround(0.0025 * fs)));
    lvLen = std::max(16, int(std::lround(kLevelMs * 1e-3 * fs))); lvRing.assign(size_t(lvLen), 0.0);
    D = int(std::lround(kLookaheadMs * 1e-3 * fs));
    for (auto& d : delay) d.assign(size_t(D), 0.0);
    voiceCoef = 1 - std::exp(-(hop / fs) / kVoiceTauSec);
    floorRise = kFloorRiseDbPerSec * hop / fs;
    reset();
}

void BreathEngine::reset() noexcept {
    cur = pending;
    det.reset();
    std::fill(lvRing.begin(), lvRing.end(), 0.0); lvPos = 0; lvSum = 0;
    voiceDb = kVoiceStartDb; voicePow = std::pow(10.0, kVoiceStartDb / 10); floorDb = -90;
    segHead = segCount = 0; runStart = -1; lastCand = -1000000; runSumDb = 0; runFrames = 0; runConfirmed = false;
    t = 0; hopCount = 0; gainSmooth = 1.0;
    for (auto& d : delay) std::fill(d.begin(), d.end(), 0.0);
    dPos = 0;
}

void BreathEngine::analyseHop() noexcept {
    const auto& f = det.last;
    const long tc = t - det.analysisDelay();
    const double levelDb = 10 * std::log10(std::max(lvSum, 0.0) / lvLen + 1e-14);
    const double s = std::clamp(cur.sensitivity, 0.0, 100.0) / 100.0;
    const double perThr = kPeriodicityAt0 + (kPeriodicityAt100 - kPeriodicityAt0) * s;
    const double ratioThr = kRatioDbAt0 + (kRatioDbAt100 - kRatioDbAt0) * s;
    const double below = kBelowVoiceDbAt0 + (kBelowVoiceDbAt100 - kBelowVoiceDbAt0) * s;
    // noise floor: minimum tracking; voice level: clearly voiced frames
    floorDb = levelDb < floorDb ? levelDb : floorDb + floorRise;
    if (f.periodicity > 0.6 && levelDb > floorDb + 15) {   // power average: the loud, sustained voice sets the reference
        voicePow += voiceCoef * (std::pow(10.0, levelDb / 10) - voicePow); voiceDb = 10 * std::log10(voicePow + 1e-14);
    }
    const bool cand = f.periodicity < perThr && f.ratio < ratioThr && levelDb < voiceDb - below && levelDb > floorDb + kAboveFloorDb;
    meterLikelihood.store(cand ? 1.0f : 0.0f);
    const long merge = long(kMergeMs * 1e-3 * fs), minLen = long(kMinBreathMs * 1e-3 * fs), hang = long(kHangMs * 1e-3 * fs);
    if (cand) {
        if (runStart < 0 || tc - lastCand > merge) { runStart = tc - hop; runSumDb = 0; runFrames = 0; runConfirmed = false; }
        runSumDb += std::pow(10.0, levelDb / 10); ++runFrames; lastCand = tc;   // power sum (level = mean power)
        if (!runConfirmed && tc - runStart >= minLen && double(runFrames) * hop >= kMinCandShare * double(tc - runStart)) {
            runConfirmed = true;
            const int idx = (segHead + segCount) % kSegs;
            if (segCount == kSegs) { segHead = (segHead + 1) % kSegs; --segCount; }   // overwrite the oldest (never in use: they are long gone)
            segs[size_t(idx)] = { runStart, tc + hang, runSumDb, runFrames }; ++segCount;
            breathCount.fetch_add(1, std::memory_order_relaxed);
            if (eventLog && eventLog->size() < eventLog->capacity()) eventLog->push_back(runStart);
        } else if (runConfirmed) {
            auto& sg = segs[size_t((segHead + segCount - 1) % kSegs)];
            sg.end = tc + hang; sg.sumDb = runSumDb; sg.frames = runFrames;
        }
    } else if (runStart >= 0 && tc - lastCand > merge) runStart = -1;
}

double BreathEngine::gainAt(long u) noexcept {
    const long F = std::max(1L, long(std::clamp(cur.fadeMs, 5.0, kMaxFadeMs) * 1e-3 * fs));
    while (segCount > 0 && segs[size_t(segHead)].end + F < u) { segHead = (segHead + 1) % kSegs; --segCount; }
    double best = 0, bestDb = 0;
    for (int i = 0; i < segCount; ++i) {
        const auto& sg = segs[size_t((segHead + i) % kSegs)];
        double w = 0;
        if (u >= sg.start && u <= sg.end) w = 1;
        else { const long d = u < sg.start ? sg.start - u : u - sg.end; if (d < F) w = 0.5 + 0.5 * std::cos(std::numbers::pi * double(d) / double(F)); }
        if (w <= best) continue;
        double g = cur.mode == Mode::Gain ? std::clamp(cur.gainDb, -kMaxReductionDb, 0.0)
                                          : std::clamp(cur.targetDb - 10 * std::log10(sg.sumDb / std::max(1, sg.frames) + 1e-14), -kMaxReductionDb, 0.0);
        best = w; bestDb = g;
    }
    return std::pow(10.0, best * bestDb / 20);
}

template <typename T>
void BreathEngine::processT(T* const* io, int numCh, int n) noexcept {
    cur = pending;
    const int nc = std::min(numCh, nch), na = std::max(1, std::min(nc, analysisCh));
    double maxRed = 0;
    for (int i = 0; i < n; ++i) {
        double m = 0; for (int c = 0; c < na; ++c) m += double(io[c][i]); m /= na;
        det.push(m);
        lvSum += m * m - lvRing[size_t(lvPos)]; lvRing[size_t(lvPos)] = m * m; lvPos = (lvPos + 1) % lvLen;
        if (++hopCount >= hop) { hopCount = 0; analyseHop(); }
        const double g = gainAt(t - D);
        maxRed = std::max(maxRed, -20 * std::log10(g));
        for (int c = 0; c < nc; ++c) {
            const double xd = delay[size_t(c)][size_t(dPos)]; delay[size_t(c)][size_t(dPos)] = double(io[c][i]);
            double out = cur.deltaOnly ? xd * (1 - g) : xd * g;
            if (cur.bypass) out = xd;
            io[c][i] = T(out);
        }
        if (gainTrace && gainTrace->size() < gainTrace->capacity()) gainTrace->push_back(float(g));
        dPos = (dPos + 1) % D; ++t;
        if ((t & 4095) == 0) lvSum = std::max(0.0, lvSum);
    }
    { float prev = meterReductionDb.load(std::memory_order_relaxed); const float v = float(maxRed); while (v > prev && !meterReductionDb.compare_exchange_weak(prev, v)) {} }
    meterLevelDb.store(float(10 * std::log10(std::max(lvSum, 0.0) / lvLen + 1e-14))); meterVoiceDb.store(float(voiceDb)); meterFloorDb.store(float(floorDb));
}

template void BreathEngine::processT<float>(float* const*, int, int) noexcept;
template void BreathEngine::processT<double>(double* const*, int, int) noexcept;
} // namespace fixbreath
