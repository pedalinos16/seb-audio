#include "DynAssist.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace peq::assist {
const float kDynRegionEdgeHz[kDynRegions + 1] = { 20, 80, 200, 500, 1200, 3000, 6000, 12000, 20000 };

namespace {
constexpr float kSilenceDb = -60.0f;

float percentile(std::vector<float> v, float p) {
    if (v.empty()) return -200.0f;
    std::sort(v.begin(), v.end());
    return v[size_t(std::clamp(p, 0.0f, 1.0f) * float(v.size() - 1) + 0.5f)];
}
float toDb(double ms) { return float(10.0 * std::log10(std::max(1e-20, ms))); }
std::string fmt(const char* f, double a, double b = 0.0) { char s[64]; std::snprintf(s, sizeof s, f, a, b); return s; }
std::string fmtHz(float f) { return f >= 1000.0f ? fmt(f >= 10000.0f ? "%.0f kHz" : "%.1f kHz", f / 1000.0) : fmt("%.0f Hz", f); }
ParamChange pc(const char* id, float v, std::string text) { return { id, v, std::move(text) }; }
ParamChange pcDb(const char* id, float v, const char* unit = "dB") { return pc(id, v, fmt("%.1f ", v) + unit); }

// ----------------------------------------------------------------------------- Press
const char* const kPressStyles[14] = { "Clean", "Classic", "Opto", "Vocal", "Mastering", "Bus", "Punch", "Pumping", "Versatile",
                                       "Smooth", "Op-El", "Vari-Mu", "Upward", "TTM" };
// typical starting point per source: style, gain reduction on the loud passages (dB), ratio, attack (ms), release (ms), knee (dB)
struct PressProfile { const char* name; int style; float gr, ratio, attackMs, releaseMs, kneeDb; bool autoRelease; };
const PressProfile kPress[] = {
    { "Lead Vocal",         3, 5.0f, 3.0f,  8.0f, 120.0f,  8.0f, false },
    { "Backing Vocals",     0, 4.0f, 3.0f, 10.0f, 150.0f,  8.0f, false },
    { "Speech / Podcast",   0, 5.0f, 3.5f,  8.0f, 120.0f,  8.0f, false },
    { "Acoustic Guitar",    2, 3.0f, 3.0f, 15.0f, 250.0f, 10.0f, false },
    { "Electric Guitar",    6, 4.0f, 4.0f, 12.0f, 150.0f,  6.0f, false },
    { "Bass",               1, 4.0f, 3.0f, 25.0f, 200.0f,  8.0f, false },
    { "Drums (bus)",        6, 4.0f, 4.0f, 25.0f, 100.0f,  4.0f, false },
    { "Piano / Keys",       2, 3.0f, 2.5f, 20.0f, 300.0f, 10.0f, false },
    { "Synth / Pad",        9, 2.0f, 2.0f, 30.0f, 400.0f, 10.0f, false },
    { "Full Mix / Bus",     5, 2.0f, 2.0f, 30.0f, 200.0f,  8.0f, true  },
};
constexpr int kNumPress = int(sizeof(kPress) / sizeof(kPress[0]));

// ----------------------------------------------------------------------------- Ceiling
struct Destination { const char* name; float lufs, ceilingDb; int oversampling; bool dither16; bool safe; bool louder; };
const Destination kDest[] = {
    { "Streaming (-14 LUFS)",    -14.0f, -1.0f, 2, false, false, false },
    { "Loud master (-10 LUFS)",  -10.0f, -1.0f, 2, false, false, true  },
    { "Club / EDM (-8 LUFS)",     -8.0f, -0.5f, 3, false, false, true  },
    { "CD / 16 bit (-11 LUFS)",  -11.0f, -0.3f, 2, true,  false, false },
    { "Broadcast (-23 LUFS)",    -23.0f, -2.0f, 2, false, true,  false },
    { "Keep dynamics (-16 LUFS)", -16.0f, -1.0f, 2, false, false, false },
};
constexpr int kNumDest = int(sizeof(kDest) / sizeof(kDest[0]));
// loudness the limiting costs per dB of peak reduction (BS.1770, measured on five full mixes with the real plug-in: 0.20 - 0.25)
constexpr float kCeilingLossPerDb = 0.22f;
const char* const kCeilingStyles[8] = { "Transparent", "Punchy", "Dynamic", "Allround", "Aggressive", "Modern", "Bus", "Safe" };

// ----------------------------------------------------------------------------- Bands
// split of the eight regions into plug-in bands: the first region of each band (and kDynRegions as the end)
// minSpreadDb: how far a range's loud moments must stand above its usual balance (dB, 95th percentile - median, ~0.4 s)
struct BandsSource { const char* name; std::vector<int> start; float minSpreadDb; };
const BandsSource kBandsSrc[] = {
    { "Full mix (mastering)", { 0, 2, 4, 6, 8 }, 5.0f },
    { "Drum bus",             { 0, 2, 5, 8 },    6.0f },
    { "Vocal",                { 0, 2, 5, 6, 8 }, 6.0f },
    { "Bass",                 { 0, 1, 3, 8 },    6.0f },
    { "Guitar",               { 0, 2, 5, 8 },    6.0f },
    { "Keys / Synth",         { 0, 2, 4, 8 },    6.0f },
};
// level the Bands detector reads above the ~0.4 s mean square of a range (short peaks); fitted with the real plug-in
constexpr float kBandsDetectorDb = 3.0f;
constexpr int kNumBandsSrc = int(sizeof(kBandsSrc) / sizeof(kBandsSrc[0]));

// ----------------------------------------------------------------------------- Calm
// The resonance search of the EQ assist (docs/MIX_ASSIST.md: running-median reference, persistence, sung / played notes
// are not resonances), turned into nodes of Calm's depth curve: more depth where something rings or sticks out, so Calm
// reduces it there while it does - instead of a static cut. Depth bands 3-8; the panel puts each node on a free band.
struct CalmSource { const char* name; SourceType type; };
const CalmSource kCalmSrc[] = {
    { "Lead Vocal (male)", SourceType::LeadVocalMale }, { "Lead Vocal (female)", SourceType::LeadVocalFemale },
    { "Backing Vocals", SourceType::BackingVocals }, { "Speech / Podcast", SourceType::Speech },
    { "Acoustic Guitar", SourceType::AcousticGuitar }, { "Electric Guitar", SourceType::ElectricGuitar },
    { "Piano / Keys", SourceType::Piano }, { "Synth / Pad", SourceType::SynthPad },
    { "Drum Overheads", SourceType::DrumOverheads }, { "Full Mix / Bus", SourceType::FullMix },
};
constexpr int kNumCalmSrc = int(sizeof(kCalmSrc) / sizeof(kCalmSrc[0]));
} // namespace

