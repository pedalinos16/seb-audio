#include "MixAssist.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace peq::assist {
namespace {
constexpr float kResonanceDb = 6.0f;   // peak over the running median that counts as a resonance
constexpr double kInTuneClustering = 0.35;  // sung pitches cluster on semitones (0..1) at least this much: music. Measured: singing
                                            // 0.25-0.79 (four a cappellas), speech 0.06-0.23 (LibriSpeech, VCTK)
constexpr float kClearExcessDb = 1.5f;  // ... or an excess over the profile this much above the region's threshold
constexpr float kLocalBumpDb = 2.0f;   // region cut / boost also needs a bump / dip of this size against its flanks
constexpr float kAnchorHz[10] = { 31.5f, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };

// Tonal-balance profiles: expected level per 1/24-octave band (dB, pink noise = flat) at the anchor
// frequencies. Only the shape matters (the overall offset is fitted). The three vocal profiles are the median of
// real a cappella tracks (tools/assist/vocal_profiles.py, "derive" half; docs/MIX_ASSIST.md, "Profiles"); the
// others are engineering starting points, not measurements of any particular recording.
struct Profile {
    const char* name;
    float target[10];
    float hpfHz;          // suggested low-cut corner (upper bound); 0 = no low-cut suggestion
    bool pitched;         // monophonic pitch is meaningful (low-cut follows the lowest note)
    bool airWanted;       // a missing top end (10-16 kHz) is worth a gentle shelf
    bool sibilant;        // 5-10 kHz excess is usually sibilance (mention the de-esser)
    bool tonal;           // held notes / chords: narrow peaks on equal-tempered pitches are notes, not resonances
};
const Profile kProfiles[] = {
    { "Lead Vocal (male)",   { -27, -19,  -4,   0,  -2,  -5, -10, -11, -13, -20 },  90, true,  true,  true, false },
    { "Lead Vocal (female)", { -37, -39, -26,  -3,   0,  -1,  -9, -15, -19, -27 }, 140, true,  true,  true, false },
    { "Backing Vocals",      { -30, -27, -23,  -3,   0,  -2,  -8, -13, -21, -22 }, 150, true,  true,  true, false },
    { "Speech / Podcast",    { -30, -14,  -2,   0,  -1,  -4,  -7, -10, -15, -26 },  80, true,  false, true, false },
    { "Acoustic Guitar",     { -30, -12,  -2,   0,  -2,  -4,  -5,  -7, -11, -20 },  80, false, true,  false, true  },
    { "Electric Guitar",     { -30, -10,  -2,   0,   0,  -1,  -3,  -9, -20, -35 },  80, false, false, false, true  },
    { "Bass",                {  -6,   0,   0,  -4,  -9, -13, -16, -20, -26, -36 },  30, true,  false, false, true  },
    { "Kick",                {  -6,   0,  -2,  -8, -12, -14, -13, -13, -18, -28 },  25, false, false, false, false },
    { "Snare",               { -28, -14,  -2,   0,  -2,  -5,  -7,  -9, -12, -20 },  70, false, false, false, false },
    { "Drum Overheads",      { -22, -12,  -6,  -4,  -3,  -3,  -3,  -3,  -4,  -8 },  60, false, true,  false, false },
    { "Piano",               { -14,  -4,   0,   0,  -2,  -5,  -8, -12, -17, -26 },  30, false, true,  false, true  },
    { "Synth Pad",           { -14,  -6,  -2,   0,  -1,  -3,  -6, -10, -15, -24 },  40, false, false, false, true  },
    { "Full Mix",            {  -4,   0,   0,  -1,  -3,  -5,  -7, -10, -14, -22 },   0, false, true,  false, true  },
};
static_assert(sizeof(kProfiles) / sizeof(kProfiles[0]) == size_t(SourceType::Count));

std::string fmtHz(float f) {
    char b[32];
    if (f >= 1000.0f) std::snprintf(b, sizeof b, f >= 10000.0f ? "%.0f kHz" : "%.1f kHz", f / 1000.0f);
    else std::snprintf(b, sizeof b, "%.0f Hz", f);
    return b;
}
std::string fmtDb(float d) { char b[32]; std::snprintf(b, sizeof b, "%.1f dB", d); return b; }

float powerMeanDb(const std::vector<float>& db, int lo, int hi) {   // inclusive range, clamped
    lo = std::max(lo, 0); hi = std::min(hi, int(db.size()) - 1);
    double s = 0; int c = 0;
    for (int i = lo; i <= hi; ++i) { s += std::pow(10.0, db[size_t(i)] / 10.0); ++c; }
    return c > 0 ? float(10.0 * std::log10(std::max(1e-30, s / c))) : -300.0f;
}
std::vector<float> medianDb(const std::vector<float>& v, int half) {
    std::vector<float> o(v.size()), w;
    for (int i = 0; i < int(v.size()); ++i) {
        w.assign(v.begin() + std::max(0, i - half), v.begin() + std::min(int(v.size()), i + half + 1));
        std::nth_element(w.begin(), w.begin() + w.size() / 2, w.end()); o[size_t(i)] = w[w.size() / 2];
    }
    return o;
}
std::vector<float> smoothDb(const std::vector<float>& v, int half) {
    std::vector<float> o(v.size());
    for (int i = 0; i < int(v.size()); ++i) o[size_t(i)] = powerMeanDb(v, i - half, i + half);
    return o;
}
float percentile(std::vector<float> v, float p) {
    if (v.empty()) return 0.0f;
    std::sort(v.begin(), v.end());
    return v[size_t(std::clamp(p, 0.0f, 1.0f) * float(v.size() - 1) + 0.5f)];
}
} // namespace

