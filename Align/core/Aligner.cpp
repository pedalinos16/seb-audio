#include "AlignCore.h"
#include "AlignTuning.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <cmath>

namespace align {
using namespace tune;

void Aligner::setGuide(const Audio& guide, const Progress& progress) {
    if (guide.frames() == 0) throw std::runtime_error("guide is empty");
    const auto mono = guide.mono();
    // features and pitch in parallel (pitch frames = feature frames: same hop and length rule)
    const double hop = guide.rate * kHopMs / 1000.0;
    const int frames = std::max(1, int(std::ceil(double(mono.size()) / hop)));
    std::atomic<bool> stop { false };
    auto pitchJob = std::async(std::launch::async, [&] {
        return trackPitch(mono, guide.rate, frames, kHopMs / 1000.0, [&](double) { return !stop.load(); });
    });
    try { g = analyze(mono, guide.rate, progress); }
    catch (...) { stop = true; pitchJob.wait(); throw; }
    try { gp = pitchJob.get(); } catch (const Cancelled&) { throw; }
    gLevel = rmsContourDb(mono, guide.rate, g.n, g.hopSec());
    guideLen = guide.frames();
}

AlignResult Aligner::align(const Audio& dubIn, const AlignParams& p, const Progress& progress, bool render) const {
    if (guideLen == 0) throw std::runtime_error("no guide set");
    if (dubIn.frames() == 0) throw std::runtime_error("dub is empty");
    using clk = std::chrono::steady_clock;
    const auto t0 = clk::now();
    const Audio dub = std::fabs(dubIn.rate - g.rate) > 1e-6 ? resample(dubIn, g.rate) : dubIn;
    const auto dubMono = dub.mono();
    const Features d = analyze(dubMono, dub.rate, subProgress(progress, 0.0, 0.15));
    const double flex = std::clamp(p.flexibility / 100.0, 0.0, 1.0);
    const double pen = kStepPenaltyRigid * std::pow(kStepPenaltyLoose / kStepPenaltyRigid, flex);
    const int band = std::max(2, int(std::lround(p.maxShiftMs / kHopMs)));
    bool multi = p.scale == AlignParams::Scale::Multi;
    if (p.scale == AlignParams::Scale::Auto) multi = double(g.n) * (2.0 * band + 1) > kMultiscaleCells;
    const DtwResult dtw = dtwAlign(g, d, band, pen, multi, subProgress(progress, 0.15, render ? 0.45 : 1.0));
    AlignResult r;
    r.multiscale = dtw.multiscale;
    r.map = buildWarpMap(dtw.path, g, d, p);
    applyTransientProtection(r.map, g, std::clamp(p.transientProtect / 100.0, 0.0, 1.0));
    const double bandF = p.maxShiftMs / kHopMs;
    for (size_t i = 0; i < r.map.dubFrame.size(); ++i)
        r.map.dubFrame[i] = std::clamp(r.map.dubFrame[i], double(i) - bandF, double(i) + bandF);
    applyAnchors(r.map, p.anchors, p.maxShiftMs);
    const auto t1 = clk::now();
    r.analysisSec = std::chrono::duration<double>(t1 - t0).count();
    if (p.pitch != AlignParams::Pitch::Off) {
        const PitchTrack dp = trackPitch(dubMono, dub.rate, d.n, d.hopSec(), subProgress(progress, 0.45, 0.55));
        r.pitchCorr = pitchCorrection(gp, dp, r.map, p.pitch, std::clamp(p.pitchAmount / 100.0, 0.0, 1.0), &r.dubPitchMapped, p.pitchRangeCents);
    }
    if (render) {
        StretchOptions so; so.dubFeatures = &d; so.playedMs = &r.playedMs; so.playedHopSec = &r.playedHopSec; so.transientAmount = std::clamp(p.transientProtect / 100.0, 0.0, 1.0);
        r.aligned = renderAligned(dub, r.map, guideLen, so, subProgress(progress, 0.55, 0.85));
        // pitch: PSOLA on the time-aligned dub (its pitch = the dub pitch mapped onto the guide timeline)
        bool anyCorr = false; for (float c : r.pitchCorr) anyCorr |= std::fabs(c) > 0.5f;
        if (anyCorr) r.aligned = psolaPitch(r.aligned, r.dubPitchMapped, r.pitchCorr, r.map.hopSec, subProgress(progress, 0.85, 0.97));
        if (p.levelMatch > 0) {
            const auto adb = rmsContourDb(r.aligned.mono(), r.aligned.rate, g.n, g.hopSec());
            r.levelGain = levelMatchGain(gLevel, adb, std::clamp(p.levelMatch / 100.0, 0.0, 1.0));
            applyGainDb(r.aligned, r.levelGain, g.hopSec());
        }
        r.renderSec = std::chrono::duration<double>(clk::now() - t1).count();
    }
    if (progress) progress(1.0);
    return r;
}

Audio resample(const Audio& a, double newRate) {
    // windowed sinc (Blackman), kernel tabulated at kPhases sub-sample phases with linear interpolation between them
    Audio o; o.rate = newRate;
    const double ratio = newRate / a.rate;
    const size_t n = size_t(std::floor(double(a.frames()) * ratio));
    const double fc = std::min(1.0, ratio) * 0.95;   // cutoff relative to the input Nyquist
    const int taps = int(std::ceil(32 / std::min(1.0, ratio)));
    constexpr int kPhases = 256;
    const int span = 2 * taps;                       // kernel support in input samples
    std::vector<float> table(static_cast<size_t>(span * kPhases + 1));
    for (int q = 0; q <= span * kPhases; ++q) {
        const double d = double(q) / kPhases - taps;  // distance from the kernel centre
        const double wv = 0.42 + 0.5 * std::cos(M_PI * d / taps) + 0.08 * std::cos(2 * M_PI * d / taps);
        const double sv = std::fabs(d) < 1e-12 ? fc : std::sin(M_PI * fc * d) / (M_PI * d);
        table[size_t(q)] = float(sv * wv);
    }
    // kernels per phase (phase = fractional position of the output sample between input samples)
    std::vector<float> kern(static_cast<size_t>((kPhases + 1) * span));
    for (int ph = 0; ph <= kPhases; ++ph) {
        double ws = 0;
        for (int j = 0; j < span; ++j) {
            const long q = long(j) * kPhases + (kPhases - ph);   // distance (k - x) + taps with x = k0 + taps - 1 + ph / kPhases
            const float v = (q >= 0 && q < long(table.size())) ? table[size_t(q)] : 0.0f;
            kern[size_t(ph * span + j)] = v; ws += v;
        }
        if (ws != 0) for (int j = 0; j < span; ++j) kern[size_t(ph * span + j)] = float(kern[size_t(ph * span + j)] / ws);
    }
    o.ch.assign(a.ch.size(), std::vector<float>(n));
    const long len = long(a.frames());
    for (size_t t = 0; t < n; ++t) {
        const double x = double(t) / ratio;
        const long xi = long(std::floor(x));
        const double fp = (x - double(xi)) * kPhases;
        const int pi = std::min(kPhases - 1, int(fp)); const float pf = float(fp - pi);
        const float* k1 = &kern[size_t(pi * span)]; const float* k2 = k1 + span;
        const long k0 = xi - taps + 1;
        const bool inside = k0 >= 0 && k0 + span <= len;
        for (size_t c = 0; c < a.ch.size(); ++c) {
            const float* src = a.ch[c].data();
            float acc = 0;
            if (inside) { const float* s0 = src + k0; for (int j = 0; j < span; ++j) acc += (k1[j] + pf * (k2[j] - k1[j])) * s0[j]; }
            else for (int j = 0; j < span; ++j) { const long k = k0 + j; if (k >= 0 && k < len) acc += (k1[j] + pf * (k2[j] - k1[j])) * src[k]; }
            o.ch[c][t] = acc;
        }
    }
    return o;
}

std::vector<float> warpSignal(const std::vector<float>& x, double rate, const WarpMap& m, size_t outFrames) {
    std::vector<float> y(outFrames, 0.0f);
    const long n = long(x.size());
    auto at = [&](long i) { return (i >= 0 && i < n) ? double(x[size_t(i)]) : 0.0; };
    for (size_t t = 0; t < outFrames; ++t) {
        const double s = m.dubSecAt(double(t) / rate) * rate;
        const long i = long(std::floor(s)); const double f = s - double(i);
        const double p0 = at(i - 1), p1 = at(i), p2 = at(i + 1), p3 = at(i + 2);
        y[t] = float(p1 + 0.5 * f * (p2 - p0 + f * (2 * p0 - 5 * p1 + 4 * p2 - p3 + f * (3 * (p1 - p2) + p3 - p0))));
    }
    return y;
}
} // namespace align
