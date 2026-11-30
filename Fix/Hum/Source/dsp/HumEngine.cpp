#include "HumEngine.h"
#include "HumTuning.h"
#include "Seqlock.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace fixhum {
using namespace tuning;
namespace {
constexpr double kPi = std::numbers::pi;
}

// ------------------------------------------------------------------ helpers
double HumEngine::notchMagnitude(double f, double fc, double gain, double q) {
    const double w = f, w0 = fc, k = 1.0 / q;
    const std::complex<double> num(w0 * w0 - w * w, gain * k * w0 * w), den(w0 * w0 - w * w, k * w0 * w);
    return std::abs(den) < 1e-30 ? gain : std::abs(num / den);
}

double HumEngine::notchQ(double q, int k) { return q * std::pow(double(k), kQExponent); }

double HumEngine::reductionDb(int k) const noexcept {
    if (k <= 1) return std::max(0.0, cur.fundamentalDb);
    return std::max(0.0, cur.harmonicsDb - cur.slopeDbPerOct * std::log2(k / 2.0));
}

void HumEngine::Family::setFrequency(double nf, double analysisRate) noexcept {
    f = nf;
    for (int k = 0; k < kMaxHarmonics; ++k) {
        rot[size_t(k)] = std::polar(1.0, -2 * kPi * (k + 1) * f / analysisRate);
        sideRot[size_t(k)] = std::polar(1.0, -2 * kPi * (k + 1.5) * f / analysisRate);
        loRot[size_t(k)] = std::polar(1.0, -2 * kPi * (k + 0.5) * f / analysisRate);
    }
}

// ------------------------------------------------------------------ setup
void HumEngine::prepare(double sampleRate, int maxBlock, int numChannels) {
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2);
    decim = std::max(1, int(std::lround(fs / kAnalysisRate))); fsA = fs / decim;
    // 4th-order Butterworth low-pass at 0.4 * fsA (anti-alias for the analysis copy)
    const double qs[2] = { 0.5411961, 1.3065630 }, w = std::tan(kPi * 0.4 * fsA / fs);
    for (int s = 0; s < 2; ++s) {
        const double n0 = 1 / (1 + w / qs[s] + w * w);
        lpB[s][0] = w * w * n0; lpB[s][1] = 2 * w * w * n0; lpB[s][2] = w * w * n0;
        lpA[s][0] = 2 * (w * w - 1) * n0; lpA[s][1] = (1 - w / qs[s] + w * w) * n0;
    }
    blockLen = std::max(8, int(std::lround(kBlockSec * fsA)));
    blockWin.resize(size_t(blockLen));
    for (int i = 0; i < blockLen; ++i) blockWin[size_t(i)] = 2.0 * (0.5 - 0.5 * std::cos(2 * kPi * (i + 0.5) / blockLen));   // mean 1
    coefStep = 1.0 - std::exp(-32.0 / (kCoefSmoothSec * fs));
    for (int c = 0; c < 2; ++c) dry[c].assign(size_t(std::max(1, maxBlock)) + 64, 0.0);
    fir.prepare(fs, kFirSeconds, nch, kFirCrossfadeSec);
    fir.setDesigner([this](fix::LinearPhaseFir::MagnitudeFn& out) {
        FirSnap s; uint32_t v = 0; auto& last = lastDesigned;
        if (!firX.read(s, v) || s.n == 0) return false;
        bool same = std::abs(s.f0 - last.f0) < kRedesignHz && s.q == last.q && s.n == last.n;
        for (int k = 0; same && k < s.n; ++k) same = std::abs(s.depthDb[size_t(k)] - last.depthDb[size_t(k)]) < 0.25;
        if (same) return false;
        last = s;
        // a truncated kernel cannot realise a notch narrower than its time span allows: widen to the minimum bandwidth
        const double minBw = kFirMinBwTimeConstants / (kPi * (fir.latency() / fs));
        out = [s, minBw](double f) {
            double m = 1;
            for (int k = 0; k < s.n; ++k) {
                const double fk = (k + 1) * s.f0;
                // squared half-depth response (= forward-backward IIR): smooth minimum, which the sampled design reproduces
                const double h = notchMagnitude(f, fk, std::pow(10.0, -s.depthDb[size_t(k)] / 40), std::min(notchQ(s.q, k + 1), fk / minBw));
                m *= h * h;
            }
            return m;
        };
        return true;
    });
    if (!fir.offline()) fir.start();
    for (int c = 0; c < 2; ++c) delayLine[c].assign(size_t(fir.latency()), 0.0);
    reset();
}

