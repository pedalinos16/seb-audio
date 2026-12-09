#include "UnmaskEngine.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace reveal {
using namespace maskcore;

namespace {
int nextPow2(int n) { int p = 1; while (p < n) p <<= 1; return p; }
int log2i(int n) { int o = 0; while ((1 << o) < n) ++o; return o; }
constexpr double kBandCam0 = 2.0, kBandCamStep = 1.5;
}

void UnmaskEngine::prepare(double sampleRate, int maxBlock) {
    fs = sampleRate;
    // decision model: same model, lower delay (longest window 32 ms, no backward masking), 5-ms hop
    dt = defaultTuning();
    dt.hopMs = hopMs; dt.resWindowMs[0] = 32.0; dt.bwdLookaheadMs = 0.0;
    dt.fullScaleSineDbSpl = pending.fullScaleDbSpl;
    anaMain.prepare(fs, dt); anaSc.prepare(fs, dt);
    eval.prepare(dt, fs, anaMain.hopSamples(), 2.0);
    nch = eval.bank().channels();
    const int maxFrames = std::max(maxBlock, peq::kSubBlock) / anaMain.hopSamples() + 4;
    fMain.assign(size_t(maxFrames), {}); fSc.assign(size_t(maxFrames), {});
    gTarget.assign(size_t(nch), 0.0); gSmooth.assign(size_t(nch), 0.0); camOf.assign(size_t(nch), 0.0);
    for (int i = 0; i < nch; ++i) camOf[size_t(i)] = hzToCam(eval.bank().fc(i));

    // ---- bells and the least-squares fit (channel gains -> band gains) ----
    for (int b = 0; b < kBands; ++b) {
        const double f = camToHz(kBandCam0 + kBandCamStep * b);
        bandHz[size_t(b)] = std::min(f, 0.45 * fs);
        bandQ[size_t(b)] = f / (kBandCamStep * erbHz(f));
        bells[b].prepare(fs, fs); listenBells[b].prepare(fs, fs);
        bells[b].enableGainCache(0.25); listenBells[b].enableGainCache(0.5);   // filters only move in gain
    }
    std::vector<double> A(size_t(nch * kBands), 0.0);   // dB response per dB of band gain
    for (int b = 0; b < kBands; ++b) {
        peq::BandParams p; p.type = peq::BandType::Bell; p.freq = bandHz[size_t(b)]; p.q = bandQ[size_t(b)]; p.gainDb = -6.0;
        for (int i = 0; i < nch; ++i)
            A[size_t(i * kBands + b)] = 20.0 * std::log10(std::max(1e-9, std::abs(peq::evalBandAnalog(p, eval.bank().fc(i))))) / -6.0;
    }
    // weights: channels inside the band range; P = (A^T W A + lambda I)^-1 A^T W
    std::vector<double> w(size_t(nch), 0.0);
    for (int i = 0; i < nch; ++i) w[size_t(i)] = (camOf[size_t(i)] >= kBandCam0 - 1.0 && camOf[size_t(i)] <= kBandCam0 + kBandCamStep * (kBands - 1) + 1.0
                                                  && eval.bank().fc(i) < 0.45 * fs) ? 1.0 : 0.0;
    std::vector<double> M(size_t(kBands * kBands), 0.0), I(size_t(kBands * kBands), 0.0);
    for (int r = 0; r < kBands; ++r) {
        for (int c = 0; c < kBands; ++c) {
            double s = 0; for (int i = 0; i < nch; ++i) s += A[size_t(i * kBands + r)] * w[size_t(i)] * A[size_t(i * kBands + c)];
            M[size_t(r * kBands + c)] = s + (r == c ? 0.02 : 0.0);
        }
        I[size_t(r * kBands + r)] = 1.0;
    }
    for (int c = 0; c < kBands; ++c) {   // Gauss-Jordan inverse (small, well conditioned, once per prepare)
        int piv = c; for (int r = c + 1; r < kBands; ++r) if (std::abs(M[size_t(r * kBands + c)]) > std::abs(M[size_t(piv * kBands + c)])) piv = r;
        for (int k = 0; k < kBands; ++k) { std::swap(M[size_t(c * kBands + k)], M[size_t(piv * kBands + k)]); std::swap(I[size_t(c * kBands + k)], I[size_t(piv * kBands + k)]); }
        const double d = M[size_t(c * kBands + c)];
        for (int k = 0; k < kBands; ++k) { M[size_t(c * kBands + k)] /= d; I[size_t(c * kBands + k)] /= d; }
        for (int r = 0; r < kBands; ++r) {
            if (r == c) continue;
            const double f = M[size_t(r * kBands + c)];
            if (f == 0.0) continue;
            for (int k = 0; k < kBands; ++k) { M[size_t(r * kBands + k)] -= f * M[size_t(c * kBands + k)]; I[size_t(r * kBands + k)] -= f * I[size_t(c * kBands + k)]; }
        }
    }
    fit.assign(size_t(kBands * nch), 0.0);
    for (int b = 0; b < kBands; ++b)
        for (int i = 0; i < nch; ++i) {
            double s = 0; for (int k = 0; k < kBands; ++k) s += I[size_t(b * kBands + k)] * A[size_t(i * kBands + k)] * w[size_t(i)];
            fit[size_t(b * nch + i)] = s;
        }
    aBand = 1.0 - std::exp(-peq::kSubBlock / (0.004 * fs));   // 4 ms glide of the band gains between decisions

    // ---- linear phase STFT ----
    N = nextPow2(int(std::lround(2048.0 * fs / 48000.0)));
    H = N / 8;
    fft = std::make_unique<Fft>(log2i(N));
    win.assign(size_t(N), 0.0);
    for (int i = 0; i < N; ++i) win[size_t(i)] = std::sqrt(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / N));
    inA.assign(size_t(N), 0.0); inB.assign(size_t(N), 0.0); outA.assign(size_t(2 * N), 0.0); outB.assign(size_t(2 * N), 0.0);
    re.assign(size_t(N), 0.0); im.assign(size_t(N), 0.0); re2.assign(size_t(N), 0.0); im2.assign(size_t(N), 0.0);
    binGain.assign(size_t(N / 2 + 1), 1.0); binCh.assign(size_t(N / 2 + 1), 0); binFrac.assign(size_t(N / 2 + 1), 0.0);
    for (int k = 0; k <= N / 2; ++k) {
        const double cam = hzToCam(std::max(1.0, k * fs / N));
        const double x = std::clamp((cam - camOf[0]) / (camOf[1] - camOf[0]), 0.0, double(nch - 1) - 1e-9);
        binCh[size_t(k)] = int(x); binFrac[size_t(k)] = x - int(x);
    }
    const int dl = nextPow2(N + 1);
    dryL.assign(size_t(dl), 0.0); dryR.assign(size_t(dl), 0.0); scDL.assign(size_t(dl), 0.0); scDR.assign(size_t(dl), 0.0);
    const int sb = peq::kSubBlock;
    bufA.assign(size_t(sb), 0.0); bufB.assign(size_t(sb), 0.0); sA.assign(size_t(sb), 0.0); sB.assign(size_t(sb), 0.0);
    mono.assign(size_t(sb), 0.0); monoSc.assign(size_t(sb), 0.0);
    reset();
}

