// DTW path -> warp map.
//   offset o(i) = dub frame - guide frame
//   1. guide pauses: o is interpolated linearly between the edge offsets of the neighbouring voiced regions (pauses follow
//      the guide, no noise-to-noise alignment); constant before the first / after the last voiced region
//   2. Gaussian smoothing, sigma from Flexibility (rigid: long, loose: short)
//   3. tolerance window from Flexibility: o -> o * (1 - exp(-(o / tol)^2)) (small offsets left alone at low Flexibility)
//   4. Max shift clamp, local rate limits [kMinRate, kMaxRate]
#include "AlignCore.h"
#include "AlignTuning.h"
#include <algorithm>
#include <cmath>

namespace align {
using namespace tune;

double WarpMap::dubSecAt(double t) const noexcept {
    const int n = int(dubFrame.size());
    if (n == 0) return t;
    const double x = t / hopSec;
    if (x <= 0) return (dubFrame[0] + x) * hopSec;
    if (x >= n - 1) return (dubFrame[size_t(n - 1)] + (x - (n - 1))) * hopSec;
    const int i = int(x); const double f = x - i;
    return ((1 - f) * dubFrame[size_t(i)] + f * dubFrame[size_t(i) + 1]) * hopSec;
}

namespace {
double median(std::vector<double> v) {
    if (v.empty()) return 0;
    std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end());
    return v[v.size() / 2];
}

void gaussSmooth(std::vector<double>& x, double sigma) {
    if (sigma < 0.5 || x.size() < 3) return;
    const int r = int(std::ceil(3 * sigma)), n = int(x.size());
    std::vector<double> k(static_cast<size_t>(2 * r + 1));
    for (int q = -r; q <= r; ++q) k[size_t(q + r)] = std::exp(-0.5 * q * q / (sigma * sigma));
    std::vector<double> y(x.size());
    for (int i = 0; i < n; ++i) {
        double s = 0, ws = 0;
        for (int q = -r; q <= r; ++q) {
            const int j = std::clamp(i + q, 0, n - 1);
            s += k[size_t(q + r)] * x[size_t(j)]; ws += k[size_t(q + r)];
        }
        y[size_t(i)] = s / ws;
    }
    x.swap(y);
}

void enforceRates(std::vector<double>& u) {
    for (size_t i = 1; i < u.size(); ++i) u[i] = std::clamp(u[i], u[i - 1] + kMinRate, u[i - 1] + kMaxRate);
}
} // namespace

WarpMap buildWarpMap(const std::vector<int>& path, const Features& g, const Features& /*dub*/, const AlignParams& p) {
    WarpMap m; m.hopSec = g.hopSec();
    const int n = int(path.size());
    std::vector<double> o(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) o[size_t(i)] = path[size_t(i)] - i;
    // 0. outliers: running median (single wrong matches of the DTW, e.g. harmonies or breaths)
    {
        const int h = std::max(1, int(std::lround(0.5 * kOutlierMedianMs / kHopMs)));
        std::vector<double> m(o.size()), w;
        for (int i = 0; i < n; ++i) {
            w.assign(o.begin() + std::max(0, i - h), o.begin() + std::min(n, i + h + 1));
            std::nth_element(w.begin(), w.begin() + long(w.size() / 2), w.end());
            m[size_t(i)] = w[w.size() / 2];
        }
        o.swap(m);
    }

    // 1. pauses of the guide
    std::vector<std::pair<int, int>> reg;
    for (int i = 0; i < n;) {
        if (!g.vadMask[size_t(i)]) { ++i; continue; }
        int j = i; while (j < n && g.vadMask[size_t(j)]) ++j;
        reg.push_back({ i, j }); i = j;
    }
    if (reg.empty()) {
        std::fill(o.begin(), o.end(), 0.0);
    } else {
        const int E = std::max(1, int(std::lround(kEdgeMedianMs / kHopMs)));
        std::vector<double> head(reg.size()), tail(reg.size());
        for (size_t r = 0; r < reg.size(); ++r) {
            const auto [a, b] = reg[r];
            head[r] = median(std::vector<double>(o.begin() + a, o.begin() + std::min(b, a + E)));
            tail[r] = median(std::vector<double>(o.begin() + std::max(a, b - E), o.begin() + b));
        }
        for (int i = 0; i < reg[0].first; ++i) o[size_t(i)] = head[0];
        for (int i = reg.back().second; i < n; ++i) o[size_t(i)] = tail.back();
        for (size_t r = 0; r + 1 < reg.size(); ++r) {
            const int a = reg[r].second, b = reg[r + 1].first;   // pause [a, b)
            for (int i = a; i < b; ++i) {
                const double t = double(i - a + 1) / double(b - a + 1);
                o[size_t(i)] = (1 - t) * tail[r] + t * head[r + 1];
            }
        }
    }
    // 2. smoothing
    const double flex = std::clamp(p.flexibility / 100.0, 0.0, 1.0);
    const double sigmaMs = kSmoothMsRigid * std::pow(kSmoothMsLoose / kSmoothMsRigid, flex);   // log interpolation
    gaussSmooth(o, sigmaMs / kHopMs);
    // 3. tolerance window
    const double tol = kToleranceMaxMs * std::pow(1 - flex, kTolerancePower) / kHopMs;
    if (tol > 1e-6)
        for (auto& v : o) v *= 1 - std::exp(-(v / tol) * (v / tol));
    // 4. Max shift and rates
    const double band = p.maxShiftMs / kHopMs;
    m.dubFrame.resize(size_t(n));
    for (int i = 0; i < n; ++i) m.dubFrame[size_t(i)] = i + std::clamp(o[size_t(i)], -band, band);
    enforceRates(m.dubFrame);
    for (int i = 0; i < n; ++i) m.dubFrame[size_t(i)] = std::clamp(m.dubFrame[size_t(i)], i - band, i + band);
    return m;
}