void HumEngine::reset() noexcept {
    cur = pending;
    for (auto& z : lpZ) z[0] = z[1] = 0;
    decimCount = 0; blockCount = 0; histPos = 0; histCount = 0; protecting.fill(false); releaseCount.fill(0);
    const double bases[2] = { 50.0, 60.0 };
    for (int i = 0; i < 2; ++i) {
        auto& F = fam[i]; F.base = bases[i];
        F.osc.fill({ 1, 0 }); F.sideOsc.fill({ 1, 0 }); F.loOsc.fill({ 1, 0 }); F.acc.fill({}); F.sideAcc.fill({}); F.loAcc.fill({}); F.promSmooth = 0; F.rate = 0;
        for (auto& h : F.hist) h.fill({});
        for (auto& h : F.sideHist) h.fill(0.0);
        F.peakDb.fill(-100); F.coherence.fill(0); F.cohFree.fill(0); F.levelDb.fill(-120); F.prominenceDb = 0;
        F.setFrequency(cur.base == Base::Manual ? cur.manualHz * (i == 0 ? 1 : 60.0 / 50.0) : bases[i], fsA);
    }
    active = cur.base == Base::Hz60 ? 1 : 0; locked = false;
    weight.fill(cur.protect ? 0.0 : 1.0);
    for (auto& n : notch) { n = Notch {}; }
    fir.reset();
    for (auto& d : delayLine) std::fill(d.begin(), d.end(), 0.0);
    delayPos = 0;
}

// ------------------------------------------------------------------ analysis (decimated rate)
void HumEngine::analyse(double xin) noexcept {
    const double x = xin * blockWin[size_t(blockCount)];
    const int nA = std::min(kMaxHarmonics, int(0.45 * fsA / 60.0));
    for (int i = 0; i < 2; ++i) {
        auto& F = fam[i];
        const int nk = i == active ? nA : std::min(nA, 8);
        for (int k = 0; k < nk; ++k) {
            F.acc[size_t(k)] += x * F.osc[size_t(k)]; F.osc[size_t(k)] *= F.rot[size_t(k)];
            F.sideAcc[size_t(k)] += x * F.sideOsc[size_t(k)]; F.sideOsc[size_t(k)] *= F.sideRot[size_t(k)];
            F.loAcc[size_t(k)] += x * F.loOsc[size_t(k)]; F.loOsc[size_t(k)] *= F.loRot[size_t(k)];
        }
    }
    if (++blockCount >= blockLen) { blockCount = 0; endBlock(); }
}