void UnmaskEngine::reset() noexcept {
    anaMain.reset(); anaSc.reset(); eval.reset();
    std::fill(gTarget.begin(), gTarget.end(), 0.0); std::fill(gSmooth.begin(), gSmooth.end(), 0.0);
    bandTarget.fill(0); bandNow.fill(0); listenTarget.fill(0); listenNow.fill(0);
    for (auto& b : bells) b.reset();
    for (auto& b : listenBells) b.reset();
    for (auto& bank : flatSamples) for (auto& v : bank) v = 0;
    std::fill(inA.begin(), inA.end(), 0.0); std::fill(inB.begin(), inB.end(), 0.0);
    std::fill(outA.begin(), outA.end(), 0.0); std::fill(outB.begin(), outB.end(), 0.0);
    std::fill(dryL.begin(), dryL.end(), 0.0); std::fill(dryR.begin(), dryR.end(), 0.0);
    std::fill(scDL.begin(), scDL.end(), 0.0); std::fill(scDR.begin(), scDR.end(), 0.0);
    inPos = 0; hopCount = 0; outPos = 0; dPos = 0; tAbs = 0; first = true;
    for (auto& g : gainDb) g.store(0.0f);
    for (auto& l : lossDb) l.store(0.0f);
}

void UnmaskEngine::decide() noexcept {
    const auto& p = cur;
    const double thr = p.thresholdDb();
    const double camLo = hzToCam(std::min(p.freqLo, p.freqHi)), camHi = hzToCam(std::max(p.freqLo, p.freqHi));
    for (int i = 0; i < nch; ++i) {
        const double loss = ef.lossDb[i];
        const double excess = std::max(0.0, loss - thr);
        // frequency range with a 0.5-Cam taper at both ends
        const double c = camOf[size_t(i)];
        const double inRange = std::clamp(std::min(c - camLo, camHi - c) / 0.5 + 1.0, 0.0, 1.0);
        double g = p.amount * excess * inRange;
        g = p.mode == UnmaskMode::CutMasker ? -std::min(p.maxCutDb, g) : std::min(p.maxLiftDb, g);
        gTarget[size_t(i)] = g;
        lossDb[size_t(i)].store(float(loss), std::memory_order_relaxed);
    }
    // spectral smoothing over +-1 Cam (triangular) so that no narrow notches / peaks appear
    const double tri[5] = { 0.25, 0.5, 1.0, 0.5, 0.25 };
    const double hop = 1000.0 * anaMain.hopSamples() / fs;
    const double aA = 1.0 - std::exp(-hop / std::max(1.0, p.attackMs)), aR = 1.0 - std::exp(-hop / std::max(1.0, p.releaseMs));
    double maxG = 0;
    for (int i = 0; i < nch; ++i) {
        double s = 0, ws = 0;
        for (int k = -2; k <= 2; ++k) { const int j = i + k; if (j < 0 || j >= nch) continue; s += tri[k + 2] * gTarget[size_t(j)]; ws += tri[k + 2]; }
        const double g = s / ws;
        auto& gs = gSmooth[size_t(i)];
        gs += (std::abs(g) > std::abs(gs) ? aA : aR) * (g - gs);
        if (std::abs(gs) < 0.01 && g == 0.0) gs = 0.0;   // settle exactly: amount 0 / no masking = bit-exact pass-through
        gainDb[size_t(i)].store(float(gs), std::memory_order_relaxed);
        if (std::abs(gs) > std::abs(maxG)) maxG = gs;
    }
    maxGainDb.store(float(maxG), std::memory_order_relaxed);
    lossPercent.store(ef.lossPercent, std::memory_order_relaxed);
    // band gains (least squares) and the listening masks (bands where the decision acts)
    const double lim = p.mode == UnmaskMode::CutMasker ? p.maxCutDb + 3.0 : p.maxLiftDb + 3.0;
    for (int b = 0; b < kBands; ++b) {
        double s = 0; const double* row = &fit[size_t(b * nch)];
        double act = 0;
        for (int i = 0; i < nch; ++i) { s += row[i] * gSmooth[size_t(i)]; }
        for (int i = 0; i < nch; ++i) if (std::abs(camOf[size_t(i)] - (kBandCam0 + kBandCamStep * b)) <= 0.75) act = std::max(act, std::abs(gTarget[size_t(i)]));
        bandTarget[size_t(b)] = p.mode == UnmaskMode::CutMasker ? std::clamp(s, -lim, 0.0) : std::clamp(s, 0.0, lim);
        listenTarget[size_t(b)] = act > 0.5 ? -30.0 : 0.0;
    }
}

