// Pitch correction by TD-PSOLA (pitch-synchronous overlap-add), applied to the time-aligned dub.
//   Analysis marks: one per glottal period in voiced frames, placed on the maximum of a low-passed copy of the signal
//   (consistent position inside each period), unvoiced: every 5 ms.
//   Synthesis: marks spaced by period / beta (beta = 2^(cents / 1200)); for each synthesis mark the analysis mark nearest
//   in time contributes a two-period Hann grain. Output normalised by the summed windows.
//   Formants are kept by construction (each grain keeps its spectral envelope). Only voiced runs with a non-zero
//   correction are processed; everything else is copied unchanged and the transitions are cross-faded (10 ms).
#include "AlignCore.h"
#include "AlignTuning.h"
#include <algorithm>
#include <cmath>

namespace align {
using namespace tune;

Audio psolaPitch(const Audio& x, const std::vector<float>& f0Cents, const std::vector<float>& corrCents, double hopSec,
                 const Progress& progress) {
    Audio out = x;
    const double fs = x.rate;
    const size_t n = x.frames();
    const int frames = int(std::min(f0Cents.size(), corrCents.size()));
    if (n == 0 || frames == 0) return out;
    auto frameAt = [&](double sample) { return std::clamp(int(sample / fs / hopSec + 0.5), 0, frames - 1); };
    auto voicedAt = [&](double s) { return f0Cents[size_t(frameAt(s))] != kUnvoiced; };
    auto periodAt = [&](double s) {
        const float c = f0Cents[size_t(frameAt(s))];
        return c == kUnvoiced ? fs * 0.005 : fs / centsToHz(c);
    };
    auto betaAt = [&](double s) {
        const int f = frameAt(s);
        return f0Cents[size_t(f)] == kUnvoiced ? 1.0 : std::pow(2.0, corrCents[size_t(f)] / 1200.0);
    };
    // processed region mask (per frame): voiced runs that contain a correction
    std::vector<uint8_t> act(static_cast<size_t>(frames), 0);
    for (int i = 0; i < frames;) {
        if (f0Cents[size_t(i)] == kUnvoiced) { ++i; continue; }
        int j = i; bool any = false;
        while (j < frames && f0Cents[size_t(j)] != kUnvoiced) { any |= std::fabs(corrCents[size_t(j)]) > 0.5f; ++j; }
        if (any) std::fill(act.begin() + i, act.begin() + j, uint8_t(1));
        i = j;
    }
    if (std::none_of(act.begin(), act.end(), [](uint8_t v) { return v != 0; })) return out;

    // low-passed mono copy for the analysis marks (one-pole, ~800 Hz)
    const auto mono = x.mono();
    std::vector<float> lp(n);
    { const double a = std::exp(-2.0 * M_PI * 800.0 / fs); double y = 0, y2 = 0;
      for (size_t i = 0; i < n; ++i) { y = (1 - a) * mono[i] + a * y; y2 = (1 - a) * y + a * y2; lp[i] = float(y2); } }

    // analysis marks
    std::vector<double> am;
    double t = 0;
    while (t < double(n)) {
        const double P = periodAt(t);
        if (voicedAt(t)) {
            // maximum of the low-passed signal within +-P/2 around the expected position (first mark: within one period)
            const double win = am.empty() || !voicedAt(am.back()) ? 0.5 : 0.25;   // first mark of a run: whole period
            const long a = std::max(0L, long(t - win * P)), b = std::min(long(n) - 1, long(t + win * P));
            long best = long(t);
            for (long k = a; k <= b; ++k) if (lp[size_t(k)] > lp[size_t(best)]) best = k;
            if (!am.empty() && double(best) <= am.back() + 0.5 * P) best = long(am.back() + P);
            am.push_back(double(best));
            t = double(best) + P;
        } else {
            am.push_back(t);
            t += P;
        }
    }
    if (am.size() < 2) return out;

    // synthesis
    const int nch = x.channels();
    std::vector<std::vector<double>> acc(size_t(nch), std::vector<double>(n, 0.0));
    std::vector<double> wsum(n, 0.0);
    double ts = am.front();
    size_t k = 0;
    long iter = 0;
    while (ts < double(n)) {
        if (progress && (++iter & 4095) == 0 && !progress(ts / double(n))) throw Cancelled();
        while (k + 1 < am.size() && std::fabs(am[k + 1] - ts) <= std::fabs(am[k] - ts)) ++k;
        const double P = periodAt(am[k]);
        const long L = std::max(4L, long(P));
        const long c = long(am[k]), d = long(std::lround(ts));
        for (long q = -L; q <= L; ++q) {
            const long src = c + q, dst = d + q;
            if (src < 0 || src >= long(n) || dst < 0 || dst >= long(n)) continue;
            const double w = 0.5 + 0.5 * std::cos(M_PI * double(q) / double(L));
            for (int ch = 0; ch < nch; ++ch) acc[size_t(ch)][size_t(dst)] += w * x.ch[size_t(ch)][size_t(src)];
            wsum[size_t(dst)] += w;
        }
        // spacing = the real local period (distance of the analysis marks) / beta: the shift is relative to the actual
        // period, independent of pitch-tracking errors
        double Pk = periodAt(ts);
        if (voicedAt(am[k]) && k + 1 < am.size() && voicedAt(am[k + 1])) Pk = am[k + 1] - am[k];
        else if (voicedAt(am[k]) && k > 0 && voicedAt(am[k - 1])) Pk = am[k] - am[k - 1];
        ts += Pk / betaAt(ts);
    }
    // cross-fade between unprocessed and processed audio along the activity mask
    std::vector<float> mix(n, 0.0f);
    for (size_t i = 0; i < n; ++i) mix[i] = act[size_t(frameAt(double(i)))] ? 1.0f : 0.0f;
    { const int r = int(0.010 * fs); std::vector<float> m2(n); double s = 0; std::vector<double> cs(n + 1, 0.0);
      for (size_t i = 0; i < n; ++i) cs[i + 1] = cs[i] + mix[i];
      for (size_t i = 0; i < n; ++i) { const long a = std::max(0L, long(i) - r), b = std::min(long(n), long(i) + r + 1);
          m2[i] = float((cs[size_t(b)] - cs[size_t(a)]) / double(b - a)); }
      mix.swap(m2); (void) s; }
    for (int ch = 0; ch < nch; ++ch)
        for (size_t i = 0; i < n; ++i) {
            if (mix[i] <= 0.0f) continue;
            const double y = wsum[i] > 1e-3 ? acc[size_t(ch)][i] / wsum[i] : x.ch[size_t(ch)][i];
            out.ch[size_t(ch)][i] = float((1 - mix[i]) * x.ch[size_t(ch)][i] + mix[i] * y);
        }
    return out;
}
} // namespace align
