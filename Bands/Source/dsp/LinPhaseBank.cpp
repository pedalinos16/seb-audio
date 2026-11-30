#include "LinPhaseBank.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace bands {
namespace { int log2i(int n) { int o = 0; while ((1 << o) < n) ++o; return o; } }

void LinPhaseBank::prepare(double sampleRate) {
    fs = sampleRate;
    L = 1 << log2i(int(std::ceil(fs * 0.0425)));          // 2048 @ 44.1/48 kHz, 4096 @ 88.2/96 kHz
    P = std::max(256, L / 4); K = (2 * L) / P; F = 4 * L;
    fft2P = std::make_unique<peq::FFT>(log2i(2 * P)); fftF = std::make_unique<peq::FFT>(log2i(F));
    fdl.assign(size_t(K * 2 * P), {}); inBuf.assign(size_t(P), {}); prevIn.assign(size_t(P), {});
    dryRing.assign(size_t(L + P + 1), {}); work.assign(size_t(2 * P), {}); acc.assign(size_t(2 * P), {}); acc2.assign(size_t(2 * P), {});
    designBuf.assign(size_t(F), {});
    window.resize(size_t(2 * L));
    for (int n = 0; n < 2 * L; ++n) {   // Blackman, symmetric around n = L
        const double x = std::numbers::pi * (n - L) / L;
        window[size_t(n)] = 0.42 + 0.5 * std::cos(x) + 0.08 * std::cos(2 * x);
    }
    for (auto& e : edges) { e.H[0].assign(size_t(K * 2 * P), {}); e.H[1].assign(size_t(K * 2 * P), {}); e.out.assign(size_t(P), {}); e.cur = -1; e.fadeFrom = -1; e.wantFc = 0; e.fc = 0; }
    reset();
}

void LinPhaseBank::reset() noexcept {
    std::fill(fdl.begin(), fdl.end(), cplx{}); std::fill(inBuf.begin(), inBuf.end(), cplx{}); std::fill(prevIn.begin(), prevIn.end(), cplx{});
    std::fill(dryRing.begin(), dryRing.end(), cplx{});
    for (auto& e : edges) std::fill(e.out.begin(), e.out.end(), cplx{});
    pos = 0; dryPos = 0; fdlHead = 0;
}

void LinPhaseBank::setEdge(int i, double fc, int slope) noexcept { auto& e = edges[size_t(i)]; e.wantFc = fc; e.wantSlope = slope; }

void LinPhaseBank::design(Edge& e, int buf) noexcept {
    // zero-phase magnitude on F bins -> IFFT -> centre at L, window, split into K partitions of P (zero-padded to 2P)
    for (int k = 0; k <= F / 2; ++k) {
        const double m = magnitude(double(k) * fs / F, e.wantFc, e.wantSlope);
        designBuf[size_t(k)] = m; if (k > 0 && k < F / 2) designBuf[size_t(F - k)] = m;
    }
    fftF->inverse(designBuf.data());
    auto& H = e.H[size_t(buf)];
    for (int k = 0; k < K; ++k) {
        for (int n = 0; n < P; ++n) {
            const int t = k * P + n;                       // tap index 0..2L-1, centre L
            work[size_t(n)] = designBuf[size_t(((t - L) % F + F) % F)].real() * window[size_t(t)];
        }
        std::fill(work.begin() + P, work.end(), cplx{});
        fft2P->forward(work.data());
        std::copy(work.begin(), work.end(), H.begin() + size_t(k * 2 * P));
    }
    e.fc = e.wantFc; e.slope = e.wantSlope;
}

void LinPhaseBank::block() noexcept {
    // input spectrum of [previous P, current P]
    for (int n = 0; n < P; ++n) { work[size_t(n)] = prevIn[size_t(n)]; work[size_t(P + n)] = inBuf[size_t(n)]; }
    std::copy(inBuf.begin(), inBuf.end(), prevIn.begin());
    fft2P->forward(work.data());
    fdlHead = (fdlHead + 1) % K;
    std::copy(work.begin(), work.end(), fdl.begin() + size_t(fdlHead * 2 * P));
    // (re)design at most one edge per block: first never-designed, else the first changed one
    int pick = -1;
    for (int i = 0; i < kMaxEdges && pick < 0; ++i) { const auto& e = edges[size_t(i)]; if (e.wantFc > 0 && e.cur < 0) pick = i; }
    for (int i = 0; i < kMaxEdges && pick < 0; ++i) {
        const auto& e = edges[size_t(i)];
        if (e.wantFc > 0 && e.fadeFrom < 0 && (std::abs(std::log(e.wantFc / e.fc)) > 1e-4 || e.wantSlope != e.slope)) pick = i;
    }
    for (auto& e : edges) e.fadeFrom = -1;
    if (pick >= 0) {
        auto& e = edges[size_t(pick)];
        const int nb = e.cur < 0 ? 0 : 1 - e.cur;
        design(e, nb);
        e.fadeFrom = e.cur; e.cur = nb;
    }
    auto convolve = [&](const std::vector<cplx>& H, std::vector<cplx>& out) {
        std::fill(out.begin(), out.end(), cplx{});
        for (int k = 0; k < K; ++k) {
            const cplx* X = fdl.data() + size_t(((fdlHead - k + K) % K) * 2 * P);
            const cplx* h = H.data() + size_t(k * 2 * P);
            for (int n = 0; n < 2 * P; ++n) out[size_t(n)] += X[n] * h[n];
        }
        fft2P->inverse(out.data());
    };
    for (auto& e : edges) {
        if (e.wantFc <= 0) { e.cur = -1; continue; }
        if (e.cur < 0) continue;
        convolve(e.H[size_t(e.cur)], acc);
        if (e.fadeFrom >= 0) {
            convolve(e.H[size_t(e.fadeFrom)], acc2);
            for (int n = 0; n < P; ++n) { const double t = (n + 1.0) / P; e.out[size_t(n)] = acc2[size_t(P + n)] + t * (acc[size_t(P + n)] - acc2[size_t(P + n)]); }
        } else for (int n = 0; n < P; ++n) e.out[size_t(n)] = acc[size_t(P + n)];
    }
}

void LinPhaseBank::tick(double l, double r, std::array<cplx, kMaxEdges>& y, cplx& dry) noexcept {
    // outputs of the previous block are emitted while the current block is collected (latency P on top of L)
    for (int i = 0; i < kMaxEdges; ++i) y[size_t(i)] = edges[size_t(i)].cur >= 0 ? edges[size_t(i)].out[size_t(pos)] : cplx{};
    const int len = int(dryRing.size());
    dryRing[size_t(dryPos)] = cplx(l, r);
    dry = dryRing[size_t((dryPos + 1) % len)];   // delayed by len - 1 = L + P
    dryPos = (dryPos + 1) % len;
    inBuf[size_t(pos)] = cplx(l, r);
    if (++pos == P) { pos = 0; block(); }
}
} // namespace bands
