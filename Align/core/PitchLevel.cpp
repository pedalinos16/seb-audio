// Pitch alignment (correction curve) and level alignment (gain curve), both per guide frame.
#include "AlignCore.h"
#include "AlignTuning.h"
#include <algorithm>
#include <cmath>

namespace align {
using namespace tune;

float PitchTrack::at(double sec) const noexcept {
    const double x = sec / hopSec;
    const int n = int(cents.size());
    if (x < 0 || x > n - 1 || n == 0) return kUnvoiced;
    const int i = std::min(int(x), n - 1), j = std::min(i + 1, n - 1);
    const float a = cents[size_t(i)], b = cents[size_t(j)];
    if (a == kUnvoiced || b == kUnvoiced) return kUnvoiced;
    const float f = float(x - i);
    return a + f * (b - a);
}

namespace {
void gauss(std::vector<float>& x, double sigma) {
    if (sigma < 0.5 || x.size() < 3) return;
    const int r = int(std::ceil(3 * sigma)), n = int(x.size());
    std::vector<double> k(static_cast<size_t>(2 * r + 1));
    for (int q = -r; q <= r; ++q) k[size_t(q + r)] = std::exp(-0.5 * q * q / (sigma * sigma));
    std::vector<float> y(x.size());
    for (int i = 0; i < n; ++i) {
        double s = 0, w = 0;
        for (int q = -r; q <= r; ++q) { const int j = std::clamp(i + q, 0, n - 1); s += k[size_t(q + r)] * x[size_t(j)]; w += k[size_t(q + r)]; }
        y[size_t(i)] = float(s / w);
    }
    x.swap(y);
}

// note pitch of a contour inside one voiced run: running median (vibrato removed), then Gaussian smoothing
std::vector<float> notePitch(const std::vector<float>& c, int a, int b) {
    const int half = std::max(1, int(std::lround(0.5 * kNoteMedianMs / kHopMs)));
    std::vector<float> out(static_cast<size_t>(b - a)), win;
    for (int i = a; i < b; ++i) {
        win.assign(c.begin() + std::max(a, i - half), c.begin() + std::min(b, i + half + 1));
        std::nth_element(win.begin(), win.begin() + long(win.size() / 2), win.end());
        out[size_t(i - a)] = win[win.size() / 2];
    }
    gauss(out, kNoteSmoothMs / kHopMs);
    return out;
}

inline float wrapOctave(float d) { return d - 1200.0f * std::round(d / 1200.0f); }   // octave doubles stay in their octave
} // namespace

std::vector<float> pitchCorrection(const PitchTrack& g, const PitchTrack& d, const WarpMap& map, AlignParams::Pitch mode,
                                   double amount, std::vector<float>* dubMapped, double rangeCents) {
    const int n = int(map.dubFrame.size());
    std::vector<float> dm(static_cast<size_t>(n), kUnvoiced), corr(static_cast<size_t>(n), 0.0f);
    for (int i = 0; i < n; ++i) dm[size_t(i)] = d.at(map.dubFrame[size_t(i)] * map.hopSec);
    if (dubMapped) *dubMapped = dm;
    if (mode == AlignParams::Pitch::Off || amount <= 0) return corr;
    // runs where both are voiced
    std::vector<uint8_t> valid(static_cast<size_t>(n), 0);
    for (int i = 0; i < n; ++i) valid[size_t(i)] = i < int(g.cents.size()) && g.cents[size_t(i)] != kUnvoiced && dm[size_t(i)] != kUnvoiced;
    const int ramp = std::max(1, int(std::lround(kCorrRampMs / kHopMs)));
    for (int i = 0; i < n;) {
        if (!valid[size_t(i)]) { ++i; continue; }
        int j = i; while (j < n && valid[size_t(j)]) ++j;
        std::vector<float> diff(static_cast<size_t>(j - i));
        if (mode == AlignParams::Pitch::Notes) {
            const auto gn = notePitch(g.cents, i, j), dn = notePitch(dm, i, j);
            for (int k = i; k < j; ++k) diff[size_t(k - i)] = wrapOctave(gn[size_t(k - i)] - dn[size_t(k - i)]);
        } else {
            for (int k = i; k < j; ++k) diff[size_t(k - i)] = wrapOctave(g.cents[size_t(k)] - dm[size_t(k)]);
        }
        // harmony gate per voiced run (never per frame: that would switch the correction on and off audibly)
        std::vector<float> ad(diff.size()); for (size_t q = 0; q < diff.size(); ++q) ad[q] = std::fabs(diff[q]);
        std::nth_element(ad.begin(), ad.begin() + long(ad.size() / 2), ad.end());
        const bool harmony = ad[ad.size() / 2] > rangeCents;
        for (int k = i; k < j; ++k) {
            float v = harmony ? 0.0f : std::clamp(diff[size_t(k - i)], float(-2 * rangeCents), float(2 * rangeCents));
            const float edge = std::min({ 1.0f, float(k - i + 1) / ramp, float(j - k) / ramp });
            corr[size_t(k)] = float(amount) * v * edge;
        }
        i = j;
    }
    gauss(corr, kCorrSmoothMs / kHopMs);
    return corr;
}

std::vector<float> rmsContourDb(const std::vector<float>& x, double rate, int frames, double hopSec) {
    std::vector<double> cs(x.size() + 1, 0.0);
    for (size_t i = 0; i < x.size(); ++i) cs[i + 1] = cs[i] + double(x[i]) * x[i];
    const long half = long(0.5 * kLevelWinMs * 0.001 * rate);
    std::vector<float> out(static_cast<size_t>(frames));
    for (int i = 0; i < frames; ++i) {
        const long c = std::lround(i * hopSec * rate);
        const long a = std::clamp(c - half, 0L, long(x.size())), b = std::clamp(c + half, 0L, long(x.size()));
        const double e = b > a ? (cs[size_t(b)] - cs[size_t(a)]) / double(b - a) : 0.0;
        out[size_t(i)] = float(10.0 * std::log10(e + 1e-14));
    }
    return out;
}

std::vector<float> levelMatchGain(const std::vector<float>& gdb, const std::vector<float>& adb, double amount) {
    const int n = int(std::min(gdb.size(), adb.size()));
    std::vector<float> gain(static_cast<size_t>(n), 0.0f);
    if (amount <= 0 || n == 0) return gain;
    std::vector<float> sg(gdb.begin(), gdb.begin() + n), sa(adb.begin(), adb.begin() + n);
    std::sort(sg.begin(), sg.end()); std::sort(sa.begin(), sa.end());
    const float gl = sg[size_t(0.95 * (n - 1))] + float(kLevelFloorDb), al = sa[size_t(0.95 * (n - 1))] + float(kLevelFloorDb);
    std::vector<int> idx;
    for (int i = 0; i < n; ++i)
        if (gdb[size_t(i)] > gl && adb[size_t(i)] > al) {
            gain[size_t(i)] = float(std::clamp(double(gdb[size_t(i)] - adb[size_t(i)]), -kLevelMaxDb, kLevelMaxDb));
            idx.push_back(i);
        }
    if (idx.empty()) return std::vector<float>(static_cast<size_t>(n), 0.0f);
    // frames without a match: linear between the neighbouring matched frames (no pumping in pauses)
    for (int i = 0; i < idx.front(); ++i) gain[size_t(i)] = gain[size_t(idx.front())];
    for (int i = idx.back() + 1; i < n; ++i) gain[size_t(i)] = gain[size_t(idx.back())];
    for (size_t k = 0; k + 1 < idx.size(); ++k) {
        const int a = idx[k], b = idx[k + 1];
        for (int i = a + 1; i < b; ++i) gain[size_t(i)] = gain[size_t(a)] + (gain[size_t(b)] - gain[size_t(a)]) * float(i - a) / float(b - a);
    }
    gauss(gain, kLevelSmoothMs / kHopMs);
    for (auto& v : gain) v *= float(amount);
    return gain;
}

void applyGainDb(Audio& a, const std::vector<float>& g, double hopSec) {
    if (g.empty()) return;
    const double fpS = 1.0 / (hopSec * a.rate);
    for (auto& c : a.ch)
        for (size_t i = 0; i < c.size(); ++i) {
            const double x = double(i) * fpS;
            const size_t k = std::min(size_t(x), g.size() - 1), k1 = std::min(k + 1, g.size() - 1);
            const float f = float(x - double(k));
            c[i] *= std::pow(10.0f, (g[k] + f * (g[k1] - g[k])) / 20.0f);
        }
}
} // namespace align