// ----------------------------------------------------------------------------- learner
int DynLearner::sourceCount(DynPlugin p) {
    return p == DynPlugin::Press ? kNumPress : p == DynPlugin::Ceiling ? kNumDest : p == DynPlugin::Calm ? kNumCalmSrc : kNumBandsSrc;
}
const char* DynLearner::sourceName(DynPlugin p, int i) {
    i = std::clamp(i, 0, sourceCount(p) - 1);
    return p == DynPlugin::Press ? kPress[i].name : p == DynPlugin::Ceiling ? kDest[i].name : p == DynPlugin::Calm ? kCalmSrc[i].name : kBandsSrc[i].name;
}
std::string DynLearner::sourceHint(DynPlugin p, int i) {
    i = std::clamp(i, 0, sourceCount(p) - 1);
    if (p == DynPlugin::Press) {
        const auto& x = kPress[i];
        return std::string(x.name) + ": starts from style " + kPressStyles[x.style] + ", about " + fmt("%.0f dB", x.gr) +
               " off the loud passages, ratio " + fmt("%.1f:1", x.ratio) + ", attack " + fmt("%.0f ms", x.attackMs) + ", " +
               (x.autoRelease ? std::string("auto release") : "release " + fmt("%.0f ms", x.releaseMs)) + "; adjusted to how dynamic the material is.";
    }
    if (p == DynPlugin::Ceiling) {
        const auto& d = kDest[i];
        return std::string(d.name) + ": gain towards " + fmt("%.0f LUFS", d.lufs) + " integrated, ceiling " + fmt("%.1f dBTP", d.ceilingDb) +
               ", true peak on" + (d.dither16 ? ", dither for 16 bit" : "") + (d.safe ? ", the Safe style" : "") +
               "; the gain is capped so the limiter does not have to take off too much.";
    }
    if (p == DynPlugin::Calm)
        return std::string(kCalmSrc[i].name) + ": looks for narrow peaks that ring through the passage and for harsh, sibilant or boxy "
               "ranges, compared with a typical " + kCalmSrc[i].name + "; sung or played notes are not treated as resonances. Each finding "
               "becomes a node of the depth curve (more depth there), placed on a free band.";
    const auto& b = kBandsSrc[i];
    std::string ranges;
    for (size_t k = 0; k + 1 < b.start.size(); ++k)
        ranges += (k ? ", " : "") + fmtHz(kDynRegionEdgeHz[b.start[k]]) + " - " + fmtHz(kDynRegionEdgeHz[b.start[k + 1]]);
    return std::string(b.name) + ": ranges " + ranges + ". A range gets a band when its loud moments stand at least " + fmt("%.0f dB", b.minSpreadDb) +
           " above its usual balance against the whole; at most two, gentle settings.";
}
const char* DynLearner::defaultSourceHint(DynPlugin p) {
    return p == DynPlugin::Ceiling ? "Where is the master going?" : "What is on this track?";
}