void HumEngine::endBlock() noexcept {
    const int H = kHistoryBlocks, nA = std::min(kMaxHarmonics, int(0.45 * fsA / 60.0));
    const double T = blockLen / fsA, inv = 1.0 / blockLen;
    for (int i = 0; i < 2; ++i) {
        auto& F = fam[i];
        const int nk = i == active ? nA : std::min(nA, 8);
        for (int k = 0; k < nk; ++k) {
            F.hist[size_t(k)][size_t(histPos)] = F.acc[size_t(k)] * inv;
            F.sideHist[size_t(k)][size_t(histPos)] = 0.5 * (std::norm(F.sideAcc[size_t(k)] * inv) + std::norm(F.loAcc[size_t(k)] * inv));   // both side bands
            F.acc[size_t(k)] = {}; F.sideAcc[size_t(k)] = {}; F.loAcc[size_t(k)] = {};
            F.osc[size_t(k)] /= std::abs(F.osc[size_t(k)]); F.sideOsc[size_t(k)] /= std::abs(F.sideOsc[size_t(k)]); F.loOsc[size_t(k)] /= std::abs(F.loOsc[size_t(k)]);
        }
        for (int k = nk; k < kMaxHarmonics; ++k) { F.hist[size_t(k)][size_t(histPos)] = {}; F.sideHist[size_t(k)][size_t(histPos)] = 0; }
        F.histF[size_t(histPos)] = F.f;
    }
    histPos = (histPos + 1) % H; histCount = std::min(histCount + 1, H);
    if (histCount < 4) return;
    for (int i = 0; i < 2; ++i) {
        auto& F = fam[i];
        double wSum = 0; int nMeas = 0; std::array<std::pair<double, double>, kTrackHarmonicsLocked * kTrackPairs> meas {};
        const bool famLocked = F.promSmooth > kDetectDb; const int nTrack = famLocked ? kTrackHarmonicsLocked : kTrackHarmonics; std::array<double, 8> peaks {};
        for (int k = 0; k < kMaxHarmonics; ++k) {
            double p = 0, s = 0, e = 0; std::complex<double> r {};
            for (int m = 0; m < histCount; ++m) {
                const int idx = (histPos - 1 - m + 2 * H) % H, prev = (idx - 1 + H) % H;
                const auto z = F.hist[size_t(k)][size_t(idx)];
                p += std::norm(z); s += F.sideHist[size_t(k)][size_t(idx)]; e += std::norm(z);
                if (m + 1 < histCount) {
                    const auto rp = z * std::conj(F.hist[size_t(k)][size_t(prev)]);
                    r += rp;
                    if (k < nTrack && m < kTrackPairs && F.peakDb[size_t(k)] > kDetectDb) {   // absolute frequency from this pair (no wind-up)
                        // inverse-variance weight: phase noise of harmonic k ~ side-band power / (line power * k^2)
                        // times the line's stationarity (a note passing over the line lowers it) and extrapolated
                        // from the pair's centre (m + 1 blocks ago) to now with the tracked drift rate (no lag)
                        const double c = F.cohFree[size_t(k)];
                        const double wgt = (k + 1) * (k + 1) * std::pow(10.0, std::min(60.0, F.peakDb[size_t(k)]) / 10) * c * c;
                        meas[size_t(nMeas++)] = { F.histF[size_t(idx)] + std::arg(rp) / (2 * kPi * (k + 1) * T) + F.rate * (m + 1) * T, wgt }; wSum += wgt;
                    }
                }
            }
            // phase-aligned (drift-compensated) coherent mean -> fraction of the line power that is a stationary sinusoid
            //  free:  rotation compensated whatever it is -> "is there a stationary sinusoid near the line" (tracking, detection)
            //  line:  only the residual tracking error compensated -> "is it exactly at k * f" (protect music)
            auto fraction = [&](double maxOff) {
                const auto step = std::polar(1.0, -std::clamp(std::arg(r), -maxOff, maxOff)); std::complex<double> rotv { 1, 0 }, coh {};
                for (int m = histCount - 1; m >= 0; --m) { coh += F.hist[size_t(k)][size_t((histPos - 1 - m + 2 * H) % H)] * rotv; rotv *= step; }
                return std::norm(coh) / (histCount * histCount) / (e / histCount + 1e-30);
            };
            if (histCount > 1 && std::abs(r) > 0) {
                F.cohFree[size_t(k)] = fraction(kPi);
                F.coherence[size_t(k)] = fraction(2 * kPi * T * ((k + 1) * kCohOffsetHz + kCohOffsetMinHz));
            } else F.cohFree[size_t(k)] = F.coherence[size_t(k)] = 0;
            p /= histCount; s /= histCount;
            F.levelDb[size_t(k)] = 10 * std::log10(p + 1e-24);
            F.peakDb[size_t(k)] = 10 * std::log10((p + 1e-24) / (s + 1e-24));
            // line score: coherent power vs. what the rest would leave after averaging histCount blocks (a periodogram SNR
            // at ~1 / history resolution; noise or music -> ~0 dB). Locked: exactly at k * f, else anywhere near it
            if (k < 8) { const double c = famLocked ? F.coherence[size_t(k)] : F.cohFree[size_t(k)]; peaks[size_t(k)] = std::min(kLineScoreCapDb, 10 * std::log10(histCount * c / (1 - c + 1e-6) + 1e-12)); }

        }
        // prominence: mean line score of the first 8 harmonics - a hum family is stationary on all of its lines, music
        // partials near the lines of a family are not (single lines masked by music lower it only a little)
        const int n8 = std::min(8, nA); double sum = 0; for (int k = 0; k < n8; ++k) sum += peaks[size_t(k)];
        F.prominenceDb = sum / n8;
        F.promSmooth += (F.prominenceDb - F.promSmooth) * std::min(1.0, T / kProminenceTau);
        const bool track = cur.base != Base::Manual && F.promSmooth > kHoldBelowDb && wSum > 0;
        if (track) {
            // alpha-beta tracker: follows a steady drift without lag, single measurements are limited
            const double a = 1.0 - std::exp(-T / kTrackTau), b = 0.5 * a * a;
            // weighted median of the pair measurements: a loud note disturbing one line or pair does not pull the estimate
            std::sort(meas.begin(), meas.begin() + nMeas);
            double acc = 0, med = meas[0].first;
            for (int j = 0; j < nMeas; ++j) { acc += meas[size_t(j)].second; if (acc >= 0.5 * wSum) { med = meas[size_t(j)].first; break; } }
            // acquisition (not locked): no drift-rate integration, and a step only when the measurements agree
            // (otherwise a hum masked by loud music would let the estimate wander off)
            double agree = 0; for (int j = 0; j < nMeas; ++j) if (std::abs(meas[size_t(j)].first - med) < kAcquireAgreeHz) agree += meas[size_t(j)].second;
            if (famLocked || agree >= kAcquireAgreeFraction * wSum) {
                const double maxStep = famLocked ? kTrackMaxStep : kAcquireMaxStep;
                const double err = std::clamp(med - (F.f + F.rate * T), -maxStep, maxStep);
                F.rate = famLocked ? std::clamp(F.rate + b * err / T, -kTrackMaxRate, kTrackMaxRate) : 0.0;
                const double nf = std::clamp(F.f + F.rate * T + a * err, F.base * (1 - kMaxDeviation), F.base * (1 + kMaxDeviation));
                F.setFrequency(nf, fsA);
            }
        }
    }
    // which family is the hum
    if (cur.base == Base::Hz50) active = 0;
    else if (cur.base == Base::Hz60) active = 1;
    else if (cur.base == Base::Manual) active = std::abs(cur.manualHz - 60) < std::abs(cur.manualHz - 50) ? 1 : 0;
    else {
        const int other = 1 - active;
        const bool activeLocked = fam[active].promSmooth > kDetectDb;
        if (activeLocked ? (fam[other].promSmooth > fam[active].promSmooth + kSwitchDb && fam[other].promSmooth > kDetectDb)
                         : fam[other].promSmooth > fam[active].promSmooth + kSwitchUnlockedDb) active = other;
    }
    if (cur.base == Base::Manual) fam[active].setFrequency(cur.manualHz, fsA);
    locked = cur.base == Base::Manual || fam[active].promSmooth > kDetectDb;
    // music protection weights (faded)
    const double step = std::min(1.0, T / kProtectFadeSec);
    const auto& A = fam[active];
    for (int k = 0; k < kMaxHarmonics; ++k) {
        auto& pr = protecting[size_t(k)];
        auto& held = releaseCount[size_t(k)];
        // significance of a stationary component exactly at k * f (same statistic as the line score)
        const double c = A.coherence[size_t(k)], score = 10 * std::log10(histCount * c / (1 - c + 1e-6) + 1e-12);
        if (score < kProtectEnterDb) { pr = true; held = 0; }
        else if (score > kProtectReleaseDb) { if (pr && ++held * T >= kProtectReleaseSec) pr = false; }
        else held = 0;
        const double target = cur.protect && pr ? 0.0 : 1.0;
        weight[size_t(k)] += (target - weight[size_t(k)]) * step;
    }
    statFreq.store(A.f); statProm.store(A.promSmooth); statLocked.store(locked); statFamily.store(active == 0 ? 50 : 60);
    for (int k = 0; k < kMaxHarmonics; ++k) { statLevel[size_t(k)].store(float(A.levelDb[size_t(k)])); statCoh[size_t(k)].store(float(A.coherence[size_t(k)])); }
}