const char* sourceName(SourceType t) { return kProfiles[size_t(t)].name; }

std::string sourceHint(SourceType t) {
    const auto& p = kProfiles[size_t(t)];
    std::string s = std::string(p.name) + ": the recording is compared with a typical " + p.name + " balance.";
    if (p.hpfHz > 0.0f)
        s += p.pitched ? " Low cut below the lowest note (at most " + fmtHz(p.hpfHz) + ")." : " Low cut below " + fmtHz(p.hpfHz) + ".";
    else s += " No low cut.";
    if (t == SourceType::LeadVocalMale || t == SourceType::LeadVocalFemale || t == SourceType::BackingVocals)
        s += " Peaks on the sung notes are the melody, not resonances.";
    else if (p.tonal) s += " Peaks on note pitches are the music, not resonances.";
    if (t == SourceType::Kick || t == SourceType::Snare) s += " The drum's own tone below 400 Hz is not treated as a resonance.";
    if (p.sibilant) s += " Too much 5-10 kHz points to the de-esser.";
    if (p.airWanted) s += " A missing top end may get a gentle shelf.";
    if (t == SourceType::FullMix) s += " Gentle amounts for a finished mix (at most 4 dB).";
    return s;
}

void Learner::prepare(double sampleRate) {
    fs = sampleRate > 0 ? sampleRate : 48000.0;
    order = fs > 64000.0 ? 14 : 13;        // ~5.9 Hz resolution at 48 / 96 kHz
    n = 1 << order; hop = n / 2;
    fft = std::make_unique<FFT>(order);
    ring.assign(size_t(n), 0.0f); window.resize(size_t(n)); work.resize(size_t(n));
    for (int i = 0; i < n; ++i) window[size_t(i)] = float(0.5 - 0.5 * std::cos(2.0 * M_PI * i / n));
    centres.clear(); binsOf.clear(); nearestBin.clear();
    const float fTop = float(std::min<double>(kFHigh, fs * 0.45));
    for (float f = kFLow; f <= fTop; f *= std::pow(2.0f, 1.0f / kBandsPerOct)) {
        centres.push_back(f);
        const float lo = f * std::pow(2.0f, -0.5f / kBandsPerOct), hi = f * std::pow(2.0f, 0.5f / kBandsPerOct);
        std::vector<int> bins;
        for (int k = int(std::ceil(lo * n / fs)); k <= int(std::floor(hi * n / fs)); ++k) if (k > 0 && k < n / 2) bins.push_back(k);
        binsOf.push_back(bins);
        nearestBin.push_back(std::clamp(int(std::lround(f * n / fs)), 1, n / 2 - 1));
    }
    reset();
}

