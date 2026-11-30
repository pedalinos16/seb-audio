#include "SibilanceDetector.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace ess {
namespace {
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
}

void SibilanceDetector::prepare(double sampleRate) {
    fs = sampleRate;
    frame = int(std::lround(0.020 * fs)); shortFrame = frame / 2;
    hop = std::max(1, int(std::lround(0.0025 * fs)));
    nfft = 1; int order = 0; while (nfft < 2 * frame) { nfft <<= 1; ++order; }
    fft = std::make_unique<peq::FFT>(order);
    spec.assign(size_t(nfft), {});
    learnAcc.assign(size_t(nfft / 2 + 1), 0.0);
    ring.assign(size_t(frame), 0.0);
    win.assign(size_t(frame), 0.0);
    for (int i = 0; i < frame; ++i) win[size_t(i)] = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * (i + 0.5) / frame);
    // autocorrelation of the window (for normalising the windowed autocorrelation)
    winAc.assign(size_t(frame), 0.0);
    for (int l = 0; l < frame; ++l) { double s = 0; for (int i = 0; i + l < frame; ++i) s += win[size_t(i)] * win[size_t(i + l)]; winAc[size_t(l)] = s; }
    delay = hop + shortFrame / 2 + hop; // ~ centre of the short analysis frame + one hop
    attC = 1.0 - std::exp(-1.0 / (0.002 * fs / hop));
    relC = 1.0 - std::exp(-1.0 / (0.008 * fs / hop));
    reset();
}

void SibilanceDetector::reset() noexcept {
    std::fill(ring.begin(), ring.end(), 0.0); pos = 0; hopCount = 0; raw = smooth = 0; last = {};
}

double SibilanceDetector::push(double x) noexcept {
    ring[size_t(pos)] = x; pos = pos + 1 == frame ? 0 : pos + 1;
    if (++hopCount >= hop) { hopCount = 0; analyse(); }
    return smooth;
}

void SibilanceDetector::analyse() noexcept {
    // unroll the ring (oldest first), window, zero-pad
    double energy = 0; int zc = 0; double prev = 0;
    for (int i = 0; i < frame; ++i) {
        const double v = ring[size_t((pos + i) % frame)];
        spec[size_t(i)] = v * win[size_t(i)];
        energy += v * v;
        if (i >= frame - shortFrame) { if ((v >= 0) != (prev >= 0)) ++zc; }
        prev = v;
    }
    for (int i = frame; i < nfft; ++i) spec[size_t(i)] = 0.0;
    if (energy < 1e-12) { raw = 0; smooth += relC * (0 - smooth); last = {}; return; }
    fft->forward(spec.data());

    const double binHz = fs / nfft;
    const int lo = std::clamp(int(bandLo / binHz), 1, nfft / 2), hi = std::clamp(int(std::min(bandHi, 0.48 * fs) / binHz), lo + 1, nfft / 2);
    const int lfHi = std::clamp(int(3000.0 / binHz), 1, nfft / 2);
    double eBand = 0, eLf = 0;
    for (int k = 1; k <= nfft / 2; ++k) {
        const double p = std::norm(spec[size_t(k)]);
        if (k <= lfHi) eLf += p;
        if (k >= lo && k <= hi) eBand += p;
    }
    // energy-weighted flatness of ~1 kHz sub-bands inside the detection band: empty regions get no weight,
    // harmonic line spectra (deep dips between partials) score low, noise scores ~0.5
    const int sub = std::max(8, int(1000.0 / binHz));
    double flatW = 0, wSum = 0;
    for (int k0 = lo; k0 + sub / 2 <= hi; k0 += sub) {
        const int k1 = std::min(hi, k0 + sub - 1), m = k1 - k0 + 1;
        double e = 0; for (int k = k0; k <= k1; ++k) e += std::norm(spec[size_t(k)]);
        if (e <= 0) continue;
        const double floorP = 1e-4 * e / m;
        double lg = 0; for (int k = k0; k <= k1; ++k) lg += std::log(std::norm(spec[size_t(k)]) + floorP);
        flatW += e * (std::exp(lg / m) / (e / m)); wSum += e;
    }
    const double flat = wSum > 0 ? flatW / wSum : 0.0;
    if (learning && smooth > 0.6) { for (int k = 0; k <= nfft / 2; ++k) learnAcc[size_t(k)] += std::norm(spec[size_t(k)]); ++learnFrames; }
    {   // spectral centroid 2..16 kHz (classifies S vs. SH)
        const int c0 = std::max(1, int(2000.0 / binHz)), c1 = std::min(nfft / 2, int(std::min(16000.0, 0.48 * fs) / binHz));
        double num = 0, den = 0; for (int k = c0; k <= c1; ++k) { const double p = std::norm(spec[size_t(k)]); num += p * k * binHz; den += p; }
        if (den > 0) centroid += 0.5 * (num / den - centroid);
    }
    const double ratioDb = 10 * std::log10((eBand + 1e-30) / (eLf + 1e-30));

    // autocorrelation via |X|^2 -> IFFT (windowed, normalised by the window autocorrelation)
    for (int k = 0; k < nfft; ++k) spec[size_t(k)] = std::norm(spec[size_t(k)]);
    fft->inverse(spec.data());
    const double r0 = spec[0].real() / winAc[0];
    double best = 0;
    const int l0 = int(0.002 * fs), l1 = std::min(frame / 2, int(0.0125 * fs));
    for (int l = l0; l <= l1; ++l) best = std::max(best, (spec[size_t(l)].real() / winAc[size_t(l)]) / (r0 + 1e-30));

    const double zcr = double(zc) / shortFrame;            // crossings per sample (0..1)
    const double f1 = clamp01((ratioDb + 10.0) / 15.0);     // -10 dB .. +5 dB
    const double f2 = clamp01((flat - 0.15) / 0.30);        // tonal ~0.0x, noise ~0.5
    const double f3 = clamp01((zcr - 0.10) / 0.20);
    const double f4 = 1.0 - clamp01((best - 0.25) / 0.45);  // periodic (voiced) -> 0
    raw = clamp01(std::sqrt(f2 * f4) * (0.5 + 0.25 * f1 + 0.25 * f3));
    smooth += (raw > smooth ? attC : relC) * (raw - smooth);
    last = { ratioDb, flat, zcr, best, raw };
}
} // namespace ess
