#include "EqEngine.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <thread>

namespace peq {

namespace {
bool sameDyn(const DynParams& a, const DynParams& b) {
    return a.enabled == b.enabled && !(a.rangeDb < b.rangeDb || a.rangeDb > b.rangeDb) && a.autoThreshold == b.autoThreshold
        && !(a.thresholdDb < b.thresholdDb || a.thresholdDb > b.thresholdDb) && a.sidechain == b.sidechain;
}
bool sameBand(const BandParams& a, const BandParams& b) {
    auto eq = [](double x, double y) { return !(x < y || x > y); };
    return a.enabled == b.enabled && a.type == b.type && eq(a.freq, b.freq) && eq(a.gainDb, b.gainDb) && eq(a.q, b.q)
        && a.slopeDbPerOct == b.slopeDbPerOct && a.placement == b.placement && sameDyn(a.dyn, b.dyn);
}
} // namespace

void EqEngine::setPhaseMode(PhaseMode m, int res) noexcept { pendingMode = m; pendingRes = std::clamp(res, 0, LinearPhaseEngine::kNumRes - 1); }

int EqEngine::latencySamples() const noexcept {
    const PhaseMode m = pendingMode;
    if (m == PhaseMode::Natural) return natural.latency();
    if (m == PhaseMode::Linear) return LinearPhaseEngine::tapsFor(fs, pendingRes) / 2 + std::max(256, LinearPhaseEngine::tapsFor(fs, pendingRes) / 64);
    return 0;
}

void EqEngine::applyMode() noexcept {
    if (pendingMode == mode && pendingRes == lpRes && !firstBlock) return;
    const bool resChanged = pendingRes != lpRes;
    mode = pendingMode; lpRes = pendingRes; firstBlock = false;
    modeAtomic.store(int(mode));
    for (auto& b : bands) b.reset();
    for (int c = 0; c < 2; ++c) { up1[c].reset(); dn1[c].reset(); up2[c].reset(); dn2[c].reset(); fu1[c].reset(); fu2[c].reset(); fd1[c].reset(); fd2[c].reset(); }
    natural.reset();
    if (mode == PhaseMode::Linear && (resChanged || !linear.ready() || linear.resolution() != lpRes)) { linear.configure(lpRes); designedVersion = 0xffffffffu; kernelMode.store(-1); }
    else linear.reset();
    snapValid = false;
    worker.poke();
}

void EqEngine::publishSnapshot(bool stereo) noexcept {
    EqSnapshot s;
    s.stereo = stereo;
    for (size_t i = 0; i < size_t(kMaxBands); ++i) { s.bands[i] = bands[i].target(); s.dynDb[i] = double(dynDb[i].load(std::memory_order_relaxed)); }
    if (snapValid) {
        bool same = s.stereo == lastSnap.stereo;
        for (size_t i = 0; same && i < size_t(kMaxBands); ++i)
            same = sameBand(s.bands[i], lastSnap.bands[i]) && std::abs(s.dynDb[i] - lastSnap.dynDb[i]) < 0.01;
        if (same) return;
    }
    lastSnap = s; snapValid = true;
    snapX.write(s);
}

void EqEngine::designerJob() {
    EqSnapshot s; uint32_t v = 0;
    const int m = modeAtomic.load();
    if (m == int(PhaseMode::ZeroLatency)) return;
    if (!snapX.read(s, v)) return;
    if (v == designedVersion && m == designedMode && !(m == int(PhaseMode::Linear) && !linear.hasDesignedKernel())) return;
    bool ok = false;
    if (m == int(PhaseMode::Natural)) ok = natural.design(s);
    else ok = linear.design(s);
    if (ok) { designedVersion = v; designedMode = m; kernelMode.store(m); kernelsDesigned.fetch_add(1); }
}

bool EqEngine::waitForKernel(int timeoutMs) {
    const auto start = kernelsDesigned.load();
    for (int t = 0; t < timeoutMs; t += 2) {
        if (kernelsDesigned.load() != start) return true;
        worker.poke();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

void EqEngine::prepare(double sampleRate, int, int numChannels) {
    worker.stop();
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2);
    os = fs < 80000.0 ? 4 : (fs < 160000.0 ? 2 : 1);
    const double pass = 0.4535 * fs;
    for (int c = 0; c < 2; ++c) {
        up1[c].setup(fs, pass); dn1[c].setup(fs, pass);
        up2[c].setup(2 * fs, pass); dn2[c].setup(2 * fs, pass);
        fu1[c].setup(fs, pass); fd1[c].setup(fs, pass); fu2[c].setup(2 * fs, pass); fd2[c].setup(2 * fs, pass);
    }
    firResamplerLatency = os == 1 ? 0.0 : (os == 2 ? fu1[0].pairLatencyBase() : fu1[0].pairLatencyBase() + fu2[0].pairLatencyBase() / 2.0);
    natural.prepare(fs, fs * os, firResamplerLatency);
    linear.prepare(fs);
    maxDelay = LinearPhaseEngine::tapsFor(fs, LinearPhaseEngine::kNumRes - 1) + 4096;
    dryDelay[0].assign(size_t(maxDelay), 0.0); dryDelay[1].assign(size_t(maxDelay), 0.0); dryPos = 0;
    firstBlock = true; designedVersion = 0xffffffffu; designedMode = -1; kernelMode.store(-1); snapValid = false;
    for (auto& b : bands) b.prepare(fs * os, fs);
    for (auto& d : detectors) d.prepare(fs);
    outCoef = 1.0 - std::exp(-1.0 / (0.02 * fs / 3.0)); // ~20 ms to settle
    bypassStep = 1.0 / std::max(1.0, 0.02 * fs);
    outGain = outTarget; bypassMix = bypassTarget;
    reset();
    worker.start([this] { designerJob(); }, 15);
}

void EqEngine::reset() {
    for (int c = 0; c < 2; ++c) { up1[c].reset(); dn1[c].reset(); up2[c].reset(); dn2[c].reset(); }
    for (auto& b : bands) b.reset();
    for (auto& d : detectors) d.reset();
    for (auto& d : dynDb) d.store(0.0f);
    for (int c = 0; c < 2; ++c) { fu1[c].reset(); fu2[c].reset(); fd1[c].reset(); fd2[c].reset(); }
    for (auto& d : dryDelay) std::fill(d.begin(), d.end(), 0.0);
    natural.reset(); linear.reset();
}

void EqEngine::runDetectors(int m, bool stereo, bool haveSc) noexcept {
    bool msReady = false, scMsReady = false;
    for (size_t i = 0; i < size_t(kMaxBands); ++i) {
        const BandParams& p = bands[i].target();
        BandDetector& det = detectors[i];
        const bool want = p.enabled && p.dyn.enabled && hasGain(p.type);
        if (!want && !det.isActive()) { bands[i].setDynOffset(0.0); dynDb[i].store(0.0f, std::memory_order_relaxed); continue; }
        const bool sc = haveSc && p.dyn.sidechain;
        const double* L = sc ? scL.data() : dryL.data();
        const double* R = sc ? scR.data() : dryR.data();
        const double* a = L; const double* b = stereo ? R : nullptr;
        if (stereo) {
            switch (p.placement) {
            case StereoPlacement::Stereo: break;
            case StereoPlacement::Left: b = nullptr; break;
            case StereoPlacement::Right: a = R; b = nullptr; break;
            case StereoPlacement::Mid:
            case StereoPlacement::Side: {
                auto& rdy = sc ? scMsReady : msReady;
                auto& M = sc ? scM : dM; auto& S = sc ? scS : dS;
                if (!rdy) { for (int j = 0; j < m; ++j) { M[size_t(j)] = 0.5 * (L[j] + R[j]); S[size_t(j)] = 0.5 * (L[j] - R[j]); } rdy = true; }
                a = p.placement == StereoPlacement::Mid ? M.data() : S.data(); b = nullptr; break;
            }
            }
        }
        DynParams d = p.dyn; if (!want) d.enabled = false;
        const double off = det.process(a, b, m, p.freq, p.q, d);
        bands[i].setDynOffset(off);
        dynDb[i].store(float(off), std::memory_order_relaxed);
    }
}

void EqEngine::processSub(double* L, double* R, int n, bool stereo) noexcept {
    for (auto& b : bands) b.process(L, R, n, stereo); // disabled bands only update their state
}

void EqEngine::process(float* const* ch, int numCh, int n, const float* const* sc, int scCh) noexcept { processImpl(ch, numCh, n, sc, scCh); }
void EqEngine::process(double* const* ch, int numCh, int n, const double* const* sc, int scCh) noexcept { processImpl(ch, numCh, n, sc, scCh); }

template <typename T>
void EqEngine::processImpl(T* const* ch, int numCh, int n, const T* const* sc, int scCh) noexcept {
    const bool stereo = numCh >= 2;
    const bool haveSc = sc != nullptr && scCh > 0;
    applyMode();
    const int lat = latencySamples();
    const int nc = stereo ? 2 : 1;
    for (int start = 0; start < n; start += kSubBlock) {
        const int m = std::min(kSubBlock, n - start);
        for (int j = 0; j < m; ++j) {
            dryL[j] = bL[j] = double(ch[0][start + j]);
            dryR[j] = bR[j] = stereo ? double(ch[1][start + j]) : 0.0;
            if (haveSc) { scL[j] = double(sc[0][start + j]); scR[j] = double(sc[scCh > 1 ? 1 : 0][start + j]); }
        }
        runDetectors(m, stereo, haveSc);
        if (mode != PhaseMode::ZeroLatency) {
            publishSnapshot(stereo);
            if (offline) // non-real-time only: wait (bounded) for the first kernel of this mode
                for (int t = 0; t < 5000 && kernelMode.load() != int(mode); ++t) { worker.poke(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
        }
        // dry path delayed by the current latency (for bypass / not-yet-ready kernels)
        double dlyL[kSubBlock], dlyR[kSubBlock];
        for (int j = 0; j < m; ++j) {
            dryDelay[0][size_t(dryPos)] = dryL[size_t(j)]; dryDelay[1][size_t(dryPos)] = dryR[size_t(j)];
            const int rp = (dryPos - lat + maxDelay) % maxDelay;
            dlyL[j] = dryDelay[0][size_t(rp)]; dlyR[j] = dryDelay[1][size_t(rp)];
            dryPos = (dryPos + 1) % maxDelay;
        }
        double* base[2] = {bL.data(), bR.data()};
        if (mode == PhaseMode::Linear) {
            linear.process(bL.data(), bR.data(), m, stereo); // identity kernel until the first design arrives
        } else {
            const bool fir = mode == PhaseMode::Natural;
            double* io[2] = {iL.data(), iR.data()};
            for (int c = 0; c < nc; ++c) {
                if (os == 1) std::copy(base[c], base[c] + m, io[c]);
                else if (os == 2) { if (fir) fu1[c].upsample(base[c], io[c], m); else up1[c].upsample(base[c], io[c], m); }
                else if (fir) { fu1[c].upsample(base[c], mid.data(), m); fu2[c].upsample(mid.data(), io[c], 2 * m); }
                else { up1[c].upsample(base[c], mid.data(), m); up2[c].upsample(mid.data(), io[c], 2 * m); }
            }
            processSub(iL.data(), iR.data(), m * os, stereo);
            for (int c = 0; c < nc; ++c) {
                if (os == 1) std::copy(io[c], io[c] + m, base[c]);
                else if (os == 2) { if (fir) fd1[c].downsample(io[c], base[c], m); else dn1[c].downsample(io[c], base[c], m); }
                else if (fir) { fd2[c].downsample(io[c], mid.data(), 2 * m); fd1[c].downsample(mid.data(), base[c], m); }
                else { dn2[c].downsample(io[c], mid.data(), 2 * m); dn1[c].downsample(mid.data(), base[c], m); }
            }
            if (fir) natural.process(bL.data(), bR.data(), m, stereo);
        }
        for (int j = 0; j < m; ++j) {
            outGain += outCoef * (outTarget - outGain);
            if (bypassMix < bypassTarget) bypassMix = std::min(bypassTarget, bypassMix + bypassStep);
            else if (bypassMix > bypassTarget) bypassMix = std::max(bypassTarget, bypassMix - bypassStep);
            const double w = 1.0 - bypassMix;
            ch[0][start + j] = T(w * outGain * bL[j] + bypassMix * dlyL[j]);
            if (stereo) ch[1][start + j] = T(w * outGain * bR[j] + bypassMix * dlyR[j]);
        }
    }
}

template void EqEngine::processImpl<float>(float* const*, int, int, const float* const*, int) noexcept;
template void EqEngine::processImpl<double>(double* const*, int, int, const double* const*, int) noexcept;

} // namespace peq