Status HumEngine::status() const noexcept {
    Status s; s.frequency = statFreq.load(); s.locked = statLocked.load(); s.family = statFamily.load(); s.prominenceDb = statProm.load();
    for (int k = 0; k < kMaxHarmonics; ++k) { s.levelDb[size_t(k)] = statLevel[size_t(k)].load(); s.appliedDb[size_t(k)] = statApplied[size_t(k)].load(); s.coherence[size_t(k)] = statCoh[size_t(k)].load(); }
    return s;
}

// ------------------------------------------------------------------ notches
void HumEngine::updateNotches(int) noexcept {
    const double f0 = fam[active].f;
    int n = 0;
    for (int k = 1; k <= std::min(cur.harmonics, kMaxHarmonics); ++k) { if (k * f0 >= kMaxNotchHz * fs) break; n = k; }
    for (int k = 0; k < kMaxHarmonics; ++k) {
        auto& N = notch[size_t(k)];
        const bool on = k < n;
        const double depth = on ? reductionDb(k + 1) * weight[size_t(k)] : 0.0;
        N.gT = std::tan(kPi * std::min((k + 1) * f0, 0.49 * fs) / fs); N.kT = 1.0 / notchQ(cur.q, k + 1); N.depthT = depth;
        if (N.g == 0) { N.g = N.gT; N.k = N.kT; N.depth = N.depthT; }
        N.g += (N.gT - N.g) * coefStep; N.k += (N.kT - N.k) * coefStep; N.depth += (N.depthT - N.depth) * coefStep;
        statApplied[size_t(k)].store(float(on ? N.depth : 0.0));
    }
    activeNotches = 0;
    for (int k = 0; k < kMaxHarmonics; ++k) if (notch[size_t(k)].depth > 0.01) activeNotches = k + 1;
}