void DynLearner::prepare(double sampleRate, int channels) {
    fs = sampleRate > 0 ? sampleRate : 48000.0; ch = channels >= 2 ? 2 : 1;
    blockLen = std::max(1, int(std::lround(fs * 0.01)));
    loud = std::make_unique<peq::LoudnessMeter>(); loud->prepare(fs, ch);
    sl.assign(4096, 0.0f); sr.assign(4096, 0.0f);
    fftN = fs > 64000.0 ? 8192 : 4096; fftHop = fftN / 2;
    fft = std::make_unique<peq::FFT>(fftN == 8192 ? 13 : 12);
    window.resize(size_t(fftN)); ring.assign(size_t(fftN), 0.0f); work.resize(size_t(fftN));
    windowSq = 0;
    for (int i = 0; i < fftN; ++i) { const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * i / fftN); window[size_t(i)] = float(w); windowSq += w * w; }
    const double top = std::min<double>(kDynRegionEdgeHz[kDynRegions], fs * 0.45);
    for (int r = 0; r <= kDynRegions; ++r)
        regionBin[size_t(r)] = std::clamp(int(std::lround(std::min<double>(kDynRegionEdgeHz[r], top) * fftN / fs)), 1, fftN / 2 - 1);
    spec = std::make_unique<Learner>(); spec->prepare(fs);
    reset();
}

void DynLearner::reset() {
    if (loud) loud->reset();
    active.clear(); regions.clear();
    if (spec) spec->reset();
    accSq = 0; accPeak = 0; accN = 0; sumMs = 0; maxPeak = 0; fftFill = 0;
    std::fill(ring.begin(), ring.end(), 0.0f);
}

void DynLearner::pushStereo(const float* x, int frames) {
    if (!loud) prepare(fs, ch);
    for (int o = 0; o < frames; o += int(sl.size())) {
        const int n = std::min<int>(int(sl.size()), frames - o);
        for (int i = 0; i < n; ++i) { sl[size_t(i)] = x[2 * (o + i)]; sr[size_t(i)] = ch == 2 ? x[2 * (o + i) + 1] : 0.0f; }
        const float* ptr[2] = { sl.data(), sr.data() };
        loud->processAny<float>(ptr, ch, n);
        if (spec) {   // mono sum for the spectral analysis (Calm)
            sm.resize(sl.size());
            for (int i = 0; i < n; ++i) sm[size_t(i)] = ch == 2 ? 0.5f * (sl[size_t(i)] + sr[size_t(i)]) : sl[size_t(i)];
            spec->push(sm.data(), n);
        }
        for (int i = 0; i < n; ++i) {
            const float m = ch == 2 ? 0.5f * (sl[size_t(i)] + sr[size_t(i)]) : sl[size_t(i)];
            accSq += double(m) * m; accPeak = std::max(accPeak, std::max(std::abs(sl[size_t(i)]), ch == 2 ? std::abs(sr[size_t(i)]) : 0.0f));
            if (++accN == blockLen) block10ms();
            ring[size_t(fftFill++)] = m;
            if (fftFill == fftN) { fftFrame(); std::copy(ring.begin() + fftHop, ring.end(), ring.begin()); fftFill = fftN - fftHop; }
        }
    }
}

