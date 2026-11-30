#include "LinearPhase.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace peq {
namespace {
double besselI0(double x) {
    double s = 1, t = 1; for (int k = 1; k < 80; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; if (t < 1e-17 * s) break; }
    return s;
}
int log2i(int v) { int o = 0; while ((1 << o) < v) ++o; return o; }
int partitionFor(int taps) { return std::max(256, taps / 64); }
}

int LinearPhaseEngine::tapsFor(double rate, int r) {
    const int base = 2048 << std::clamp(r, 0, kNumRes - 1); // 2048 .. 32768 at 44.1/48 kHz
    const int mul = rate <= 50000 ? 1 : (rate <= 100000 ? 2 : 4);
    return base * mul;
}

void LinearPhaseEngine::prepare(double baseRate) {
    fs = baseRate;
    maxL = tapsFor(fs, kNumRes - 1); maxP = partitionFor(maxL);
    // every slot must hold K*(2P) = 2L complex values for any resolution
    for (int i = 0; i < SlotExchange::kSlots; ++i) for (auto& h : slots[i].H) h.assign(size_t(2 * maxL), cplx{});
    slots[kIdentity].H[0].assign(size_t(2 * maxL), cplx{});
    for (int c = 0; c < 2; ++c) {
        fdl[c].assign(size_t(2 * maxL), cplx{});
        inBuf[c].assign(size_t(maxP), 0.0); prevIn[c].assign(size_t(maxP), 0.0); outBuf[c].assign(size_t(maxP), 0.0);
        accA[c].assign(size_t(2 * maxP), cplx{}); accB[c].assign(size_t(2 * maxP), cplx{});
    }
    tmpX.assign(size_t(2 * maxP), cplx{});
    ffts.clear();
    for (int o = 0; o <= log2i(2 * maxP); ++o) ffts.push_back(o >= 9 ? std::make_unique<FFT>(o) : nullptr);
    kernel.assign(size_t(maxL), 0.0);
    ex.reset(); cur = from = -1;
    configure(res);
}

void LinearPhaseEngine::configure(int r) noexcept {
    res = std::clamp(r, 0, kNumRes - 1);
    L = tapsFor(fs, res); P = partitionFor(L); K = L / P;
    fftP = ffts[size_t(log2i(2 * P))].get();
    ++config;
    configAtomic.store(config); lAtomic.store(L); pAtomic.store(P);
    fadeBlocks = std::max(1, int(0.03 * fs) / P);
    // identity kernel: a delta at L/2 lies at the start of partition (L/2)/P -> that partition's spectrum is all ones
    auto& I = slots[kIdentity];
    std::fill(I.H[0].begin(), I.H[0].begin() + 2 * L, cplx{});
    const int p0 = (L / 2) / P;
    std::fill(I.H[0].begin() + p0 * 2 * P, I.H[0].begin() + (p0 + 1) * 2 * P, cplx(1.0, 0.0));
    I.diagonal = true; I.config = config;
    cur = kIdentity; from = -1; ex.setInUse(cur, -1);
    reset();
}

void LinearPhaseEngine::reset() noexcept {
    for (int c = 0; c < 2; ++c) {
        std::fill(fdl[c].begin(), fdl[c].end(), cplx{});
        std::fill(inBuf[c].begin(), inBuf[c].end(), 0.0); std::fill(prevIn[c].begin(), prevIn[c].end(), 0.0);
        std::fill(outBuf[c].begin(), outBuf[c].end(), 0.0);
    }
    fdlPos = 0; ioPos = 0;
}

bool LinearPhaseEngine::design(const EqSnapshot& s) {
    const int cfg = configAtomic.load(), Ld = lAtomic.load(), Pd = pAtomic.load(), Kd = Ld / Pd;
    const int slot = ex.acquireFreeSlot();
    if (slot < 0) return false;
    const int N = 2 * Ld;
    FFT bigLocal(log2i(N)); // size depends on the resolution; the designer thread may allocate
    // collect enabled bands
    BandParams bp[kNumBandsMax]; int nb = 0;
    for (int i = 0; i < kNumBandsMax; ++i) if (s.bands[size_t(i)].enabled) bp[nb++] = effectiveBand(s.bands[size_t(i)], s.dynDb[size_t(i)]);
    std::vector<double> mag[4]; for (auto& m : mag) m.assign(size_t(N / 2 + 1), 0.0);
    bool diagonal = true;
    for (int k = 0; k <= N / 2; ++k) {
        const double f = std::max(0.5 * fs / N, k * fs / N);
        Mat2 m;
        for (int i = 0; i < nb; ++i) m = placementMatrix(cplx(std::abs(evalBandAnalog(bp[i], f)), 0.0), bp[i].placement, s.stereo) * m;
        mag[0][size_t(k)] = m.a.real(); mag[1][size_t(k)] = m.b.real(); mag[2][size_t(k)] = m.c.real(); mag[3][size_t(k)] = m.d.real();
        if (std::abs(m.b) > 1e-12 || std::abs(m.c) > 1e-12 || std::abs(m.a - m.d) > 1e-12) diagonal = false;
    }
    std::vector<cplx> buf(static_cast<size_t>(N));
    std::vector<cplx> part(static_cast<size_t>(2 * Pd));
    const FFT& fp = *ffts[size_t(log2i(2 * Pd))];
    const double beta = kaiserBeta >= 0 ? kaiserBeta : (Ld >= tapsFor(fs, 3) ? 0.0 : 1.0), i0b = besselI0(beta);
    for (int e = 0; e < (diagonal ? 1 : 4); ++e) {
        for (int k = 0; k <= N / 2; ++k) { buf[size_t(k)] = mag[e][size_t(k)]; if (k > 0 && k < N / 2) buf[size_t(N - k)] = mag[e][size_t(k)]; }
        bigLocal.inverse(buf.data());
        // zero-phase impulse centred at 0 -> centre at L/2, window to L taps
        for (int n = 0; n < Ld; ++n) {
            const int m = n - Ld / 2;
            const double r = double(m) / (Ld / 2);
            const double w = besselI0(beta * std::sqrt(std::max(0.0, 1 - r * r))) / i0b;
            kernel[size_t(n)] = buf[size_t((m + N) % N)].real() * w;
        }
        // partition spectra
        auto& H = slots[slot].H[e];
        for (int p = 0; p < Kd; ++p) {
            std::fill(part.begin(), part.end(), cplx{});
            for (int i = 0; i < Pd; ++i) part[size_t(i)] = kernel[size_t(p * Pd + i)];
            fp.forward(part.data());
            std::copy(part.begin(), part.end(), H.begin() + p * 2 * Pd);
        }
    }
    slots[slot].diagonal = diagonal;
    slots[slot].config = cfg;
    if (configAtomic.load() != cfg) return false; // configuration changed while designing
    ex.publish(slot);
    return true;
}

