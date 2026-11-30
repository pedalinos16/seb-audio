#include "Analysis.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace compare {
double lineBandFreq(int b) { return 20.0 * std::pow(2.0, b / 6.0); }
double punchBandFreq(int b) { return 31.25 * std::pow(2.0, b); }

void Analyzer::prepare(double sampleRate) {
    fs = sampleRate;
    int o = 12; while ((1 << o) < int(4096 * fs / 48000.0 + 0.5)) ++o;   // ~85 ms frames at any rate
    N = 1 << o; hop = N / 2; blockLen = int(std::lround(0.1 * fs));
    fft = std::make_unique<peq::FFT>(o);
    ringL.assign(size_t(N), 0.0f); ringR.assign(size_t(N), 0.0f); window.resize(size_t(N)); work.resize(size_t(N));
    for (int i = 0; i < N; ++i) window[size_t(i)] = float(0.5 - 0.5 * std::cos(2 * std::numbers::pi * (i + 0.5) / N));
    binBand.assign(size_t(N / 2 + 1), -1);
    for (int k = 1; k <= N / 2; ++k) {
        const double f = double(k) * fs / N;
        const int b = int(std::floor(6.0 * std::log2(f / 20.0) + 0.5));
        if (b >= 0 && b < kLineBands) binBand[size_t(k)] = b;
    }
    for (int b = 0; b < kPunchBands; ++b) {
        bp[size_t(b)].g = std::tan(std::numbers::pi * std::min(punchBandFreq(b), 0.45 * fs) / fs); bp[size_t(b)].k = 1.0 / 1.41;
        subLen[size_t(b)] = std::max(int(0.01 * fs), int(2.0 * fs / punchBandFreq(b)));   // >= 10 ms and >= 2 periods
    }
    reset();
}
void Analyzer::reset() {
    std::fill(ringL.begin(), ringL.end(), 0.0f); std::fill(ringR.begin(), ringR.end(), 0.0f);
    ringPos = 0; sinceHop = 0; acc = {}; accFrames = 0; blockPos = 0; pk.fill(0); en.fill(0); subEn.fill(0); subPos.fill(0); histPos = 0; for (auto& h : histPk) h.fill(0); for (auto& h : histEn) h.fill(0);
    for (auto& b : bp) { b.s1[0] = b.s1[1] = b.s2[0] = b.s2[1] = 0; }
}
void Analyzer::stft() {
    for (int ch = 0; ch < 2; ++ch) {
        for (int i = 0; i < N; ++i) {
            const size_t r = size_t((ringPos + i) % N);
            const double v = ch == 0 ? 0.5 * (double(ringL[r]) + double(ringR[r])) : 0.5 * (double(ringL[r]) - double(ringR[r]));
            work[size_t(i)] = v * double(window[size_t(i)]);
        }
        fft->forward(work.data());
        auto& dst = ch == 0 ? acc.mid : acc.side;
        for (int k = 1; k <= N / 2; ++k) if (const int b = binBand[size_t(k)]; b >= 0) dst[size_t(b)] += float(std::norm(work[size_t(k)]));
    }
    ++accFrames;
}
void Analyzer::push(const float* L, const float* R, int n, std::vector<AnalysisFrame>& out) {
    for (int i = 0; i < n; ++i) {
        ringL[size_t(ringPos)] = L[i]; ringR[size_t(ringPos)] = R[i]; ringPos = (ringPos + 1) % N;
        if (++sinceHop >= hop) { sinceHop = 0; stft(); }
        const double m = 0.5 * (double(L[i]) + double(R[i]));
        for (int b = 0; b < kPunchBands; ++b) {   // band-pass (two TPT sections)
            auto& f = bp[size_t(b)]; double x = m;
            for (int s = 0; s < 2; ++s) {
                const double a1 = 1.0 / (1.0 + f.g * (f.g + f.k)), a2 = f.g * a1, a3 = f.g * a2;
                const double v3 = x - f.s2[s], v1 = a1 * f.s1[s] + a2 * v3, v2 = f.s2[s] + a2 * f.s1[s] + a3 * v3;
                f.s1[s] = 2 * v1 - f.s1[s]; f.s2[s] = 2 * v2 - f.s2[s]; x = f.k * v1;
            }
            en[size_t(b)] += x * x; subEn[size_t(b)] += x * x;
            if (++subPos[size_t(b)] >= subLen[size_t(b)]) { pk[size_t(b)] = std::max(pk[size_t(b)], subEn[size_t(b)] / subLen[size_t(b)]); subEn[size_t(b)] = 0; subPos[size_t(b)] = 0; }
        }
        if (++blockPos >= blockLen) {
            AnalysisFrame f = acc;
            if (accFrames > 1) for (int b = 0; b < kLineBands; ++b) { f.mid[size_t(b)] /= float(accFrames); f.side[size_t(b)] /= float(accFrames); }
            for (int b = 0; b < kPunchBands; ++b) {
                histPk[size_t(b)][size_t(histPos)] = pk[size_t(b)]; histEn[size_t(b)][size_t(histPos)] = en[size_t(b)] / blockLen;
                double mx = 0, me = 0; for (int k = 0; k < 4; ++k) { mx = std::max(mx, histPk[size_t(b)][size_t(k)]); me += 0.25 * histEn[size_t(b)][size_t(k)]; }
                f.rms[size_t(b)] = float(std::sqrt(en[size_t(b)] / blockLen));
                f.crest[size_t(b)] = me > 1e-14 && mx > 0 ? float(10.0 * std::log10(mx / me)) : 0.0f;
            }
            histPos = (histPos + 1) % 4;
            out.push_back(f);
            acc = {}; accFrames = 0; blockPos = 0; pk.fill(0); en.fill(0);
        }
    }
}

