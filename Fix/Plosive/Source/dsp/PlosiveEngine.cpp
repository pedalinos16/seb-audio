#include "PlosiveEngine.h"
#include "PlosiveTuning.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace fixplosive {
using namespace tuning;
namespace { constexpr double kPi = std::numbers::pi; }

void PlosiveEngine::Svf::set(double fc, double q, double rate) noexcept {
    g = std::tan(kPi * std::min(fc, 0.45 * rate) / rate); k = 1.0 / q;
    a1 = 1.0 / (1.0 + g * (g + k)); a2 = g * a1; a3 = g * a2;
}
double PlosiveEngine::Svf::lp(int c, double x) noexcept {
    const double v3 = x - s2[c], v1 = a1 * s1[c] + a2 * v3, v2 = s2[c] + a2 * s1[c] + a3 * v3;
    s1[c] = 2 * v1 - s1[c]; s2[c] = 2 * v2 - s2[c]; return v2;
}
double PlosiveEngine::Svf::hp(int c, double x) noexcept {
    const double v3 = x - s2[c], v1 = a1 * s1[c] + a2 * v3, v2 = s2[c] + a2 * s1[c] + a3 * v3;
    s1[c] = 2 * v1 - s1[c]; s2[c] = 2 * v2 - s2[c]; return x - k * v1 - v2;
}

void PlosiveEngine::prepare(double sampleRate, int, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2);
    D = std::max(1, int(std::lround(kLookaheadMs * 1e-3 * fs)));
    for (auto& d : delay) d.assign(size_t(D), 0.0);
    minVal.assign(size_t(D + 2), 1.0); minIdx.assign(size_t(D + 2), 0);
    const double q = std::numbers::sqrt2 / 2;
    for (auto& s : detHp) s.set(kDetectHpHz, q, fs);
    for (auto& s : detLp) s.set(kDetectLpHz, q, fs);
    voiceHp.set(kVoiceHpHz, q, fs); voiceLp.set(kVoiceLpHz, q, fs);
    aAtk = 1 - std::exp(-1.0 / (kFastAttackMs * 1e-3 * fs)); aRel = 1 - std::exp(-1.0 / (kFastReleaseMs * 1e-3 * fs));
    bgRise = kBgRiseDbPerSec / fs; bgFall = 1 - std::exp(-1.0 / (kBgFallSec * fs));
    atkCoef = 1 - std::exp(-1.0 / (0.25 * D));
    typCoef = 1 - std::exp(-1.0 / (kTypicalSec * fs));   // reaches the target within the lookahead
    lastSplitHz = 0;
    reset();
}

void PlosiveEngine::reset() noexcept {
    cur = pending;
    auto clr = [](Svf& s) { s.s1[0] = s.s1[1] = s.s2[0] = s.s2[1] = 0; };
    for (auto& s : detHp) clr(s);
    for (auto& s : detLp) clr(s);
    for (auto& s : splitLp) clr(s);
    clr(voiceHp); clr(voiceLp);
    fastLf = fastVoice = 0; typical = kTypicalStartDb; bg = kBgFloorDb; gainLin = 1; inEvent = false;
    for (auto& d : delay) std::fill(d.begin(), d.end(), 0.0);
    dPos = 0; qHead = qTail = 0; sampleIdx = 0;
}

