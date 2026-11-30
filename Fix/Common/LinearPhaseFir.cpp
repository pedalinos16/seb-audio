#include "LinearPhaseFir.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace fix {
namespace {
int log2i(int v) { int o = 0; while ((1 << o) < v) ++o; return o; }
double besselI0(double x) { double s = 1, t = 1; for (int k = 1; k < 80; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; if (t < 1e-17 * s) break; } return s; }
}

void LinearPhaseFir::prepare(double sampleRate, double seconds, int numChannels, double crossfadeSec) {
    stop();
    fs = sampleRate; nch = std::clamp(numChannels, 1, 2);
    L = 1 << log2i(int(seconds * fs)); P = std::max(256, L / 32); K = L / P;
    fftP = std::make_unique<peq::FFT>(log2i(2 * P)); fftBig = std::make_unique<peq::FFT>(log2i(2 * L));
    for (auto& s : slot) s.assign(size_t(2 * L), {});
    for (int c = 0; c < 2; ++c) {
        fdl[c].assign(size_t(2 * L), {}); accA[c].assign(size_t(2 * P), {}); accB[c].assign(size_t(2 * P), {});
        inBuf[c].assign(size_t(P), 0.0); prevIn[c].assign(size_t(P), 0.0); outBuf[c].assign(size_t(P), 0.0);
    }
    designBuf.assign(size_t(2 * L), {}); kernel.assign(size_t(L), 0.0);
    fadeBlocks = std::max(1, int(crossfadeSec * fs) / P);
    ex.reset(); cur = from = -1;
    // identity kernel (pure delay of L/2) until the first designed kernel arrives: latency is exact from the start
    const int p0 = (L / 2) / P;
    std::fill(slot[0].begin() + p0 * 2 * P, slot[0].begin() + (p0 + 1) * 2 * P, std::complex<double>(1.0, 0.0));
    cur = 0; ex.setInUse(0, -1);
    reset();
}

void LinearPhaseFir::start(int intervalMs) { worker.start([this] { design(); }, intervalMs); }
void LinearPhaseFir::stop() { worker.stop(); }

void LinearPhaseFir::reset() noexcept {
    for (int c = 0; c < 2; ++c) {
        std::fill(fdl[c].begin(), fdl[c].end(), std::complex<double> {});
        std::fill(inBuf[c].begin(), inBuf[c].end(), 0.0); std::fill(prevIn[c].begin(), prevIn[c].end(), 0.0); std::fill(outBuf[c].begin(), outBuf[c].end(), 0.0);
    }
    fdlPos = ioPos = 0;
}

bool LinearPhaseFir::design() {
    if (!provide) return false;
    MagnitudeFn mag;
    if (!provide(mag) || !mag) return false;
    const int s = ex.acquireFreeSlot(); if (s < 0) return false;
    const int N = 2 * L;
    for (int k = 0; k <= N / 2; ++k) { const double m = mag(k * fs / N); designBuf[size_t(k)] = m; if (k > 0 && k < N / 2) designBuf[size_t(N - k)] = m; }
    fftBig->inverse(designBuf.data());
    const double i0 = besselI0(beta);
    for (int n = 0; n < L; ++n) {
        const int m = n - L / 2; const double r = double(m) / (L / 2);
        kernel[size_t(n)] = designBuf[size_t((m + N) % N)].real() * besselI0(beta * std::sqrt(std::max(0.0, 1 - r * r))) / i0;
    }
    std::vector<std::complex<double>> part(size_t(2 * P));
    for (int p = 0; p < K; ++p) {
        std::fill(part.begin(), part.end(), std::complex<double> {});
        for (int i = 0; i < P; ++i) part[size_t(i)] = kernel[size_t(p * P + i)];
        fftP->forward(part.data());
        std::copy(part.begin(), part.end(), slot[s].begin() + p * 2 * P);
    }
    ex.publish(s);
    return true;
}

void LinearPhaseFir::adopt() noexcept {
    const int l = ex.getLatest();
    if (l < 0 || l == cur || from >= 0) return;
    from = cur; cur = l; fadePos = 0; ex.setInUse(cur, from);
}

void LinearPhaseFir::processBlock(int nc) noexcept {
    const int N2 = 2 * P;
    fdlPos = (fdlPos == 0 ? K : fdlPos) - 1;
    for (int c = 0; c < nc; ++c) {
        auto* X = fdl[c].data() + size_t(fdlPos) * size_t(N2);
        for (int i = 0; i < P; ++i) { X[i] = prevIn[c][size_t(i)]; X[i + P] = inBuf[c][size_t(i)]; }
        fftP->forward(X);
        std::copy(inBuf[c].begin(), inBuf[c].end(), prevIn[c].begin());
    }
    auto acc = [&](int s, std::vector<std::complex<double>>* a) {
        for (int c = 0; c < nc; ++c) {
            std::fill(a[c].begin(), a[c].end(), std::complex<double> {});
            for (int p = 0; p < K; ++p) {
                const auto* X = fdl[c].data() + size_t((fdlPos + p) % K) * size_t(N2); const auto* H = slot[s].data() + size_t(p) * size_t(N2);
                for (int i = 0; i < N2; ++i) a[c][size_t(i)] += X[i] * H[i];
            }
            fftP->inverse(a[c].data());
        }
    };
    acc(cur, accA); if (from >= 0) acc(from, accB);
    for (int c = 0; c < nc; ++c)
        for (int i = 0; i < P; ++i) {
            double y = accA[c][size_t(P + i)].real();
            if (from >= 0) { const double t = (fadePos + double(i + 1) / P) / fadeBlocks; y = accB[c][size_t(P + i)].real() + t * (y - accB[c][size_t(P + i)].real()); }
            outBuf[c][size_t(i)] = y;
        }
    if (from >= 0 && ++fadePos >= fadeBlocks) { from = -1; ex.setInUse(cur, -1); }
}

void LinearPhaseFir::process(double* const* ch, int numCh, int n) noexcept {
    const int nc = std::min(numCh, nch);
    adopt();
    for (int j = 0; j < n; ++j) {
        for (int c = 0; c < nc; ++c) { inBuf[c][size_t(ioPos)] = ch[c][j]; ch[c][j] = outBuf[c][size_t(ioPos)]; }
        if (++ioPos == P) {
            ioPos = 0;
            processBlock(nc);
            adopt();
        }
    }
}
} // namespace fix