void DynLearner::block10ms() {
    const double ms = accSq / std::max(1, accN);
    const float rms = toDb(ms), pk = accPeak > 0 ? 20.0f * std::log10(accPeak) : -200.0f;
    if (rms > kSilenceDb) { active.push_back({ rms, pk }); sumMs += ms; maxPeak = std::max(maxPeak, accPeak); }
    accSq = 0; accPeak = 0; accN = 0;
}

void DynLearner::fftFrame() {
    double e = 0; for (float v : ring) e += double(v) * v;
    if (toDb(e / fftN) < kSilenceDb) return;
    for (int i = 0; i < fftN; ++i) work[size_t(i)] = { double(ring[size_t(i)]) * window[size_t(i)], 0.0 };
    fft->forward(work.data());
    std::array<float, kDynRegions> r {};
    for (int g = 0; g < kDynRegions; ++g) {
        double s = 0; for (int k = regionBin[size_t(g)]; k < regionBin[size_t(g) + 1]; ++k) s += std::norm(work[size_t(k)]);
        r[size_t(g)] = float(2.0 * s / (double(fftN) * windowSq));   // mean square of the part of the signal in this region
    }
    regions.push_back(r);
}

DynStats DynLearner::stats() const {
    DynStats s; s.activeSeconds = activeSeconds();
    if (active.empty()) return s;
    std::vector<float> l50;   // 50 ms RMS over five consecutive active blocks
    for (size_t i = 0; i + 5 <= active.size(); i += 5) {
        double ms = 0; for (size_t k = 0; k < 5; ++k) ms += std::pow(10.0, active[i + k].rmsDb / 10.0);
        l50.push_back(toDb(ms / 5.0));
    }
    s.rmsP10 = percentile(l50, 0.10f); s.rmsP50 = percentile(l50, 0.50f); s.rmsP90 = percentile(l50, 0.90f); s.rmsP99 = percentile(l50, 0.99f);
    s.peakDb = maxPeak > 0 ? 20.0f * std::log10(maxPeak) : -200.0f;
    s.truePeakDb = std::max(s.peakDb, float(loud ? loud->truePeakDb.load() : -200.0));
    s.crestDb = s.peakDb - toDb(sumMs / double(active.size()));
    int steps = 0;
    for (size_t i = 5; i < active.size(); ++i) {
        float prev = -200.0f; for (size_t k = i - 5; k < i; ++k) prev = std::max(prev, active[k].peakDb);
        if (active[i].peakDb > -40.0f && active[i].peakDb >= prev + 6.0f) { ++steps; i += 4; }   // one event per burst
    }
    s.transientsPerSecond = float(steps) / float(std::max(1.0, s.activeSeconds));
    if (loud) { s.integratedLufs = float(loud->integratedNow()); s.loudnessRange = float(loud->rangeNow()); }
    return s;
}