void SummaryAccum::add(const AnalysisFrame& f) {
    for (int b = 0; b < kLineBands; ++b) { mid[size_t(b)] += f.mid[size_t(b)]; side[size_t(b)] += f.side[size_t(b)]; }
    for (int b = 0; b < kPunchBands; ++b) {
        rmsMax[size_t(b)] = std::max(rmsMax[size_t(b)], double(f.rms[size_t(b)]));
        if (f.rms[size_t(b)] > 0.03 * rmsMax[size_t(b)] && f.rms[size_t(b)] > 1e-6) { crestSum[size_t(b)] += f.crest[size_t(b)]; crestCount[size_t(b)] += 1; }
    }
    ++frames;
}
Summary SummaryAccum::get() const {
    Summary s; s.frames = frames;
    double tot = 0; for (int b = 0; b < kLineBands; ++b) tot += mid[size_t(b)] + side[size_t(b)];
    for (int b = 0; b < kLineBands; ++b) {
        const double e = mid[size_t(b)] + side[size_t(b)];
        s.rel[size_t(b)] = tot > 0 && e > 0 ? 10.0 * std::log10(e / tot) : -120.0;
        s.width[size_t(b)] = e > 0 ? side[size_t(b)] / e : 0.0;
    }
    for (int b = 0; b < kPunchBands; ++b) { s.crestValid[size_t(b)] = crestCount[size_t(b)] > 0; s.crest[size_t(b)] = s.crestValid[size_t(b)] ? crestSum[size_t(b)] / crestCount[size_t(b)] : 0.0; }
    return s;
}
Summary summarize(const AnalysisFrame* f, int n) {
    SummaryAccum a;
    // two passes so the "valid" threshold uses the band maximum of the whole range
    for (int i = 0; i < n; ++i) for (int b = 0; b < kPunchBands; ++b) a.rmsMax[size_t(b)] = std::max(a.rmsMax[size_t(b)], double(f[i].rms[size_t(b)]));
    for (int i = 0; i < n; ++i) a.add(f[i]);
    return a.get();
}
std::array<double, kLineBands> levelLine(const Summary& o, const Summary& r) {
    std::array<double, kLineBands> d{}, s{};
    for (int b = 0; b < kLineBands; ++b) d[size_t(b)] = (o.rel[size_t(b)] <= -119 || r.rel[size_t(b)] <= -119) ? 0.0 : r.rel[size_t(b)] - o.rel[size_t(b)];
    for (int b = 0; b < kLineBands; ++b) {   // 1/3-octave smoothing (+-1 band of 1/6 octave)
        double a = 0, w = 0; for (int k = -1; k <= 1; ++k) { const int j = b + k; if (j < 0 || j >= kLineBands) continue; const double wk = k == 0 ? 2.0 : 1.0; a += wk * d[size_t(j)]; w += wk; }
        s[size_t(b)] = std::clamp(a / w, -24.0, 24.0);
    }
    return s;
}
std::array<double, kPunchBands> punchDiff(const Summary& o, const Summary& r) {
    std::array<double, kPunchBands> d{};
    for (int b = 0; b < kPunchBands; ++b) d[size_t(b)] = (o.crestValid[size_t(b)] && r.crestValid[size_t(b)]) ? o.crest[size_t(b)] - r.crest[size_t(b)] : 0.0;
    return d;
}
}