template <typename T>
void PlosiveEngine::processT(T* const* io, int numCh, int n) noexcept {
    cur = pending;
    const int nc = std::min(numCh, nch);
    const double fc = std::clamp(cur.freqLimitHz, 50.0, 500.0);
    if (fc != lastSplitHz) { for (auto& s : splitLp) s.set(fc, std::numbers::sqrt2 / 2, fs); lastSplitHz = fc; }
    const double sens = std::clamp(cur.sensitivity, 0.0, 100.0) / 100.0;
    const double aboveTyp = kAboveTypicalDbAt0 + (kAboveTypicalDbAt100 - kAboveTypicalDbAt0) * sens;
    const double riseDb = kRiseDbAt0 + (kRiseDbAt100 - kRiseDbAt0) * sens, dom = std::pow(10.0, (kDominanceDbAt0 + (kDominanceDbAt100 - kDominanceDbAt0) * sens) / 10);
    const double depth = (cur.mode == Mode::Gentle ? kGentleDepth : 1.0), maxRed = kMaxReductionDb * std::clamp(cur.strength, 0.0, 100.0) / 100.0;
    relCoef = 1 - std::exp(-1.0 / ((cur.mode == Mode::Gentle ? kReleaseGentleMs : kReleaseStrongMs) * 1e-3 * fs));
    const double minP = std::pow(10.0, kMinBurstDb / 10);
    const int Q = D + 2; double maxRedSeen = 0;
    for (int i = 0; i < n; ++i) {
        // ---- detection on the undelayed input (mono)
        const int na = std::max(1, std::min(nc, analysisCh)); double m = 0; for (int c = 0; c < na; ++c) m += double(io[c][i]); m /= na;
        const double f = voiceLp.lp(0, voiceHp.hp(0, m));
        const double d = detLp[1].lp(0, detLp[0].lp(0, detHp[1].hp(0, detHp[0].hp(0, m))));
        const double pd = d * d, pf = f * f;
        fastLf += (pd > fastLf ? aAtk : aRel) * (pd - fastLf);
        fastVoice += (pf > fastVoice ? aAtk : aRel) * (pf - fastVoice);
        const double lfDb = 10 * std::log10(fastLf + 1e-30);
        bg = lfDb > bg ? bg + std::min(lfDb - bg, bgRise) : bg + bgFall * (lfDb - bg); bg = std::max(bg, kBgFloorDb);   // dB
        const double voiceDb = 10 * std::log10(fastVoice + 1e-30), ratioDb = lfDb - voiceDb;
        if (voiceDb > kVoiceActiveDb) typical +=   // pops are short: they hardly move a 2 s average
            typCoef * (std::clamp(ratioDb, -60.0, 20.0) - typical);
        double target = 1.0;
        if (fastLf > minP && fastLf > dom * fastVoice && ratioDb > typical + aboveTyp) {
            const double over = lfDb - bg;
            if (over > riseDb) {
                const double red = depth * std::min(maxRed, over - kTargetAboveBgDb);   // gentle: a share of it (also of the maximum)
                target = std::pow(10.0, -red / 20);
            }
        }
        // ---- sliding minimum of the target over the lookahead window (monotonic queue)
        while (qTail != qHead && minVal[size_t((qTail - 1 + Q) % Q)] >= target) qTail = (qTail - 1 + Q) % Q;
        minVal[size_t(qTail)] = target; minIdx[size_t(qTail)] = sampleIdx; qTail = (qTail + 1) % Q;
        while (sampleIdx - minIdx[size_t(qHead)] > D) qHead = (qHead + 1) % Q;
        ++sampleIdx;
        const double gm = minVal[size_t(qHead)];
        gainLin += (gm < gainLin ? atkCoef : relCoef) * (gm - gainLin);
        if (gainLin > 0.99999 && gm >= 1.0) gainLin = 1.0;
        // ---- audio: delayed input, gain on the band below the frequency limit (complementary split)
        for (int c = 0; c < nc; ++c) {
            const double xd = delay[size_t(c)][size_t(dPos)]; delay[size_t(c)][size_t(dPos)] = double(io[c][i]);
            // removable part = input minus its 4th-order high-pass: output = gain * input + (1 - gain) * high-pass,
            // i.e. exactly the input outside pops and a clean high-pass at full reduction (no crossover phase error)
            const double low = xd - splitLp[1].hp(c, splitLp[0].hp(c, xd));
            const double removed = (1.0 - gainLin) * low;
            double out = cur.deltaOnly ? removed : xd - removed;
            if (cur.bypass) out = xd;
            io[c][i] = T(out);
        }
        dPos = (dPos + 1) % D;
        if (gainTrace && size_t(gainTrace->capacity()) > gainTrace->size()) gainTrace->push_back(float(gainLin));
        const double redDb = -20 * std::log10(std::max(gainLin, 1e-6));
        maxRedSeen = std::max(maxRedSeen, redDb);
        if (!inEvent && redDb > kEventDb) { inEvent = true; eventCount.fetch_add(1, std::memory_order_relaxed); if (eventLog && eventLog->size() < eventLog->capacity()) eventLog->push_back(sampleIdx - D); }
        else if (inEvent && redDb < 0.5) inEvent = false;
    }
    { float prev = meterReductionDb.load(std::memory_order_relaxed); const float v = float(maxRedSeen); while (v > prev && !meterReductionDb.compare_exchange_weak(prev, v)) {} }   // max until the GUI takes it
    meterVoiceDb.store(float(10 * std::log10(fastVoice + 1e-12))); meterLfDb.store(float(10 * std::log10(fastLf + 1e-12))); meterBgDb.store(float(bg));
}

template void PlosiveEngine::processT<float>(float* const*, int, int) noexcept;
template void PlosiveEngine::processT<double>(double* const*, int, int) noexcept;
} // namespace fixplosive
