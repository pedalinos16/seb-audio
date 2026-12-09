#pragma once
// Synthetic speech-like material with known structure for the Align unit tests (no external audio needed):
// words made of syllables = noise-burst consonant + harmonic vowel with formant envelope; pauses between words.
#include "AlignCore.h"
#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace aligntest {
constexpr double kFs = 48000;

struct Speech { std::vector<float> x; std::vector<double> onsetsSec; std::vector<std::pair<double, double>> pauses; };

// Same seed -> same text (structure); pitchMul / timbre / durJitter vary the "performance".
inline Speech makeSpeech(unsigned seed, double seconds, double pitchMul = 1.0, double level = 0.3, unsigned voiceSeed = 0,
                         double durJitter = 0.0) {
    std::mt19937 rs(seed), rv(voiceSeed ? voiceSeed : seed + 1000), rj(seed + 77);
    std::uniform_real_distribution<double> U(0, 1);
    static const double formants[6][3] = { { 730, 1090, 2440 }, { 270, 2290, 3010 }, { 530, 1840, 2480 },
                                           { 570, 840, 2410 }, { 300, 870, 2240 }, { 660, 1720, 2410 } };
    const double voiceF0 = (110 + 100 * U(rv)) * pitchMul, formShift = 0.92 + 0.16 * U(rv);
    Speech s; s.x.assign(size_t(seconds * kFs), 0.0f);
    std::normal_distribution<double> N(0, 1);
    double t = 0.25;
    while (t < seconds - 0.8) {
        const int syll = 1 + int(U(rs) * 3);
        for (int k = 0; k < syll && t < seconds - 0.6; ++k) {
            const double j = 1 + durJitter * (2 * U(rj) - 1);
            const double cDur = (0.02 + 0.04 * U(rs)) * j, vDur = (0.09 + 0.18 * U(rs)) * j;
            const int vowel = int(U(rs) * 6) % 6;
            const double cLo = 1500 + 3000 * U(rs), glide = 0.9 + 0.2 * U(rs), amp = 0.6 + 0.4 * U(rs);
            s.onsetsSec.push_back(t);
            // consonant: band-limited noise burst (one-pole high pass)
            const size_t c0 = size_t(t * kFs), c1 = size_t((t + cDur) * kFs);
            double hp = 0, prev = 0; const double a = std::exp(-2 * M_PI * cLo / kFs);
            for (size_t i = c0; i < c1 && i < s.x.size(); ++i) {
                const double nse = N(rs); hp = a * (hp + nse - prev); prev = nse;
                const double env = std::sin(M_PI * double(i - c0) / double(c1 - c0));
                s.x[i] += float(0.5 * level * amp * env * hp);
            }
            // vowel: harmonics with formant envelope
            const size_t v0 = c1, v1 = size_t((t + cDur + vDur) * kFs);
            double ph = 0;
            for (size_t i = v0; i < v1 && i < s.x.size(); ++i) {
                const double u = double(i - v0) / double(v1 - v0);
                const double f0 = voiceF0 * (1 + (glide - 1) * u);
                ph += 2 * M_PI * f0 / kFs;
                const double env = std::min({ 1.0, double(i - v0) / (0.008 * kFs), double(v1 - i) / (0.03 * kFs) });
                double y = 0;
                for (int h = 1; f0 * h < 7000; ++h) {
                    double g = 0;
                    for (int q = 0; q < 3; ++q) { const double F = formants[vowel][q] * formShift, bw = 80 + 40 * q;
                        g += (1.0 / (q + 1)) / (1 + std::pow((f0 * h - F) / bw, 2)); }
                    y += g * std::sin(h * ph) / std::sqrt(double(h));
                }
                s.x[i] += float(level * amp * env * 0.5 * y);
            }
            t += cDur + vDur + 0.01;
        }
        const double pause = U(rs) < 0.3 ? 0.25 + 0.3 * U(rs) : 0.03 + 0.08 * U(rs);
        if (pause > 0.2) s.pauses.push_back({ t, t + pause });
        t += pause;
    }
    // low noise floor (-60 dB)
    std::mt19937 rn(seed + 5);
    for (auto& v : s.x) v += float(0.001 * N(rn));
    return s;
}