template <typename T>
void HumEngine::processT(T* const* io, int numCh, int n) noexcept {
    const int nc = std::min(numCh, nch);
    if (cur.linearPhase != pending.linearPhase) fir.reset();
    cur = pending;
    if (cur.harmonics < 1) cur.harmonics = 1;
    for (int start = 0; start < n; start += 32) {
        const int m = std::min(32, n - start);
        // analysis on the input (mono sum, decimated)
        for (int j = 0; j < m; ++j) {
            const int na = std::max(1, std::min(nc, analysisCh)); double x = 0; for (int c = 0; c < na; ++c) x += double(io[c][start + j]); x /= na;
            for (int s = 0; s < 2; ++s) {
                const double y = lpB[s][0] * x + lpZ[s][0]; lpZ[s][0] = lpB[s][1] * x - lpA[s][0] * y + lpZ[s][1]; lpZ[s][1] = lpB[s][2] * x - lpA[s][1] * y; x = y;
            }
            if (++decimCount >= decim) { decimCount = 0; analyse(x); }
        }
        updateNotches(m);
        for (int c = 0; c < nc; ++c) {
            for (int j = 0; j < m; ++j) dry[c][size_t(j)] = double(io[c][start + j]);
            double* buf = dry[c].data();
            if (!cur.linearPhase) {
                for (int k = 0; k < activeNotches; ++k) {
                    auto& N = notch[size_t(k)];
                    const double a1 = 1 / (1 + N.g * (N.g + N.k)), a2 = N.g * a1, a3 = N.g * a2, mix = N.k * (std::pow(10.0, -N.depth / 20) - 1);
                    double s1 = N.s1[c], s2 = N.s2[c];
                    for (int j = 0; j < m; ++j) {
                        const double xin = c == 0 && k == 0 ? buf[j] : buf[j];
                        const double v3 = xin - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
                        s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
                        buf[j] = xin + mix * v1;
                    }
                    N.s1[c] = s1; N.s2[c] = s2;
                }
            }
        }
        if (cur.linearPhase) {
            FirSnap s; s.f0 = fam[active].f; s.q = cur.q;
            for (int k = 0; k < kMaxHarmonics; ++k) if (notch[size_t(k)].depthT > 0.01 || k < activeNotches) s.n = k + 1;
            for (int k = 0; k < s.n; ++k) s.depthDb[size_t(k)] = notch[size_t(k)].depth;
            firX.write(s);
            if (fir.offline()) fir.designNow();
            double* chs[2] = { dry[0].data(), dry[1].data() };
            // keep an exact copy of the input for delta / bypass, delayed by the FIR latency through the FIR's own identity path
            fir.process(chs, nc, m);
        }
        const int D = int(delayLine[0].size());
        for (int j = 0; j < m; ++j) {
            for (int c = 0; c < nc; ++c) {
                double x = double(io[c][start + j]);
                if (cur.linearPhase) { const double xd = delayLine[c][size_t(delayPos)]; delayLine[c][size_t(delayPos)] = x; x = xd; }   // aligned with the FIR output
                const double y = dry[c][size_t(j)];
                double out = cur.deltaOnly ? x - y : y;
                if (cur.bypass) out = x;
                io[c][start + j] = T(out);
            }
            if (cur.linearPhase) delayPos = (delayPos + 1) % D;
        }
    }
}

template void HumEngine::processT<float>(float* const*, int, int) noexcept;
template void HumEngine::processT<double>(double* const*, int, int) noexcept;
} // namespace fixhum