void UnmaskEngine::processLowLatency(double* a, double* b, int m, bool stereo, peq::EqBand* bank, const double* gains) noexcept {
    const int settle = int(0.05 * fs);
    auto& flat = flatSamples[bank == listenBells ? 1 : 0];
    for (int k = 0; k < kBands; ++k) {
        if (gains[k] == 0.0) {
            if (flat[k] >= settle) continue;                       // idle at 0 dB: exact pass-through
            flat[k] += m;
            if (flat[k] >= settle) { bank[k].reset(); continue; }  // its ring-down is over: drop the state, skip from now on
        } else flat[k] = 0;
        bank[k].setDynOffset(gains[k]);
        bank[k].process(a, b, m, stereo);
    }
}

void UnmaskEngine::stftFrame() noexcept {
    // two real channels packed into one complex FFT
    for (int i = 0; i < N; ++i) {
        const int s = (inPos + i) % N;   // oldest first
        re[size_t(i)] = inA[size_t(s)] * win[size_t(i)]; im[size_t(i)] = inB[size_t(s)] * win[size_t(i)];
    }
    fft->forward(re.data(), im.data());
    const bool stereo = cur.apply == ApplyTo::Stereo;
    const bool gainOnA = cur.apply != ApplyTo::Side, gainOnB = cur.apply != ApplyTo::Mid;
    for (int k = 0; k <= N / 2; ++k) {
        const int c = binCh[size_t(k)]; const double fr = binFrac[size_t(k)];
        const double gdb = gSmooth[size_t(c)] + fr * (gSmooth[size_t(std::min(c + 1, nch - 1))] - gSmooth[size_t(c)]);
        binGain[size_t(k)] = std::pow(10.0, gdb / 20.0);
    }
    for (int k = 0; k <= N / 2; ++k) {
        const int kn = (N - k) % N;
        const double g = binGain[size_t(k)];
        if (stereo) {
            re[size_t(k)] *= g; im[size_t(k)] *= g;
            if (kn != k) { re[size_t(kn)] *= g; im[size_t(kn)] *= g; }
            continue;
        }
        // separate A (= mid) and B (= side): A_k = (Z_k + conj Z_{N-k}) / 2, B_k = (Z_k - conj Z_{N-k}) / (2j)
        const double zr = re[size_t(k)], zi = im[size_t(k)], wr = re[size_t(kn)], wi = -im[size_t(kn)];
        double ar = 0.5 * (zr + wr), ai = 0.5 * (zi + wi), br = 0.5 * (zi - wi), bi = -0.5 * (zr - wr);
        const double ga = gainOnA ? g : 1.0, gb = gainOnB ? g : 1.0;
        ar *= ga; ai *= ga; br *= gb; bi *= gb;
        // Z_k = A_k + j B_k ; Z_{N-k} = conj(A_k) + j conj(B_k)
        re[size_t(k)] = ar - bi; im[size_t(k)] = ai + br;
        if (kn != k) { re[size_t(kn)] = ar + bi; im[size_t(kn)] = -ai + br; }
    }
    // inverse: ifft(Z) = conj(fft(conj(Z))) / N
    for (int i = 0; i < N; ++i) im[size_t(i)] = -im[size_t(i)];
    fft->forward(re.data(), im.data());
    const double scale = 2.0 * H / N / N;
    for (int i = 0; i < N; ++i) {
        const int o = (outPos + i) % (2 * N);
        outA[size_t(o)] += re[size_t(i)] * win[size_t(i)] * scale;
        outB[size_t(o)] += -im[size_t(i)] * win[size_t(i)] * scale;
    }
}

