// Voice activity detection on the frame levels of Features: adaptive threshold between the noise floor (10th percentile)
// and the loud level (95th percentile), hang time, gap bridging, minimum region length, soft voicing probability.
#include "AlignCore.h"
#include "AlignTuning.h"
#include <algorithm>
#include <cmath>

namespace align {
using namespace tune;

void detectVoice(Features& f) {
    const int n = f.n;
    f.voiced.assign(size_t(n), 0.0f);
    f.vadMask.assign(size_t(n), 0);
    if (n == 0) return;
    std::vector<float> s = f.levelDb;
    std::sort(s.begin(), s.end());
    const float noise = s[size_t(0.10 * (n - 1))], loud = s[size_t(0.95 * (n - 1))];
    if (loud < -100.0f) return;   // digital silence
    // threshold: above the noise floor by the margin, but never more than 20 dB below the loud level, and never
    // further below it than kVadBelowPeakDb (files without pauses have their "noise floor" inside the voice)
    const float thr = std::clamp(noise + float(kVadMarginDb), loud - float(kVadBelowPeakDb), loud - 20.0f);
    std::vector<uint8_t> raw(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) raw[size_t(i)] = f.levelDb[size_t(i)] > thr;
    // hang time
    const int hang = int(std::lround(kVadHangMs / kHopMs));
    int h = 0;
    for (int i = 0; i < n; ++i) {
        if (raw[size_t(i)]) h = hang;
        else if (h > 0) { --h; f.vadMask[size_t(i)] = 1; continue; }
        f.vadMask[size_t(i)] = raw[size_t(i)];
    }
    // bridge short gaps
    const int minGap = int(std::lround(kVadMinGapMs / kHopMs)), minReg = int(std::lround(kVadMinRegionMs / kHopMs));
    auto runs = [&](uint8_t val, auto&& fn) {
        int i = 0;
        while (i < n) {
            if (f.vadMask[size_t(i)] != val) { ++i; continue; }
            int j = i; while (j < n && f.vadMask[size_t(j)] == val) ++j;
            fn(i, j);
            i = j;
        }
    };
    runs(0, [&](int a, int b) { if (a > 0 && b < n && b - a < minGap) std::fill(f.vadMask.begin() + a, f.vadMask.begin() + b, uint8_t(1)); });
    runs(1, [&](int a, int b) { if (b - a < minReg) std::fill(f.vadMask.begin() + a, f.vadMask.begin() + b, uint8_t(0)); });
    // soft voicing: logistic around the threshold, pulled towards the hard decision
    for (int i = 0; i < n; ++i) {
        const float p = 1.0f / (1.0f + std::exp(-(f.levelDb[size_t(i)] - thr) / float(kVadSoftDb)));
        f.voiced[size_t(i)] = f.vadMask[size_t(i)] ? std::max(p, 0.7f) : std::min(p, 0.3f);
    }
}
} // namespace align