// ----------------------------------------------------------------------------- proposals
namespace {
// how far above the 50 ms RMS of the loud passages each style's detector reads (dB), fitted so that the real plug-in takes off
// what the proposal says (measured on vocals, speech, drums, piano and mixes; styles not measured get the middle value)
float pressDetectorDb(int style) {
    switch (style) {
        case 3: return 7.5f;   // Vocal (measured on three a cappella singers: 6.8 ... 9.0)
        case 0: return 2.6f;   // Clean (speech)
        case 2: return 2.7f;   // Opto (piano)
        case 6: return 3.0f;   // Punch (drum + bass)
        case 5: return 4.4f;   // Bus (two full mixes: 3.8, 5.0)
        default: return 3.5f;
    }
}

std::vector<DynSuggestion> pressProposals(const DynStats& st, int source) {
    std::vector<DynSuggestion> out;
    const auto& pf = kPress[std::clamp(source, 0, kNumPress - 1)];
    const float dr = st.dynamicRangeDb();
    if (dr < 3.0f && st.rmsP99 - st.rmsP50 < 3.0f) return out;   // already even: nothing to compress
    // how much to take off the loud passages: the profile's amount, but not more than the material really varies
    const float grMax = (st.rmsP99 - st.rmsP50) * 0.6f + 1.0f;
    const float gr = std::clamp(std::min(pf.gr, grMax), 1.0f, 8.0f);
    float ratio = pf.ratio * (dr > 20.0f ? 1.3f : dr < 8.0f ? 0.8f : 1.0f);
    ratio = std::clamp(std::round(ratio * 10.0f) / 10.0f, 1.5f, 8.0f);
    // hard-knee gain reduction GR = (L - T) (1 - 1/R) on the loud level L -> threshold. The styles' detectors read short peaks
    // above the 50 ms RMS that L is measured with: without this offset the real plug-in took 1.6 - 2.3 x the intended amount
    // off the loud passages (tools/assist/eval_press_ceiling.py, real recordings rendered by the real plug-in).
    const float thr = std::clamp(std::round((st.rmsP90 + pressDetectorDb(pf.style) - gr * ratio / (ratio - 1.0f)) * 2.0f) / 2.0f, -60.0f, 0.0f);
    const bool percussive = st.crestDb > 18.0f || st.transientsPerSecond > 4.0f;
    const bool sustained = st.crestDb < 10.0f && st.transientsPerSecond < 1.0f;
    float attack = pf.attackMs * (percussive ? 1.5f : sustained ? 0.7f : 1.0f);
    float release = pf.releaseMs * (st.transientsPerSecond > 4.0f ? 0.7f : st.transientsPerSecond < 1.0f ? 1.3f : 1.0f);
    attack = std::clamp(std::round(attack * 10.0f) / 10.0f, 0.5f, 60.0f); release = std::clamp(std::round(release), 20.0f, 800.0f);

    DynSuggestion a; a.title = "Style";
    a.changes = { pc("style", float(pf.style), kPressStyles[pf.style]) };
    a.reason = std::string("The ") + kPressStyles[pf.style] + " style suits " + pf.name + ": " +
               (pf.style == 3 ? "it brings a lead voice forward and works mostly through the threshold." :
                pf.style == 6 ? "traditional feedback compression that keeps punch." :
                pf.style == 5 ? "glue for a mix, it breathes." :
                pf.style == 2 ? "slow, soft and fairly linear." :
                pf.style == 1 ? "vintage feedback compression, very program dependent." :
                pf.style == 9 ? "smooth at all times, with low ratio and long times." : "all-round, low distortion.");
    out.push_back(a);

    DynSuggestion b; b.title = "Threshold and ratio";
    b.changes = { pcDb("threshold", thr), pc("ratio", ratio, fmt("%.1f:1", ratio)), pcDb("knee", pf.kneeDb) };
    b.reason = "The loud passages sit around " + fmt("%.0f dB", st.rmsP90) + " (50 ms RMS), the quiet ones around " + fmt("%.0f dB", st.rmsP10) +
               ". This takes about " + fmt("%.0f dB", gr) + " off the loud passages" +
               (dr > 20.0f ? " with a higher ratio because the level varies a lot." : dr < 8.0f ? " with a lower ratio because the level is already fairly even." : ".");
    out.push_back(b);

    DynSuggestion c; c.title = "Attack and release";
    c.changes = { pcDb("attack", attack, "ms") };
    if (pf.autoRelease) c.changes.push_back(pc("auto_release", 1.0f, "on"));
    else c.changes.push_back(pcDb("release", release, "ms"));
    c.reason = percussive ? "Many sharp transients (" + fmt("%.1f", st.transientsPerSecond) + " per second): a slower attack lets them through, the release is short so the compressor lets go between hits."
             : sustained ? "Sustained material with few transients: a faster attack and a longer release keep the level steady without pumping."
                         : "A middle course between catching peaks and keeping the natural attack.";
    out.push_back(c);

    DynSuggestion d; d.title = "Level";
    d.changes = { pc("auto_gain", 1.0f, "on") };
    d.reason = "Auto Gain makes up part of the level that the compression takes away, so you can compare with and without.";
    out.push_back(d);
    return out;
}

std::vector<DynSuggestion> ceilingProposals(const DynStats& st, int source) {
    std::vector<DynSuggestion> out;
    const auto& d = kDest[std::clamp(source, 0, kNumDest - 1)];
    if (st.integratedLufs < -69.0f || st.truePeakDb < -150.0f) return out;
    const float plr = st.truePeakDb - st.integratedLufs;                 // peak to loudness ratio of the input
    float gain = d.lufs - st.integratedLufs;
    DynSuggestion g; g.title = "Gain and output level";
    if (gain <= 0.0f) {
        g.changes = { pcDb("gain", 0.0f), pcDb("ceiling", d.ceilingDb) };
        g.reason = "The input is already at " + fmt("%.1f LUFS", st.integratedLufs) + ", louder than the target " + fmt("%.0f LUFS", d.lufs) +
                   ": no gain needed, the limiter only guards the ceiling. Lower the level before Ceiling if you want it quieter.";
    } else {
        const float maxReduction = d.louder ? 12.0f : 9.0f;
        float reduction = st.truePeakDb + gain - d.ceilingDb;
        std::string note;
        if (reduction > maxReduction) {
            gain = std::max(0.0f, maxReduction - (st.truePeakDb - d.ceilingDb)); reduction = maxReduction;
            note = " That would take " + fmt("%.0f dB", st.truePeakDb + (d.lufs - st.integratedLufs) - d.ceilingDb) + " off the peaks, which is more than sounds good: this only gets to about " +
                   fmt("%.1f LUFS", st.integratedLufs + gain) + ". A more dynamic mix gets louder more gracefully.";
        }
        // the limiting itself costs loudness (measured with the real plug-in: about 22 % of the peak reduction); add it back,
        // within the same limit on the peak reduction
        if (note.empty()) {
            const float extra = kCeilingLossPerDb * std::max(0.0f, reduction);
            gain = std::min(gain + extra, std::max(0.0f, maxReduction - (st.truePeakDb - d.ceilingDb)));
            reduction = st.truePeakDb + gain - d.ceilingDb;
        }
        gain = std::clamp(std::round(gain * 10.0f) / 10.0f, 0.0f, 30.0f);
        g.changes = { pcDb("gain", gain), pcDb("ceiling", d.ceilingDb) };
        g.reason = "Measured " + fmt("%.1f LUFS", st.integratedLufs) + " with peaks at " + fmt("%.1f dBTP", st.truePeakDb) + ". " + fmt("+%.1f dB", gain) +
                   " gets towards " + fmt("%.0f LUFS", d.lufs) + " and the limiter takes about " + fmt("%.0f dB", std::max(0.0f, reduction)) + " off the peaks." + note;
    }
    out.push_back(g);

    // how hard the limiter has to work decides the style
    const float red = std::max(0.0f, st.truePeakDb + std::max(0.0f, g.changes[0].value) - d.ceilingDb);
    int style = red <= 3.0f ? 0 : red <= 6.0f ? 5 : red <= 9.0f ? 3 : 4;
    if (d.louder && style < 3 && red > 3.0f) style = 3;
    if (plr >= 18.0f && red <= 6.0f) style = 2;
    if (d.safe) style = 7;
    DynSuggestion s; s.title = "Style";
    s.changes = { pc("style", float(style), kCeilingStyles[style]) };
    s.reason = std::string(kCeilingStyles[style]) + ": " +
               (style == 7 ? "avoids distortion at all times rather than maximum loudness." :
                style == 4 ? "near-clipping and loud; the limiter has to work hard here." :
                style == 3 ? "a balance between loudness and transparency for about " + fmt("%.0f dB", red) + " of limiting." :
                style == 2 ? "transient shaping before limiting suits this very dynamic material (peak to loudness " + fmt("%.0f dB", plr) + ")." :
                style == 5 ? "transparent all-purpose limiting for moderate limiting." : "clean and transparent: very little limiting is needed.");
    out.push_back(s);

    DynSuggestion t; t.title = "True peak";
    t.changes = { pc("true_peak", 1.0f, "on"), pc("oversampling", float(d.oversampling), fmt("%.0fx", double(1 << d.oversampling))) };
    t.reason = "True-peak limiting with oversampling keeps the inter-sample peaks under the ceiling after conversion or encoding.";
    out.push_back(t);

    if (d.dither16) {
        DynSuggestion r; r.title = "Dither";
        r.changes = { pc("dither", 1.0f, "16 bit"), pc("noise_shaping", 1.0f, "Moderate") };
        r.reason = "For a 16 bit file: dither at the very end of the chain avoids quantisation distortion in quiet passages.";
        out.push_back(r);
    }
    return out;
}

std::vector<DynSuggestion> bandsProposals(const DynStats&, const std::vector<std::array<float, kDynRegions>>& frames, int source) {
    std::vector<DynSuggestion> out;
    const auto& src = kBandsSrc[std::clamp(source, 0, kNumBandsSrc - 1)];
    if (frames.size() < 40) return out;
    // A multiband compressor evens out a range that *jumps out* of the balance now and then (a boomy note, harsh or sibilant
    // bursts) - not the overall level swing (a broadband compressor's job), not single hits (a drum bus alternates between
    // kick and cymbals every beat), and not dips (compression does not lift them). So, per range: its level relative to the
    // whole, smoothed over ~0.4 s, on the active material; proposed when its loud excursions (95th percentile) stand clearly
    // above its usual balance (median). Threshold so that only those excursions are compressed, gently (checked with the real
    // plug-in on real recordings: tools/assist/eval_bands_render.py).
    constexpr size_t kSmooth = 10;   // FFT frames (hop ~43 ms): ~0.43 s
    const size_t n = frames.size() - kSmooth + 1;
    std::vector<std::array<double, kDynRegions>> sm(n);
    for (size_t i = 0; i < n; ++i)
        for (int r = 0; r < kDynRegions; ++r) { double a = 0; for (size_t k = 0; k < kSmooth; ++k) a += frames[i + k][size_t(r)]; sm[i][size_t(r)] = a / kSmooth; }
    std::vector<float> total(n);
    for (size_t i = 0; i < n; ++i) { double t = 0; for (int r = 0; r < kDynRegions; ++r) t += sm[i][size_t(r)]; total[i] = toDb(t); }
    const float activeFrom = percentile(total, 0.95f) - 25.0f;
    struct Cand { size_t band; int r0, r1; float excursion, p50, p95; };
    std::vector<Cand> cands;
    for (size_t b = 0; b + 1 < src.start.size() && b < 6; ++b) {
        const int r0 = src.start[b], r1 = src.start[b + 1];
        std::vector<float> lvl, rel;
        for (size_t i = 0; i < n; ++i) {
            if (total[i] < activeFrom) continue;
            double e = 0; for (int r = r0; r < r1; ++r) e += sm[i][size_t(r)];
            lvl.push_back(toDb(e)); rel.push_back(lvl.back() - total[i]);
        }
        if (lvl.size() < 20) continue;
        const float relMed = percentile(rel, 0.5f), excursion = percentile(rel, 0.95f) - relMed;
        if (percentile(lvl, 0.9f) < -75.0f || relMed < -30.0f || excursion < src.minSpreadDb) continue;   // nothing there, or steady
        cands.push_back({ b, r0, r1, excursion, percentile(lvl, 0.5f), percentile(lvl, 0.95f) });
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& x, const Cand& y) { return x.excursion > y.excursion; });
    if (cands.size() > 2) cands.resize(2);                                  // the two ranges that jump out most
    std::sort(cands.begin(), cands.end(), [](const Cand& x, const Cand& y) { return x.band < y.band; });
    const bool mix = source == 0;
    for (const auto& c : cands) {
        const float loHz = kDynRegionEdgeHz[c.r0], hiHz = kDynRegionEdgeHz[c.r1];
        // gentle: about half the excursion off the loudest moments, 1.5..3 dB (mix 1..2.5 dB); low end at most 2:1
        const float gr = mix ? std::clamp(0.4f * c.excursion, 1.0f, 2.5f) : std::clamp(0.5f * c.excursion, 1.5f, 3.0f);
        float ratio = mix ? 1.8f : c.excursion >= 9.0f ? 3.0f : 2.0f;
        if (loHz < 200.0f) ratio = std::min(ratio, 2.0f);
        // the plug-in's detector reads short peaks above this ~0.4 s mean square: kBandsDetectorDb; never below the usual level
        const float detP95 = c.p95 + kBandsDetectorDb, detP50 = c.p50 + kBandsDetectorDb;
        const float floorAbove = loHz < 200.0f ? 4.0f : 2.0f;   // the low end carries the weight of a mix: only its swells
        const float thr = std::clamp(std::round(std::max(detP95 - gr * ratio / (ratio - 1.0f), detP50 + floorAbove) * 2.0f) / 2.0f, -80.0f, 0.0f);
        const float atk = loHz < 200.0f ? 40.0f : loHz < 1200.0f ? 25.0f : loHz < 6000.0f ? 12.0f : 5.0f;
        const float rel = loHz < 200.0f ? 300.0f : loHz < 1200.0f ? 200.0f : loHz < 6000.0f ? 140.0f : 90.0f;
        const std::string nm = "b" + std::to_string(c.band + 1) + "_";
        DynSuggestion s; s.title = "Band " + std::to_string(c.band + 1) + ": " + fmtHz(loHz) + " - " + fmtHz(hiHz);
        s.changes = { { nm + "on", 1.0f, "on" }, { nm + "lo", loHz, fmtHz(loHz) }, { nm + "hi", hiHz, fmtHz(hiHz) }, { nm + "mode", 0.0f, "Compress" },
                      { nm + "thresh", thr, fmt("%.1f dB", thr) }, { nm + "ratio", ratio, fmt("%.1f:1", ratio) },
                      { nm + "attack", atk, fmt("%.0f ms", atk) }, { nm + "release", rel, fmt("%.0f ms", rel) } };
        s.reason = "This range jumps out of the balance now and then: its loud moments stand " + fmt("%.0f dB", c.excursion) +
                   " above its usual level against the whole. A gentle " + fmt("%.1f:1", ratio) + " takes about " + fmt("%.1f dB", gr) +
                   " off those moments only and leaves the rest alone" +
                   (loHz < 200.0f ? ", slowly, so the low end keeps its weight." : hiHz > 6000.0f ? ", quickly, to tame the top." : ".");
        out.push_back(s);
    }
    return out;
}
} // namespace

