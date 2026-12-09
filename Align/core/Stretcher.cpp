// Variable-rate phase vocoder driven by a warp map.
//   Synthesis frames at a fixed hop H = N/4 on the guide timeline; analysis frame centred at map(t) in the dub.
//   Instantaneous frequency from a second analysis frame H samples earlier (exact phase advance for any local rate).
//   Identity phase locking (Laroche & Dolson 1999): spectral peaks propagate their phase, the bins of a peak's region keep
//   their phase relation to the peak -> low phasiness on voice.
//   Transient preservation: phase reset (synthesis phase = analysis phase) when the analysis position crosses a dub onset.
//   At rate 1 from a reset on, synthesis phase = analysis phase -> the output equals the input (COLA Hann^2, hop N/4).
// Formants are untouched by pure time stretching (no resampling).
#include "AlignCore.h"
#include "AlignTuning.h"
#include "dsp/FFT.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <climits>
#include <deque>
#include <limits>

namespace align {
using namespace tune;

namespace {
inline double princarg(double x) { return x - 2.0 * M_PI * std::floor((x + M_PI) / (2.0 * M_PI)); }
}

namespace {
// Time-domain renderer for the voice: the output is the dub itself, delayed by the map, in pieces (Hann windows at 50 %
// overlap). As long as the dub stays within kWsolaHoldMs of the map inside a vowel, it simply runs on: the output equals
// the dub sample for sample. The offset changes only by a splice: in silence exactly onto the map, in quiet passages and
// just before an onset (closure, breath) - or, if a vowel drifts too far, inside it - at the start within +-kWsolaSearchMs
// that continues the previous piece best (normalised cross-correlation: the splice is in phase, one pitch period more or
// less). No spectral processing: timbre, breath and consonants stay as recorded.
Audio renderWsola(const Audio& dub, const WarpMap& map, size_t outFrames, const Features* feat, const Progress& progress,
                  std::vector<float>* played, double* playedHop) {
    const double rate = dub.rate;
    const int N = 2 * std::max(16, int(std::lround(kWsolaWinMs * 0.001 * rate / 2))), H = N / 2;
    const int D = std::max(4, int(std::lround(kWsolaSearchMs * 0.001 * rate)));
    const int nch = dub.channels();
    const long len = long(dub.frames());
    Audio out; out.rate = rate; out.ch.assign(size_t(nch), std::vector<float>(outFrames, 0.0f));
    if (len == 0 || outFrames == 0) return out;
    std::vector<float> win(static_cast<size_t>(N));
    for (int i = 0; i < N; ++i) win[size_t(i)] = float(0.5 - 0.5 * std::cos(2.0 * M_PI * i / N));   // periodic: sums to 1 at hop N/2
    const auto mono = dub.mono();
    auto xm = [&](long i) { return (i >= 0 && i < len) ? mono[size_t(i)] : 0.0f; };
    // 4x decimated mix (box average) for the coarse search
    std::vector<float> dec(size_t(len / 4 + 1), 0.0f);
    for (long i = 0; i + 3 < len; i += 4) dec[size_t(i / 4)] = 0.25f * (mono[size_t(i)] + mono[size_t(i + 1)] + mono[size_t(i + 2)] + mono[size_t(i + 3)]);
    auto xd = [&](long i) { return (i >= 0 && i < long(dec.size())) ? dec[size_t(i)] : 0.0f; };
    // where the dub may jump: quiet (pause, breath, closure: below the loud level around it by kWsolaQuietDb) or at an onset.
    // Elsewhere (vowels, sustained notes) the dub keeps running untouched while it is within kWsolaHoldMs of the map.
    const long eh = std::max(1L, long(std::lround(0.005 * rate)));   // 5 ms envelope frames
    std::vector<float> envDb(size_t(len / eh + 2), -120.0f);
    for (long f = 0; f * eh < len; ++f) {
        double e = 0; for (long i = f * eh; i < std::min(len, (f + 1) * eh); ++i) e += double(mono[size_t(i)]) * mono[size_t(i)];
        envDb[size_t(f)] = float(10 * std::log10(e / double(eh) + 1e-12));
    }
    std::vector<uint8_t> jumpOk(envDb.size(), 0);
    {
        const long span = long(std::lround(0.15 / 0.005));   // loud level: max over +-150 ms
        std::deque<long> q;
        std::vector<float> loud(envDb.size());
        for (long f = 0, g = 0; f < long(envDb.size()); ++f) {   // sliding maximum (monotonic queue)
            for (; g < long(envDb.size()) && g <= f + span; ++g) { while (!q.empty() && envDb[size_t(q.back())] <= envDb[size_t(g)]) q.pop_back(); q.push_back(g); }
            while (q.front() < f - span) q.pop_front();
            loud[size_t(f)] = envDb[size_t(q.front())];
        }
        // 1 = quiet enough to splice (phase-matched), 2 = silent: splice exactly on the map
        for (size_t f = 0; f < envDb.size(); ++f)
            jumpOk[f] = (envDb[f] < loud[f] - 35.0f || envDb[f] < -60.0f) ? 2 : (envDb[f] < loud[f] - float(kWsolaQuietDb)) ? 1 : 0;
        if (feat)
            for (int o : feat->onsets) {
                const long c = long(o * feat->hopSamples / eh);
                for (long f = c - 5; f <= c - 1; ++f) if (f >= 0 && f < long(jumpOk.size())) jumpOk[size_t(f)] = std::max<uint8_t>(jumpOk[size_t(f)], 1);   // just before the onset
            }
    }
    auto jumpAt = [&](long src) { const long f = src / eh; return (f < 0 || f >= long(jumpOk.size())) ? 2 : int(jumpOk[size_t(f)]); };
    const long hold = long(std::lround(kWsolaHoldMs * 0.001 * rate));
    if (played) { played->clear(); if (playedHop) *playedHop = double(H) / rate; }
    auto corr = [&](long a, long b, int L, bool coarse) {   // normalised correlation of x[a..a+L) and x[b..b+L)
        double ab = 0, aa = 0, bb = 0;
        for (int i = 0; i < L; ++i) {
            const double u = coarse ? xd(a + i) : xm(a + i), v = coarse ? xd(b + i) : xm(b + i);
            ab += u * v; aa += u * u; bb += v * v;
        }
        return aa * bb > 1e-18 ? ab / std::sqrt(aa * bb) : -2.0;
    };
    long prev = LONG_MIN;   // start of the previous piece in the dub
    const long frames = long(outFrames) / H + 2;
    for (long k = -1; k < frames; ++k) {
        const long o = k * H;   // output start of this piece
        const long target = long(std::lround(map.dubSecAt(double(o + H) / rate) * rate)) - H;   // piece centre follows the map
        long start = target;
        if (prev != LONG_MIN) {
            const long natural = prev + H;
            // the overlap region of the previous piece continues at `natural`: find the start in target +- D that matches it
            double eNat = 0; for (int i = 0; i < H; i += 4) eNat += double(xm(natural + i)) * xm(natural + i);
            const long dev = std::labs(natural - target);
            const int here = jumpAt(natural + H);
            if (here == 2) start = dev <= long(0.0005 * rate) ? natural : target;   // silence: onto the map (inaudible here)
            else if (dev <= D / 8 || (dev <= hold && here == 0)) start = natural;   // keep going: untouched original
            else if (eNat * 4 / H > 1e-9) {
                long best = target; double bc = -3;
                for (long c = target - D; c <= target + D; c += 4) {
                    const double r = corr(natural / 4, c / 4, H / 4, true) - kWsolaDistancePenalty * double(std::labs(c - target)) / D;
                    if (r > bc) { bc = r; best = c; }
                }
                const long cBest = best; bc = -3;
                for (long c = cBest - 4; c <= cBest + 4; ++c) {
                    const double r = corr(natural, c, H, false) - kWsolaDistancePenalty * double(std::labs(c - target)) / D;
                    if (r > bc) { bc = r; best = c; }
                }
                start = best;
            }
        }
        prev = start;
        if (played && k >= 0) played->push_back(jumpAt(start + H) == 2 ? std::numeric_limits<float>::quiet_NaN()
                                                                          : float(1000.0 * double(start - o) / rate));
        for (int ch = 0; ch < nch; ++ch) {
            const auto& x = dub.ch[size_t(ch)];
            auto& y = out.ch[size_t(ch)];
            for (int i = 0; i < N; ++i) {
                const long oi = o + i, si = start + i;
                if (oi < 0 || oi >= long(outFrames) || si < 0 || si >= len) continue;
                y[size_t(oi)] += win[size_t(i)] * x[size_t(si)];
            }
        }
        if (progress && (k & 255) == 0 && !progress(double(std::max<long>(0, k)) / double(frames))) throw Cancelled();
    }
    return out;
}
}

Audio renderAligned(const Audio& dub, const WarpMap& map, size_t outFrames, const StretchOptions& opt, const Progress& progress) {
    const double rate = dub.rate;
    bool pitchActive = false;
    if (opt.pitchCents) for (float c : *opt.pitchCents) pitchActive |= std::fabs(c) > 0.5f;
    if (!pitchActive && !opt.phaseVocoder) return renderWsola(dub, map, outFrames, opt.dubFeatures, progress, opt.playedMs, opt.playedHopSec);
    const double f0 = opt.medianF0 > 0 ? opt.medianF0 : 100.0;
    const double winMs = pitchActive ? std::clamp(1000.0 * kPitchStretchPeriods / f0, 21.0, 43.0) : kStretchWinMs;
    int order = 6;
    while (std::fabs(std::log2(rate * winMs / 1000.0) - (order + 1)) < std::fabs(std::log2(rate * winMs / 1000.0) - order)) ++order;
    const int N = 1 << order, H = N / kStretchOverlap, nb = N / 2 + 1;
    peq::FFT fft(order);
    std::vector<double> win(static_cast<size_t>(N));
    for (int i = 0; i < N; ++i) win[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * M_PI * i / N);
    // analysis x synthesis window overlap sum (periodic Hann^2 at hop N/4 is constant = 1.5)
    double wsum = 0;
    for (int k = H / 2; k < N; k += H) wsum += win[size_t(k)] * win[size_t(k)];
    const int nch = dub.channels();
    Audio out; out.rate = rate; out.ch.assign(size_t(nch), std::vector<float>(outFrames, 0.0f));
    const long dubLen = long(dub.frames());

    // dub onsets in samples (transient preservation)
    std::vector<double> onsetSamples;
    if (opt.dubFeatures && opt.transientAmount > 0)
        for (int o : opt.dubFeatures->onsets)
            if (opt.dubFeatures->onset[size_t(o)] >= kResetOnsetThresh) onsetSamples.push_back(o * opt.dubFeatures->hopSamples);

    const long mFirst = -(N / 2) / H - 1, mLast = long(outFrames) / H + (N / 2) / H + 1;
    std::vector<std::vector<double>> acc(size_t(nch), std::vector<double>(outFrames + size_t(2 * N), 0.0));
    const long accOff = N;
    std::vector<std::complex<double>> X(static_cast<size_t>(N)), P(static_cast<size_t>(N));
    std::vector<double> mag(static_cast<size_t>(nb)), ph(static_cast<size_t>(nb)), dph(static_cast<size_t>(nb));
    std::vector<std::vector<double>> synPh(size_t(nch), std::vector<double>(size_t(nb), 0.0));
    std::vector<int> peaks; peaks.reserve(size_t(nb));
    std::vector<std::complex<double>> Y(static_cast<size_t>(nb)), C(static_cast<size_t>(N));
    std::vector<double> env(static_cast<size_t>(nb)), newPsi(static_cast<size_t>(nb));
    // peak tracking for the pitch shift: previous frame's peaks (analysis bin -> output bin) per channel
    std::vector<std::vector<std::pair<int, int>>> prevPeaks(static_cast<size_t>(nch)), curPeaks(static_cast<size_t>(nch));
    const int lifter = std::max(4, int(std::lround(kEnvelopeLifterMs * 0.001 * rate)));
    auto pitchRatioAt = [&](double tSec) {
        if (!pitchActive) return 1.0;
        const auto& v = *opt.pitchCents;
        const double x = tSec / opt.pitchHopSec;
        if (x <= 0) return std::pow(2.0, v.front() / 1200.0);
        if (x >= double(v.size() - 1)) return std::pow(2.0, v.back() / 1200.0);
        const size_t i = size_t(x); const double f = x - double(i);
        return std::pow(2.0, ((1 - f) * v[i] + f * v[i + 1]) / 1200.0);
    };
    // log spectral envelope by cepstral smoothing (formant preservation)
    auto envelope = [&]() {
        for (int k = 0; k < N; ++k) { const int b = k <= N / 2 ? k : N - k; C[size_t(k)] = std::log(mag[size_t(b)] + 1e-9); }
        fft.inverse(C.data());
        for (int k = lifter + 1; k < N - lifter; ++k) C[size_t(k)] = 0.0;
        fft.forward(C.data());
        for (int k = 0; k < nb; ++k) env[size_t(k)] = C[size_t(k)].real();
    };
    double prevS = -1e18; bool first = true;
    size_t nextOnset = 0;

    auto readFrame = [&](int c, long centre, std::vector<std::complex<double>>& buf) {
        const long start = centre - N / 2;
        for (int k = 0; k < N; ++k) {
            const long s = start + k;
            buf[size_t(k)] = (s >= 0 && s < dubLen) ? dub.ch[size_t(c)][size_t(s)] * win[size_t(k)] : 0.0;
        }
        fft.forward(buf.data());
    };

    for (long m = mFirst; m <= mLast; ++m) {
        if (progress && ((m - mFirst) & 511) == 0 && !progress(double(m - mFirst) / double(mLast - mFirst + 1))) throw Cancelled();
        const double t = double(m * H);
        const double s = map.dubSecAt(t / rate) * rate;
        const long sc = std::lround(s);
        bool reset = first;
        while (nextOnset < onsetSamples.size() && onsetSamples[nextOnset] <= s) {
            if (onsetSamples[nextOnset] > prevS) reset = true;
            ++nextOnset;
        }
        prevS = s;
        const double beta = pitchRatioAt(t / rate);
        const bool shift = std::fabs(beta - 1.0) > 1e-4;
        for (int c = 0; c < nch; ++c) {
            readFrame(c, sc, X);
            auto& psi = synPh[size_t(c)];
            for (int k = 0; k < nb; ++k) { mag[size_t(k)] = std::abs(X[size_t(k)]); ph[size_t(k)] = std::arg(X[size_t(k)]); }
            if (shift) {
                // pitch shift by peak shifting (Laroche & Dolson 1999) with identity phase locking; every peak region moves
                // to round(beta * peak), its phase advances with beta x the instantaneous frequency; magnitudes are
                // corrected by env(new bin) / env(old bin) so the spectral envelope (formants) stays in place
                readFrame(c, sc - H, P);
                for (int k = 0; k < nb; ++k) {
                    const double om = 2.0 * M_PI * k * H / N;
                    dph[size_t(k)] = om + princarg(ph[size_t(k)] - std::arg(P[size_t(k)]) - om);
                }
                envelope();
                peaks.clear();
                for (int k = 0; k < nb; ++k) {
                    bool pk = mag[size_t(k)] > 0;
                    for (int q = std::max(0, k - kPeakRadius); q <= std::min(nb - 1, k + kPeakRadius) && pk; ++q)
                        if (q != k && mag[size_t(q)] > mag[size_t(k)]) pk = false;
                    if (pk) peaks.push_back(k);
                }
                std::fill(Y.begin(), Y.end(), std::complex<double>());
                curPeaks[size_t(c)].clear();
                for (int k = 0; k < nb; ++k) newPsi[size_t(k)] = princarg(psi[size_t(k)] + 2.0 * M_PI * k * H / N);
                int lo = 0;
                for (size_t p = 0; p < peaks.size(); ++p) {
                    const int pk = peaks[p];
                    int hi = nb - 1;
                    if (p + 1 < peaks.size()) { hi = pk; for (int q = pk; q < peaks[p + 1]; ++q) if (mag[size_t(q)] <= mag[size_t(hi)]) hi = q; }
                    const int pk2 = int(std::lround(beta * pk)), delta = pk2 - pk;
                    if (pk2 > 0 && pk2 < nb - 1) {
                        // continue the phase of the same partial: the previous frame's peak nearest to pk (within 2 bins)
                        int from = pk2, bestD = 3;
                        for (const auto& [a, b] : prevPeaks[size_t(c)]) if (std::abs(a - pk) < bestD) { bestD = std::abs(a - pk); from = b; }
                        curPeaks[size_t(c)].push_back({ pk, pk2 });
                        const double newPk = reset ? ph[size_t(pk)] : princarg(psi[size_t(from)] + beta * dph[size_t(pk)]);
                        const double rot = newPk - ph[size_t(pk)];
                        for (int q = lo; q <= hi; ++q) {
                            const int q2 = q + delta;
                            if (q2 < 0 || q2 >= nb) continue;
                            const double a = mag[size_t(q)] * std::exp(env[size_t(q2)] - env[size_t(q)]);
                            Y[size_t(q2)] += std::polar(a, ph[size_t(q)] + rot);
                            newPsi[size_t(q2)] = princarg(ph[size_t(q)] + rot);
                        }
                    }
                    lo = hi + 1;
                }
                psi = newPsi;
                std::swap(prevPeaks[size_t(c)], curPeaks[size_t(c)]);
                for (int k = 0; k < nb; ++k) X[size_t(k)] = Y[size_t(k)];
            } else if (reset) {
                prevPeaks[size_t(c)].clear();
                for (int k = 0; k < nb; ++k) psi[size_t(k)] = ph[size_t(k)];
            } else {
                readFrame(c, sc - H, P);
                for (int k = 0; k < nb; ++k) {
                    const double om = 2.0 * M_PI * k * H / N;
                    dph[size_t(k)] = om + princarg(ph[size_t(k)] - std::arg(P[size_t(k)]) - om);
                }
                peaks.clear();
                for (int k = 0; k < nb; ++k) {
                    bool pk = mag[size_t(k)] > 0;
                    for (int q = std::max(0, k - kPeakRadius); q <= std::min(nb - 1, k + kPeakRadius) && pk; ++q)
                        if (q != k && mag[size_t(q)] > mag[size_t(k)]) pk = false;
                    if (pk) peaks.push_back(k);
                }
                prevPeaks[size_t(c)].clear();
                for (int pk : peaks) prevPeaks[size_t(c)].push_back({ pk, pk });
                if (peaks.empty()) {
                    for (int k = 0; k < nb; ++k) psi[size_t(k)] = princarg(psi[size_t(k)] + dph[size_t(k)]);
                } else {
                    // region boundaries at the magnitude minimum between neighbouring peaks
                    int lo = 0;
                    for (size_t p = 0; p < peaks.size(); ++p) {
                        const int pk = peaks[p];
                        int hi = nb - 1;
                        if (p + 1 < peaks.size()) {
                            hi = pk; for (int q = pk; q < peaks[p + 1]; ++q) if (mag[size_t(q)] <= mag[size_t(hi)]) hi = q;
                            if (hi == pk) hi = pk; // adjacent equal peaks
                        }
                        const double newPk = princarg(psi[size_t(pk)] + dph[size_t(pk)]);
                        const double rot = newPk - ph[size_t(pk)];
                        for (int q = lo; q <= hi; ++q) psi[size_t(q)] = princarg(ph[size_t(q)] + rot);
                        lo = hi + 1;
                    }
                }
            }
            if (!shift) for (int k = 0; k < nb; ++k) X[size_t(k)] = std::polar(mag[size_t(k)], psi[size_t(k)]);
            for (int k = 1; k < N / 2; ++k) X[size_t(N - k)] = std::conj(X[size_t(k)]);
            X[0] = X[0].real(); X[size_t(N / 2)] = X[size_t(N / 2)].real();
            fft.inverse(X.data());
            auto& a = acc[size_t(c)];
            const long start = m * H - N / 2 + accOff;
            for (int k = 0; k < N; ++k) {
                const long q = start + k;
                if (q >= 0 && q < long(a.size())) a[size_t(q)] += X[size_t(k)].real() * win[size_t(k)];
            }
        }
        first = false;
    }
    for (int c = 0; c < nch; ++c)
        for (size_t i = 0; i < outFrames; ++i) out.ch[size_t(c)][i] = float(acc[size_t(c)][i + size_t(accOff)] / wsum);
    return out;
}
} // namespace align