void UnmaskEngine::processLinear(double* a, double* b, int m) noexcept {
    // absolute sample counter tAbs; frames start at multiples of H and cover [start, start + N); the output of sample
    // s = tAbs - N is complete at time tAbs (all frames that cover it were synthesised) -> latency exactly N
    for (int j = 0; j < m; ++j) {
        inA[size_t(tAbs % N)] = a[j]; inB[size_t(tAbs % N)] = b[j];
        if ((tAbs + 1) % H == 0 && tAbs + 1 >= N) { inPos = int((tAbs + 1) % N); outPos = int((tAbs + 1 - N) % (2 * N)); stftFrame(); }
        if (tAbs >= N) {
            const size_t rd = size_t((tAbs - N) % (2 * N));
            a[j] = outA[rd]; b[j] = outB[rd]; outA[rd] = 0.0; outB[rd] = 0.0;
        } else { a[j] = 0.0; b[j] = 0.0; }
        ++tAbs;
    }
}

// Output gain; a setting shown as "0.0 dB" is exactly unity. The parameter's 0.01 dB steps come out of float arithmetic as
// e.g. -4.8e-7 dB for 0 dB (compiler dependent), which changed the last bit of every sample at Amount 0 (found by the CI).
static double outGain(double db) noexcept { return std::abs(db) < 0.005 ? 1.0 : std::pow(10.0, db / 20.0); }