// Synthetic singing: notes (A3..A4) with glides, vibrato and a consonant burst at each note start; formant-shaped
// harmonics. truthCents: f0 per 5 ms frame (kUnvoiced in gaps). noteOffsetCents: per-note detuning (random +-detune).
struct Singing { std::vector<float> x; std::vector<float> truthCents; };
inline Singing makeSinging(unsigned seed, double seconds, double detune = 0, double vibCents = 0, double vibHz = 5.5,
                           unsigned detuneSeed = 0, double formShift = 1.0, double level = 0.3) {
    std::mt19937 rs(seed), rd(detuneSeed ? detuneSeed : seed + 300);
    std::uniform_real_distribution<double> U(0, 1);
    Singing s; s.x.assign(size_t(seconds * kFs), 0.0f);
    const size_t frames = size_t(seconds / 0.005) + 1;
    s.truthCents.assign(frames, align::kUnvoiced);
    std::normal_distribution<double> N(0, 1);
    static const double formants[3][3] = { { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 300, 870, 2240 } };
    double t = 0.2, ph = 0, prevC = -1;
    while (t < seconds - 0.8) {
        const double dur = 0.3 + 0.3 * U(rs);
        const double note = 5700 + 100 * std::floor(U(rs) * 13);
        const double off = detune * (2 * U(rd) - 1);
        const int vowel = int(U(rs) * 3) % 3;
        // consonant burst 30 ms
        const size_t c0 = size_t(t * kFs), c1 = size_t((t + 0.03) * kFs);
        double hp = 0, prev = 0;
        for (size_t i = c0; i < c1; ++i) { const double nz = N(rs); hp = 0.6 * (hp + nz - prev); prev = nz;
            s.x[i] += float(0.4 * level * std::sin(M_PI * double(i - c0) / double(c1 - c0)) * hp); }
        const size_t v0 = c1, v1 = size_t((t + 0.03 + dur) * kFs);
        const double target = note + off, startC = prevC < 0 ? target : prevC;
        for (size_t i = v0; i < v1; ++i) {
            const double u = double(i - v0) / kFs;
            const double glide = std::min(1.0, u / 0.04);
            const double c = startC + (target - startC) * glide + vibCents * std::sin(2 * M_PI * vibHz * u) * std::min(1.0, u / 0.1);
            const double f0 = 440.0 * std::pow(2.0, (c - 6900) / 1200);
            ph += 2 * M_PI * f0 / kFs;
            const double env = std::min({ 1.0, double(i - v0) / (0.01 * kFs), double(v1 - i) / (0.02 * kFs) });
            double y = 0;
            for (int h = 1; f0 * h < 8000; ++h) {
                double g = 0;
                for (int q = 0; q < 3; ++q) { const double F = formants[vowel][q] * formShift, bw = 90 + 50 * q;
                    g += (1.0 / (q + 1)) / (1 + std::pow((f0 * h - F) / bw, 2)); }
                y += (g + 0.02) * std::sin(h * ph) / h;
            }
            s.x[i] += float(level * env * y);
            const size_t fr = size_t(double(i) / kFs / 0.005 + 0.5);
            if ((i - v0) % 240 == 0 && fr < frames && u > 0.02 && double(v1 - i) / kFs > 0.03) s.truthCents[fr] = float(c);
        }
        prevC = target;
        t += 0.03 + dur + 0.05;
    }
    std::mt19937 rn(seed + 9);
    for (auto& v : s.x) v += float(0.0005 * N(rn));
    return s;
}

// Smooth random offset curve (ms) in [-amp, amp], one value per ms, correlation length ~corrSec.
inline std::vector<double> randomOffsetMs(unsigned seed, double seconds, double amp, double corrSec = 0.6) {
    std::mt19937 r(seed); std::uniform_real_distribution<double> U(-1, 1);
    const int n = int(seconds * 1000) + 1, step = int(corrSec * 1000);
    std::vector<double> knots; for (int i = 0; i <= n / step + 2; ++i) knots.push_back(amp * U(r));
    std::vector<double> o(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {   // cosine interpolation between knots
        const int k = i / step; const double f = double(i % step) / step, w = 0.5 - 0.5 * std::cos(M_PI * f);
        o[size_t(i)] = (1 - w) * knots[size_t(k)] + w * knots[size_t(k) + 1];
    }
    return o;
}

// Ground truth G: guide time t -> dub time t + off(t). Builds a map "dub time -> guide time" (inverse of G) to render the
// dub from the guide material.
inline align::WarpMap inverseMap(const std::vector<double>& offMs, double hopSec) {
    const int n = int(offMs.size());
    std::vector<double> gt(static_cast<size_t>(n)), dt(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) { gt[size_t(i)] = i * 0.001; dt[size_t(i)] = i * 0.001 + offMs[size_t(i)] * 0.001; }
    align::WarpMap m; m.hopSec = hopSec;
    const int frames = int(dt.back() / hopSec);
    size_t k = 0;
    for (int f = 0; f < frames; ++f) {
        const double u = f * hopSec;
        while (k + 2 < dt.size() && dt[k + 1] < u) ++k;
        const double w = std::clamp((u - dt[k]) / (dt[k + 1] - dt[k]), -10.0, 10.0);
        m.dubFrame.push_back((gt[k] + w * (gt[k + 1] - gt[k])) / hopSec);
    }
    return m;
}

inline align::Audio mono(const std::vector<float>& x) { align::Audio a; a.rate = kFs; a.ch.push_back(x); return a; }

inline double median(std::vector<double> v) { std::sort(v.begin(), v.end()); return v.empty() ? 0 : v[v.size() / 2]; }
inline double pct(std::vector<double> v, double q) { std::sort(v.begin(), v.end()); return v.empty() ? 0 : v[size_t(q * double(v.size() - 1))]; }
}