namespace {
// Calm: findings of the EQ assist's analysis -> depth-curve nodes. Narrow resonances and the broad problem ranges that the EQ
// assist would cut (muddy, boxy, harsh, sibilant / fizzy); boosts, shelves and the low cut are not Calm's job. More depth where
// the EQ assist would cut more (resonance -6 dB -> about +7 dB depth), 2..8 dB; at most four nodes, the most severe first.
// Band ids "cw?_..." are placeholders: the panel puts each node on a free depth band (3-8) when it is applied.
std::vector<DynSuggestion> calmProposals(const Learner& spec, int source) {
    std::vector<DynSuggestion> out;
    const auto& src = kCalmSrc[std::clamp(source, 0, kNumCalmSrc - 1)];
    auto found = spec.analyse(src.type);
    std::vector<Suggestion> use;
    for (auto& s : found)
        if (s.kind == SuggestionKind::Bell && s.gainDb < 0.0f && s.title != "Low cut") use.push_back(s);
    std::stable_sort(use.begin(), use.end(), [](const Suggestion& a, const Suggestion& b) { return a.severity > b.severity; });
    if (use.size() > 4) use.resize(4);
    for (auto& s : use) {
        const float depth = std::clamp(-1.2f * s.gainDb, 2.0f, 8.0f), q = std::clamp(s.q, 0.5f, 8.0f);
        DynSuggestion d;
        d.title = s.title + ": " + fmtHz(s.freq);
        d.changes = { { "cw?_on", 1.0f, "on" }, { "cw?_type", 0.0f, "Bell" }, { "cw?_freq", s.freq, fmtHz(s.freq) },
                      { "cw?_q", q, fmt("Q %.1f", q) }, { "cw?_sens", depth, fmt("+%.1f dB depth", depth) } };
        d.reason = s.reason + " Calm: more depth there, so it is reduced only while it sticks out (the EQ assist would cut it by " +
                   fmt("%.1f dB", -s.gainDb) + " all the time).";
        out.push_back(d);
    }
    return out;
}
} // namespace

std::vector<DynSuggestion> DynLearner::analyse(DynPlugin p, int source) const {
    if (activeSeconds() < 2.0) return {};
    const auto st = stats();
    switch (p) {
        case DynPlugin::Press: return pressProposals(st, source);
        case DynPlugin::Ceiling: return ceilingProposals(st, source);
        case DynPlugin::Bands: return bandsProposals(st, regions, source);
        case DynPlugin::Calm: return spec ? calmProposals(*spec, source) : std::vector<DynSuggestion> {};
    }
    return {};
}
} // namespace peq::assist