void UnmaskEngine::process(float* const* io, int numCh, int n, const float* const* sc, int scCh) noexcept {
    cur = pending;
    if (first) {
        mixS = cur.mix; outS = outGain(cur.outDb); bypassS = cur.bypass ? 1.0 : 0.0; deltaS = cur.delta ? 1.0 : 0.0;
        activeEngine = cur.engine; first = false;
    }
    if (cur.engine != activeEngine) {   // latency changes with the engine: restart the STFT state
        activeEngine = cur.engine;
        std::fill(outA.begin(), outA.end(), 0.0); std::fill(outB.begin(), outB.end(), 0.0);
        std::fill(inA.begin(), inA.end(), 0.0); std::fill(inB.begin(), inB.end(), 0.0);
        hopCount = 0; outPos = 0; inPos = 0; tAbs = 0;
        for (auto& bl : bells) bl.reset();
    }
    anaMain.setFullScaleDbSpl(cur.fullScaleDbSpl); anaSc.setFullScaleDbSpl(cur.fullScaleDbSpl);
    anaMain.setDiffuseField(cur.headphones); anaSc.setDiffuseField(cur.headphones);
    anaMain.setLevelModel(cur.levelModel); anaSc.setLevelModel(cur.levelModel);
    if (cur.levelModel != eval.levelModelOn()) { eval.setLevelModel(cur.levelModel); eval.reset(); }
    const peq::StereoPlacement place = cur.apply == ApplyTo::Mid ? peq::StereoPlacement::Mid
                                     : cur.apply == ApplyTo::Side ? peq::StereoPlacement::Side : peq::StereoPlacement::Stereo;
    for (int b = 0; b < kBands; ++b) {
        peq::BandParams p; p.type = peq::BandType::Bell; p.freq = bandHz[size_t(b)]; p.q = bandQ[size_t(b)]; p.gainDb = 0.0;
        p.placement = numCh > 1 ? place : peq::StereoPlacement::Stereo;
        bells[b].setTarget(p);
        p.placement = peq::StereoPlacement::Stereo; listenBells[b].setTarget(p);
    }
    const bool stereoIo = numCh > 1;
    const bool linear = activeEngine == Engine::LinearPhase;
    const int lat = linear ? N : 0;
    const int dMask = int(dryL.size()) - 1;
    const double tMix = cur.mix, tOut = outGain(cur.outDb), tByp = cur.bypass ? 1.0 : 0.0, tDel = cur.delta ? 1.0 : 0.0;
    const double aS = 1.0 - std::exp(-1.0 / (0.02 * fs));   // 20 ms parameter smoothing
    const bool cut = cur.mode == UnmaskMode::CutMasker;
    for (int pos = 0; pos < n; pos += peq::kSubBlock) {
        const int m = std::min(peq::kSubBlock, n - pos);
        // ---- analysis (decision) ----
        std::array<float, peq::kSubBlock> mm{}, ms{};
        for (int j = 0; j < m; ++j) {
            const float l = io[0][pos + j], r = stereoIo ? io[1][pos + j] : l;
            const float sl = scCh > 0 ? sc[0][pos + j] : 0.0f, sr = scCh > 1 ? sc[1][pos + j] : sl;
            mm[size_t(j)] = 0.5f * (l + r); ms[size_t(j)] = 0.5f * (sl + sr);
            bufA[size_t(j)] = l; bufB[size_t(j)] = r; sA[size_t(j)] = sl; sB[size_t(j)] = sr;
        }
        const int k1 = anaMain.process(mm.data(), m, fMain.data(), int(fMain.size()));
        const int k2 = anaSc.process(ms.data(), m, fSc.data(), int(fSc.size()));
        for (int k = 0; k < std::min(k1, k2); ++k) {
            const AnalysisFrame* masker = cut ? &fMain[size_t(k)] : &fSc[size_t(k)];
            const AnalysisFrame& target = cut ? fSc[size_t(k)] : fMain[size_t(k)];
            if (eval.push(target, &masker, 1, ef)) decide();
        }
        for (int b = 0; b < kBands; ++b) {
            bandNow[size_t(b)] += aBand * (bandTarget[size_t(b)] - bandNow[size_t(b)]);
            listenNow[size_t(b)] += aBand * (listenTarget[size_t(b)] - listenNow[size_t(b)]);
            if (std::abs(bandNow[size_t(b)] - bandTarget[size_t(b)]) < 1e-4) bandNow[size_t(b)] = bandTarget[size_t(b)];
            if (std::abs(listenNow[size_t(b)] - listenTarget[size_t(b)]) < 1e-4) listenNow[size_t(b)] = listenTarget[size_t(b)];
        }
        // ---- listening aid source (before processing): the target's masked parts or the masker's masking parts ----
        const bool listen = cur.listen != Listen::Off;
        const bool listenMain = cur.listen == Listen::MaskerMasking ? cut : !cut;   // which input carries that signal
        std::array<double, peq::kSubBlock> la{}, lb{};
        if (listen) {
            for (int j = 0; j < m; ++j) { la[size_t(j)] = listenMain ? bufA[size_t(j)] : sA[size_t(j)]; lb[size_t(j)] = listenMain ? bufB[size_t(j)] : sB[size_t(j)]; }
            std::array<double, peq::kSubBlock> ca = la, cb = lb;
            processLowLatency(ca.data(), cb.data(), m, true, listenBells, listenNow.data());
            for (int j = 0; j < m; ++j) { la[size_t(j)] -= ca[size_t(j)]; lb[size_t(j)] -= cb[size_t(j)]; }   // = the active regions
        }
        // ---- wet path ----
        std::array<double, peq::kSubBlock> wa{}, wb{};
        for (int j = 0; j < m; ++j) { wa[size_t(j)] = bufA[size_t(j)]; wb[size_t(j)] = bufB[size_t(j)]; }
        if (linear) {
            double* pa = wa.data(); double* pb = wb.data();
            if (cur.apply != ApplyTo::Stereo)   // STFT works on (mid, side)
                for (int j = 0; j < m; ++j) { const double l = pa[j], r = pb[j]; pa[j] = 0.5 * (l + r); pb[j] = 0.5 * (l - r); }
            processLinear(pa, pb, m);
            if (cur.apply != ApplyTo::Stereo)
                for (int j = 0; j < m; ++j) { const double mid = pa[j], side = pb[j]; pa[j] = mid + side; pb[j] = mid - side; }
        } else {
            processLowLatency(wa.data(), wb.data(), m, stereoIo, bells, bandNow.data());
        }
        // ---- dry (aligned with the wet path), listen delay, mix / delta / output / bypass ----
        for (int j = 0; j < m; ++j) {
            dryL[size_t(dPos)] = bufA[size_t(j)]; dryR[size_t(dPos)] = bufB[size_t(j)];
            scDL[size_t(dPos)] = la[size_t(j)]; scDR[size_t(dPos)] = lb[size_t(j)];
            const int rd = (dPos - lat) & dMask;
            const double dl = dryL[size_t(rd)], dr = dryR[size_t(rd)], ll = scDL[size_t(rd)], lr = scDR[size_t(rd)];
            dPos = (dPos + 1) & dMask;
            mixS += aS * (tMix - mixS); outS += aS * (tOut - outS); bypassS += aS * (tByp - bypassS); deltaS += aS * (tDel - deltaS);
            double yl = dl + mixS * (wa[size_t(j)] - dl), yr = dr + mixS * (wb[size_t(j)] - dr);
            yl += deltaS * ((wa[size_t(j)] - dl) - yl); yr += deltaS * ((wb[size_t(j)] - dr) - yr);
            if (listen) { yl = ll; yr = lr; }
            yl *= outS; yr *= outS;
            yl += bypassS * (dl - yl); yr += bypassS * (dr - yr);
            io[0][pos + j] = float(yl);
            if (stereoIo) io[1][pos + j] = float(yr);
        }
    }
}

} // namespace reveal