void Learner::reset() { frames.clear(); fill = 0; std::fill(ring.begin(), ring.end(), 0.0f); }

void Learner::push(const float* x, int count) {
    if (!fft) prepare(fs);
    for (int i = 0; i < count; ++i) {
        ring[size_t(fill++)] = x[i];
        if (fill == n) { analyseFrame(); std::copy(ring.begin() + hop, ring.end(), ring.begin()); fill = n - hop; }
    }
}

void Learner::analyseFrame() {
    double e = 0; for (float v : ring) e += double(v) * v;
    const float levelDb = float(10.0 * std::log10(std::max(1e-20, e / n)));
    if (levelDb < -60.0f) return;                       // silence: not counted
    for (int i = 0; i < n; ++i) work[size_t(i)] = { double(ring[size_t(i)] * window[size_t(i)]), 0.0 };
    fft->forward(work.data());
    Frame fr; fr.levelDb = levelDb; fr.bandDb.resize(centres.size()); fr.f0 = 0.0f;
    std::vector<double> pw(size_t(n / 2));
    for (int k = 0; k < n / 2; ++k) pw[size_t(k)] = std::norm(work[size_t(k)]);
    for (size_t b = 0; b < centres.size(); ++b) {
        double s = 0;
        if (binsOf[b].empty()) s = pw[size_t(nearestBin[b])];
        else { for (int k : binsOf[b]) s += pw[size_t(k)]; s /= double(binsOf[b].size()); }
        // x f: equal power per 1/24 octave for pink noise (flat display of the profiles)
        fr.bandDb[b] = float(10.0 * std::log10(std::max(1e-30, s * centres[b] / (double(n) * n))));
    }
    // pitch: autocorrelation = inverse FFT of the power spectrum, lags for 50 ... 1000 Hz
    for (int k = 0; k < n; ++k) work[size_t(k)] = { std::norm(work[size_t(k)]), 0.0 };
    fft->inverse(work.data());
    const double r0 = work[0].real();
    if (r0 > 0) {
        const int lagMin = int(fs / 1000.0), lagMax = std::min(n / 2 - 1, int(fs / 50.0));
        double best = 0; int bestLag = 0;
        for (int l = lagMin; l <= lagMax; ++l) { const double r = work[size_t(l)].real() / r0; if (r > best) { best = r; bestLag = l; } }
        if (best > 0.5 && bestLag > 0) {
            // prefer the shortest lag that is nearly as good (avoids octave-down errors)
            for (int l = lagMin; l < bestLag; ++l) {
                const double r = work[size_t(l)].real() / r0;
                if (r > 0.9 * best && r >= work[size_t(l - 1)].real() / r0 && r >= work[size_t(l + 1)].real() / r0) { bestLag = l; break; }
            }
            fr.f0 = float(fs / bestLag);
        }
    }
    frames.push_back(std::move(fr));
}

std::vector<float> Learner::ltasDb() const {
    std::vector<float> out(centres.size(), -300.0f);
    if (frames.empty()) return out;
    float maxL = -300.0f; for (auto& f : frames) maxL = std::max(maxL, f.levelDb);
    const float gate = std::max(-60.0f, maxL - 30.0f);   // ignore the quiet tails of phrases
    std::vector<double> acc(centres.size(), 0.0); int used = 0;
    for (auto& f : frames) {
        if (f.levelDb < gate) continue;
        for (size_t b = 0; b < centres.size(); ++b) acc[b] += std::pow(10.0, f.bandDb[b] / 10.0);
        ++used;
    }
    for (size_t b = 0; b < centres.size(); ++b) out[b] = float(10.0 * std::log10(std::max(1e-30, acc[b] / std::max(1, used))));
    return out;
}