void LinearPhaseEngine::adopt() noexcept {
    const int l = ex.getLatest();
    if (l < 0 || l == cur || from >= 0 || slots[l].config != config) return;
    from = cur; cur = l; fadePos = 0;
    ex.setInUse(cur, from);
}

void LinearPhaseEngine::processBlock(bool stereo) noexcept {
    const int nc = stereo ? 2 : 1, N2 = 2 * P;
    // new input spectra into the frequency-domain delay line
    fdlPos = (fdlPos == 0 ? K : fdlPos) - 1;
    for (int c = 0; c < nc; ++c) {
        cplx* X = fdl[c].data() + size_t(fdlPos) * size_t(N2);
        for (int i = 0; i < P; ++i) { X[i] = prevIn[c][size_t(i)]; X[i + P] = inBuf[c][size_t(i)]; }
        fftP->forward(X);
        std::copy(inBuf[c].begin(), inBuf[c].begin() + P, prevIn[c].begin());
    }
    auto accumulate = [&](const Slot& s, std::vector<cplx>* acc) {
        for (int c = 0; c < nc; ++c) std::fill(acc[c].begin(), acc[c].begin() + N2, cplx{});
        for (int p = 0; p < K; ++p) {
            const int idx = (fdlPos + p) % K;
            const cplx* XL = fdl[0].data() + size_t(idx) * size_t(N2);
            const cplx* XR = fdl[1].data() + size_t(idx) * size_t(N2);
            const cplx* H0 = s.H[0].data() + size_t(p) * size_t(N2);
            if (s.diagonal || !stereo) {
                for (int i = 0; i < N2; ++i) acc[0][size_t(i)] += XL[i] * H0[i];
                if (stereo) for (int i = 0; i < N2; ++i) acc[1][size_t(i)] += XR[i] * H0[i];
            } else {
                const cplx* H1 = s.H[1].data() + size_t(p) * size_t(N2);
                const cplx* H2 = s.H[2].data() + size_t(p) * size_t(N2);
                const cplx* H3 = s.H[3].data() + size_t(p) * size_t(N2);
                for (int i = 0; i < N2; ++i) {
                    acc[0][size_t(i)] += XL[i] * H0[i] + XR[i] * H1[i];
                    acc[1][size_t(i)] += XL[i] * H2[i] + XR[i] * H3[i];
                }
            }
        }
        for (int c = 0; c < nc; ++c) fftP->inverse(acc[c].data());
    };
    accumulate(slots[cur], accA);
    if (from >= 0) accumulate(slots[from], accB);
    for (int c = 0; c < nc; ++c)
        for (int i = 0; i < P; ++i) {
            double y = accA[c][size_t(P + i)].real();
            if (from >= 0) {
                const double t = (fadePos + double(i + 1) / P) / fadeBlocks;
                y = accB[c][size_t(P + i)].real() + t * (y - accB[c][size_t(P + i)].real());
            }
            outBuf[c][size_t(i)] = y;
        }
    if (from >= 0 && ++fadePos >= fadeBlocks) { from = -1; ex.setInUse(cur, -1); }
}

void LinearPhaseEngine::process(double* Lch, double* Rch, int n, bool stereo) noexcept {
    adopt();
    for (int j = 0; j < n; ++j) {
        inBuf[0][size_t(ioPos)] = Lch[j];
        if (stereo) inBuf[1][size_t(ioPos)] = Rch[j];
        Lch[j] = outBuf[0][size_t(ioPos)];
        if (stereo) Rch[j] = outBuf[1][size_t(ioPos)];
        if (++ioPos == P) {
            ioPos = 0;
            if (cur >= 0) processBlock(stereo);
            else { std::fill(outBuf[0].begin(), outBuf[0].end(), 0.0); std::fill(outBuf[1].begin(), outBuf[1].end(), 0.0); }
            adopt();
        }
    }
}
} // namespace peq