// Within each segment between guide onsets, the local rate right after an onset (and just before the next one) is pulled
// to 1 and the time difference is absorbed by the rest of the segment (vowels, sustains). Map values at the onsets
// themselves are unchanged, so onsets stay aligned.
void applyTransientProtection(WarpMap& m, const Features& g, double amount) {
    const int n = int(m.dubFrame.size());
    if (amount <= 0 || n < 4 || g.onsets.empty()) return;
    std::vector<int> anchors{ 0 };
    for (int o : g.onsets) if (o > anchors.back() && o < n - 1) anchors.push_back(o);
    anchors.push_back(n - 1);
    const int post = int(std::lround(kProtectPostMs / kHopMs)), pre = int(std::lround(kProtectPreMs / kHopMs));
    std::vector<double> r(static_cast<size_t>(n - 1));
    for (int i = 0; i + 1 < n; ++i) r[size_t(i)] = m.dubFrame[size_t(i) + 1] - m.dubFrame[size_t(i)];
    for (size_t s = 0; s + 1 < anchors.size(); ++s) {
        const int a = anchors[s], b = anchors[s + 1];
        if (b - a < 3) continue;
        std::vector<double> w(size_t(b - a), 0.0);
        for (int i = a; i < b; ++i) {
            double t = 0;
            if (s > 0 && i - a < post) t = 1;                 // after an onset
            if (s + 2 < anchors.size() && b - i <= pre) t = 1; // just before the next onset
            w[size_t(i - a)] = t * amount;
        }
        double D = 0; for (int i = a; i < b; ++i) D += r[size_t(i)];
        for (int attempt = 0; attempt < 4; ++attempt) {
            double sp = 0, sr = 0;
            for (int i = a; i < b; ++i) { sp += w[size_t(i - a)]; sr += (1 - w[size_t(i - a)]) * r[size_t(i)]; }
            if (sr < 1e-9) break;
            const double k = (D - sp) / sr;
            bool ok = k > 0;
            for (int i = a; i < b && ok; ++i) {
                const double q = w[size_t(i - a)] + (1 - w[size_t(i - a)]) * k * r[size_t(i)];
                ok = q >= kMinRate - 1e-9 && q <= kMaxRate + 1e-9;
            }
            if (ok) {
                for (int i = a; i < b; ++i) r[size_t(i)] = w[size_t(i - a)] + (1 - w[size_t(i - a)]) * k * r[size_t(i)];
                break;
            }
            for (auto& v : w) v *= 0.5;
        }
    }
    double u = m.dubFrame[0];
    for (int i = 0; i + 1 < n; ++i) { u += r[size_t(i)]; m.dubFrame[size_t(i) + 1] = u; }
}
} // namespace align

namespace align {
using namespace tune;
// The correction (anchor offset - current offset) is interpolated linearly between neighbouring anchors and faded to 0
// over kAnchorFadeMs before the first and after the last anchor; the map then passes exactly through every anchor.
void applyAnchors(WarpMap& m, const std::vector<Anchor>& anchorsIn, double maxShiftMs) {
    const int n = int(m.dubFrame.size());
    if (anchorsIn.empty() || n < 2) return;
    auto a = anchorsIn;
    std::sort(a.begin(), a.end(), [](const Anchor& x, const Anchor& y) { return x.guideSec < y.guideSec; });
    std::vector<double> at, corr;   // frame position, correction in frames
    for (const auto& k : a) {
        const double f = k.guideSec / m.hopSec;
        if (f < 0 || f > n - 1) continue;
        const double target = std::clamp(k.offsetMs, -maxShiftMs, maxShiftMs) / 1000.0 / m.hopSec;
        const int i = int(f); const double fr = f - i;
        const double cur = (1 - fr) * (m.dubFrame[size_t(i)] - i) + fr * (i + 1 < n ? m.dubFrame[size_t(i) + 1] - (i + 1) : 0.0);
        at.push_back(f); corr.push_back(target - cur);
    }
    if (at.empty()) return;
    const double fade = kAnchorFadeMs / 1000.0 / m.hopSec;
    for (int i = 0; i < n; ++i) {
        double c;
        if (i <= at.front()) c = corr.front() * std::max(0.0, 1.0 - (at.front() - i) / fade);
        else if (i >= at.back()) c = corr.back() * std::max(0.0, 1.0 - (i - at.back()) / fade);
        else {
            size_t k = 0; while (k + 1 < at.size() && at[k + 1] < i) ++k;
            const double t = (i - at[k]) / std::max(1e-9, at[k + 1] - at[k]);
            c = (1 - t) * corr[k] + t * corr[k + 1];
        }
        m.dubFrame[size_t(i)] += c;
    }
    for (size_t i = 1; i < m.dubFrame.size(); ++i)   // keep it monotonic (dub never runs backwards)
        m.dubFrame[i] = std::max(m.dubFrame[i], m.dubFrame[i - 1] + kMinRate);
}
}