float Learner::medianF0() const {
    std::vector<float> v; for (auto& f : frames) if (f.f0 > 0) v.push_back(f.f0);
    return v.size() >= 8 ? percentile(v, 0.5f) : 0.0f;
}
float Learner::lowF0() const {
    std::vector<float> v; for (auto& f : frames) if (f.f0 > 0) v.push_back(f.f0);
    return v.size() >= 8 ? percentile(v, 0.1f) : 0.0f;
}

std::vector<Suggestion> Learner::analyse(SourceType type) const {
    std::vector<Suggestion> out;
    mismatch = 0.0f;
    if (frames.empty()) return out;
    const auto& prof = kProfiles[size_t(type)];
    const std::string src = std::string("typical ") + prof.name;
    const int nb = numBands();
    auto bandOf = [&](float f) { return std::clamp(int(std::lround(std::log2(f / kFLow) * kBandsPerOct)), 0, nb - 1); };
    const auto L = ltasDb();
    const auto S3 = smoothDb(L, 4), S1 = smoothDb(L, 12);

    // profile target per band (log-frequency interpolation of the anchors), offset fitted on 100 Hz - 10 kHz
    std::vector<float> T(static_cast<size_t>(nb));
    for (int b = 0; b < nb; ++b) {
        const float f = centres[size_t(b)];
        int i = 0; while (i < 8 && f > kAnchorHz[i + 1]) ++i;
        const float t = std::clamp(std::log2(f / kAnchorHz[i]) / std::log2(kAnchorHz[i + 1] / kAnchorHz[i]), 0.0f, 1.0f);
        T[size_t(b)] = prof.target[i] + t * (prof.target[i + 1] - prof.target[i]);
    }
    std::vector<float> diff;
    for (int b = bandOf(100.0f); b <= bandOf(10000.0f); ++b) diff.push_back(S1[size_t(b)] - T[size_t(b)]);
    const float offset = percentile(diff, 0.5f);
    std::vector<float> D(static_cast<size_t>(nb));
    for (int b = 0; b < nb; ++b) D[size_t(b)] = S1[size_t(b)] - T[size_t(b)] - offset;
    {   // how far the whole balance is from the profile (the GUI warns when the source type may be wrong)
        std::vector<float> a; for (int b = bandOf(100.0f); b <= bandOf(10000.0f); ++b) a.push_back(std::abs(D[size_t(b)]));
        mismatch = percentile(a, 0.5f);
    }

    const float f0lo = prof.pitched ? lowF0() : 0.0f, f0med = prof.pitched ? medianF0() : 0.0f;

    // 1) low cut
    float hpf = 0.0f;
    if (prof.hpfHz > 0.0f) {
        hpf = prof.hpfHz;
        if (f0lo > 0.0f) hpf = std::clamp(0.75f * f0lo, 30.0f, prof.hpfHz);
        // only when there is something below it worth removing (rumble, handling, spill)
        double below = 0, total = 0;
        for (int b = 0; b < nb; ++b) { const double p = std::pow(10.0, L[size_t(b)] / 10.0); total += p; if (centres[size_t(b)] < hpf) below += p; }
        const float rel = float(10.0 * std::log10(std::max(1e-30, below / std::max(1e-30, total))));
        if (rel > -45.0f) {
            Suggestion s; s.kind = SuggestionKind::LowCut; s.freq = std::round(hpf); s.q = 0.71f; s.slopeDbPerOct = 12;
            s.severity = 2.0f + std::max(0.0f, rel + 45.0f) * 0.05f; s.title = "Low cut";
            s.reason = f0lo > 0.0f ? "Below the lowest note (about " + fmtHz(f0lo) + ") there is only rumble and handling noise: a gentle low cut at " + fmtHz(hpf) + " cleans it up."
                                   : "A " + src + " needs little below " + fmtHz(hpf) + ": a gentle low cut removes rumble and leaves room for bass and kick.";
            out.push_back(s);
        }
    }

    // 2) narrow resonances: peaks of the LTAS over a running median (+-1 octave; a narrow peak does not lift a
    //    median, unlike a mean). A real resonance (room, body, microphone) is there all the time, so the peak must
    //    show in >= 75 % of ~2 s segments; held notes of a song change with the chords and do not.
    //    (Per-frame tests fail for voices: each frame is a comb of harmonics.)
    float maxL = -300.0f; for (auto& f : frames) maxL = std::max(maxL, f.levelDb);
    const float gate = std::max(-60.0f, maxL - 30.0f);
    const auto M = medianDb(L, kBandsPerOct);
    std::vector<std::vector<float>> seg;          // per segment: LTAS minus its own running median
    {
        const int perSeg = std::max(1, int(std::lround(2.0 * fs / hop)));
        std::vector<double> acc(size_t(nb), 0.0); int cnt = 0;
        auto flush = [&] {
            if (cnt == 0) return;
            std::vector<float> l(static_cast<size_t>(nb));
            for (int b = 0; b < nb; ++b) l[size_t(b)] = float(10.0 * std::log10(std::max(1e-30, acc[size_t(b)] / cnt)));
            const auto m = medianDb(l, kBandsPerOct);
            for (int b = 0; b < nb; ++b) l[size_t(b)] -= m[size_t(b)];
            seg.push_back(std::move(l)); std::fill(acc.begin(), acc.end(), 0.0); cnt = 0;
        };
        for (auto& f : frames) {
            if (f.levelDb < gate) continue;
            for (int b = 0; b < nb; ++b) acc[size_t(b)] += std::pow(10.0, f.bandDb[size_t(b)] / 10.0);
            if (++cnt == perSeg) flush();
        }
        if (cnt * 2 >= perSeg || seg.empty()) flush();
    }
    // a steady pitch makes harmonic peaks: those are the note, not the room or the instrument body
    bool steadyPitch = false;
    if (f0med > 0.0f) {
        std::vector<float> v; for (auto& f : frames) if (f.f0 > 0) v.push_back(f.f0);
        steadyPitch = percentile(v, 0.75f) / std::max(1.0f, percentile(v, 0.25f)) < 1.03f;
    }
    // A melody in a key comes back to the same notes all the time, and chords / harmonies add their thirds and fifths, so
    // the harmonics of the music look "persistent" in the long-term spectrum (a per-frame "harmonic on the peak?" test does
    // not separate them: reverb and harmonies keep notes sounding). Singing that stays on the equal-tempered pitches (the
    // pitch track clusters on semitones, with the performer's overall tuning) is music: a narrow peak on a semitone is a
    // note. Speech does not cluster, so there every narrow peak is still checked as a possible resonance.
    float tuneCents = 0.0f; bool sungInTune = false; std::array<double, 12> pcShare {};
    if (prof.pitched && type != SourceType::Speech) {
        double sx = 0, sy = 0; int n = 0;
        for (auto& fr : frames) if (fr.f0 > 0.0f && fr.levelDb >= gate) {
            const double ph = 2.0 * M_PI * 1200.0 * std::log2(fr.f0 / 440.0) / 100.0;
            sx += std::cos(ph); sy += std::sin(ph); ++n;
        }
        if (n >= 20) {
            const double r = std::sqrt(sx * sx + sy * sy) / n;            // 1: every frame on a semitone, ~0: no relation to the scale
            tuneCents = float(100.0 * std::atan2(sy, sx) / (2.0 * M_PI));
            sungInTune = r >= kInTuneClustering;
            for (auto& fr : frames) if (fr.f0 > 0.0f && fr.levelDb >= gate) {   // how often each pitch class is sung
                const double c = 1200.0 * std::log2(fr.f0 / 440.0) - tuneCents;
                pcShare[size_t(((int(std::lround(c / 100.0)) % 12) + 12) % 12)] += 1.0 / n;
            }
        }
    }
    // a note peak: on a semitone (+-25 cents: the low harmonics of any note, chord tones), or on a higher harmonic (7th ...
    // 16th, which lie off the semitone grid, e.g. the 11th by 49 cents) of a pitch that is sung often (+-15 cents)
    auto isNotePeak = [&](float f) {
        if (!sungInTune) return false;
        const double c = 1200.0 * std::log2(f / 440.0) - tuneCents;
        if (std::abs(c - 100.0 * std::round(c / 100.0)) <= 25.0) return true;
        for (int pc = 0; pc < 12; ++pc) {
            if (pcShare[size_t(pc)] < 0.15) continue;
            for (int k = 7; k <= 15; k += 2) {                       // odd harmonics; the even ones are octaves of lower ones
                const double d = c - 100.0 * pc - 1200.0 * std::log2(double(k));
                if (std::abs(d - 1200.0 * std::round(d / 1200.0)) <= 15.0) return true;
            }
        }
        return false;
    };
    struct Peak { int b; float excess, q; };
    std::vector<Peak> peaks;
    const int bLo = bandOf(std::max(120.0f, hpf * 1.5f)), bHi = bandOf(10000.0f);
    auto E = [&](int b) { return L[size_t(b)] - M[size_t(b)]; };
    for (int b = std::max(1, bLo); b < std::min(nb - 1, bHi); ++b) {
        const float e = E(b);
        if (e < kResonanceDb || e < E(b - 1) || e < E(b + 1)) continue;
        int present = 0;
        for (auto& sg : seg) { float m = -99.0f; for (int k = std::max(0, b - 1); k <= std::min(nb - 1, b + 1); ++k) m = std::max(m, sg[size_t(k)]); if (m >= 0.5f * e) ++present; }
        if (float(present) < 0.75f * float(seg.size())) continue;   // not persistent (notes, single events)
        const float f = centres[size_t(b)];
        if (steadyPitch) { const float h = f / f0med; if (std::abs(h - std::round(h)) * f0med < f * 0.03f) continue; }
        if (f0med > 0.0f && f < 2.5f * f0med) continue;             // voice: fundamental / first harmonics, not a resonance
        if (prof.pitched && isNotePeak(f)) continue;                // the sung / played notes, not the room or the microphone
        if ((type == SourceType::Kick || type == SourceType::Snare) && f < 400.0f) continue;   // the drum's own tone
        if (prof.tonal) {                                             // music: a peak on a note pitch is the music itself
            const float cents = 1200.0f * std::log2(f / 440.0f);
            if (std::abs(cents - 100.0f * std::round(cents / 100.0f)) < 20.0f) continue;
        }
        int l = b, r = b;   // -3 dB width of the excess
        while (l > 0 && E(l) > e - 3.0f) --l;
        while (r < nb - 1 && E(r) > e - 3.0f) ++r;
        const float bwOct = std::max(1.0f, float(r - l)) / kBandsPerOct;
        if (bwOct > 0.5f) continue;                                  // broad: handled by the regions below
        peaks.push_back({ b, e, std::clamp(1.41f / bwOct, 3.0f, 12.0f) });
    }
    // the ear is most sensitive between 1 and 5 kHz: rank resonances there higher
    auto weight = [](float f) { return f > 1000.0f && f < 5000.0f ? 1.3f : (f < 250.0f ? 0.8f : 1.0f); };
    std::sort(peaks.begin(), peaks.end(), [&](const Peak& a, const Peak& b) { return a.excess * weight(centres[size_t(a.b)]) > b.excess * weight(centres[size_t(b.b)]); });
    // at most two, and moderate: a narrow cut deeper than ~6 dB (4 dB on a full mix) is rarely needed and easy to overdo
    const float maxCut = type == SourceType::FullMix ? 4.0f : 6.0f;
    for (size_t i = 0; i < std::min<size_t>(2, peaks.size()); ++i) {
        const auto& p = peaks[i]; const float f = centres[size_t(p.b)];
        Suggestion s; s.kind = SuggestionKind::Bell; s.freq = f; s.q = std::min(p.q, 10.0f); s.gainDb = -std::min(maxCut, 0.65f * p.excess);
        s.severity = p.excess * weight(f); s.title = "Resonance";
        s.reason = "A narrow peak at " + fmtHz(f) + " stands " + fmtDb(p.excess) + " above its surroundings throughout the passage"
                   + (f > 1500.0f ? ": it tends to sound sharp or whistly." : f < 500.0f ? ": it tends to boom or ring." : ": it tends to sound nasal or honky.");
        out.push_back(s);
    }

    // 3) broad regions against the profile. Two conditions, so a recording that is just tilted differently from
    //    the profile (darker / brighter overall) does not trigger region cuts: above the profile (D) AND a local
    //    bump against its flanks (Dl = D minus a straight line fitted to D 0.75 ... 2 octaves to either side, so the
    //    bump itself does not lift its own reference and an overall tilt cancels); boosts need a local dip.
    std::vector<float> Dl(static_cast<size_t>(nb));
    for (int b = 0; b < nb; ++b) {
        double sx = 0, sy = 0, sxx = 0, sxy = 0; int n = 0;
        for (int k = b - 48; k <= b + 48; ++k) {
            if (k < 0 || k >= nb || std::abs(k - b) < 18) continue;
            const double x = k - b, y = D[size_t(k)]; sx += x; sy += y; sxx += x * x; sxy += x * y; ++n;
        }
        if (n < 8) { Dl[size_t(b)] = 0.0f; continue; }
        const double den = n * sxx - sx * sx, slope = std::abs(den) > 1e-9 ? (n * sxy - sx * sy) / den : 0.0, icpt = (sy - slope * sx) / n;
        Dl[size_t(b)] = D[size_t(b)] - float(icpt);   // line value at x = 0 (the band itself)
    }
    struct Region { const char* title; float lo, hi, cutAt, boostAt, q; const char* cutWhy; const char* boostWhy; };
    const Region regions[] = {
        { "Muddy",      150,   450, 3.0f, -99.0f, 1.0f, "sounds muddy or woolly",          "" },
        { "Boxy",       450,  1100, 3.0f, -99.0f, 1.3f, "sounds boxy or hollow",           "" },
        { "Harsh",     2000,  5000, 2.5f,  -4.0f, 1.4f, "can sound harsh and tiring",      "lacks presence and clarity" },
        { prof.sibilant ? "Sibilance" : "Fizzy", 5000, 10000, 3.0f, -99.0f, 2.0f,
          prof.sibilant ? "has strong sibilance (a de-esser such as Ess handles single S sounds better)" : "sounds fizzy or brittle", "" },
    };
    for (auto& rg : regions) {
        const int a = bandOf(rg.lo), z = bandOf(rg.hi);
        if (centres[size_t(z)] < rg.hi * 0.9f) continue;            // region above the recording's bandwidth
        // the strongest local bump (for a cut) and dip (for a boost) inside the region
        int bu = a, di = a;
        for (int b = a; b <= z; ++b) { if (Dl[size_t(b)] > Dl[size_t(bu)]) bu = b; if (Dl[size_t(b)] < Dl[size_t(di)]) di = b; }
        // cut: a local bump above the profile, or a clear excess over the profile on its own
        int hi = a; for (int b = a; b <= z; ++b) if (D[size_t(b)] > D[size_t(hi)]) hi = b;
        const bool bump = Dl[size_t(bu)] >= kLocalBumpDb && D[size_t(bu)] >= rg.cutAt;
        const bool cut = bump || D[size_t(hi)] >= rg.cutAt + kClearExcessDb;
        const bool boost = !cut && Dl[size_t(di)] <= -kLocalBumpDb && D[size_t(di)] <= rg.boostAt;
        if (!cut && !boost) continue;
        const int wb = cut ? (bump ? bu : hi) : di; const float worst = D[size_t(wb)];
        // centre on the local extreme of the finer smoothing (more precise than the 1-octave curve)
        int cb = wb; for (int b = std::max(a, wb - 6); b <= std::min(z, wb + 6); ++b)
            if (cut ? S3[size_t(b)] - T[size_t(b)] > S3[size_t(cb)] - T[size_t(cb)] : S3[size_t(b)] - T[size_t(b)] < S3[size_t(cb)] - T[size_t(cb)]) cb = b;
        const float f = centres[size_t(cb)];
        if (std::any_of(out.begin(), out.end(), [&](const Suggestion& s) { return s.kind == SuggestionKind::Bell && std::abs(std::log2(s.freq / f)) < 1.0f / 3.0f; }))
            continue;   // a resonance there already explains it
        if (cut) {
            Suggestion s; s.kind = SuggestionKind::Bell; s.freq = f; s.q = rg.q; s.gainDb = -std::min(type == SourceType::FullMix ? 4.0f : 5.0f, 0.5f * worst);   // half the excess, moderate
            s.severity = worst * (rg.lo >= 2000 ? 1.2f : 1.0f); s.title = rg.title;
            s.reason = fmtHz(rg.lo) + " to " + fmtHz(rg.hi) + " is " + fmtDb(worst) + " above the usual balance for a " + src + " and " + rg.cutWhy + ".";
            out.push_back(s);
        } else {
            Suggestion s; s.kind = SuggestionKind::Bell; s.freq = f; s.q = 0.9f; s.gainDb = std::min(3.0f, -0.5f * worst);
            s.severity = -worst * 0.6f; s.title = "Presence";
            s.reason = fmtHz(rg.lo) + " to " + fmtHz(rg.hi) + " is " + fmtDb(-worst) + " below the usual balance for a " + src + ": it " + rg.boostWhy + ".";
            out.push_back(s);
        }
    }
    // 4) air: a missing (or exaggerated) top end as a gentle high shelf
    {
        float m = 0; int c = 0;
        if (centres.back() >= 15000.0f)   // only when the recording has a top octave at all (not for 32 kHz and below)
            for (int b = bandOf(10000.0f); b <= bandOf(16000.0f); ++b) { m += D[size_t(b)]; ++c; }
        m = c > 0 ? m / float(c) : 0.0f;
        if (c > 0 && ((prof.airWanted && m <= -6.0f) || m >= 5.0f)) {
            Suggestion s; s.kind = SuggestionKind::HighShelf; s.freq = 10000.0f; s.q = 0.71f;
            s.gainDb = m < 0 ? std::min(3.0f, -0.4f * m) : -std::min(4.0f, 0.5f * m);
            s.severity = std::abs(m) * 0.5f; s.title = m < 0 ? "Air" : "Too bright";
            s.reason = m < 0 ? "The top octave is " + fmtDb(-m) + " below the usual balance for a " + src + ": a gentle shelf adds air and openness."
                             : "The top octave is " + fmtDb(m) + " above the usual balance for a " + src + ": a gentle shelf takes the edge off.";
            out.push_back(s);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Suggestion& a, const Suggestion& b) {
        if ((a.kind == SuggestionKind::LowCut) != (b.kind == SuggestionKind::LowCut)) return a.kind == SuggestionKind::LowCut;   // low cut first
        return a.severity > b.severity; });
    if (out.size() > kMaxSuggestions) out.resize(kMaxSuggestions);
    return out;
}
} // namespace peq::assist
