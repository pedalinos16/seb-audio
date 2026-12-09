// PEQ Mixing Assist: analysis on synthetic signals (pink noise, peaks, harmonic tones). No external audio.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <cmath>
#include <random>
#include "assist/MixAssist.h"
#include "assist/DynAssist.h"
#include "../Press/Source/dsp/PressTuning.h"       // header only: the style names the proposals refer to
#include "../Ceiling/Source/dsp/CeilingTuning.h"

using namespace peq::assist;

namespace {
constexpr double kFs = 48000.0;

struct Pink {   // Paul Kellet's refined pink filter on white noise
    std::mt19937 rng { 1234 }; std::normal_distribution<float> nd { 0.0f, 1.0f };
    float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    float next() {
        const float w = nd(rng);
        b0 = 0.99886f * b0 + w * 0.0555179f; b1 = 0.99332f * b1 + w * 0.0750759f; b2 = 0.96900f * b2 + w * 0.1538520f;
        b3 = 0.86650f * b3 + w * 0.3104856f; b4 = 0.55000f * b4 + w * 0.5329522f; b5 = -0.7616f * b5 - w * 0.0168980f;
        const float o = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f; b6 = w * 0.115926f;
        return o * 0.05f;
    }
};

struct Peaking {   // RBJ peaking EQ
    double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
    Peaking(double f, double q, double db) {
        const double A = std::pow(10.0, db / 40.0), w = 2 * M_PI * f / kFs, al = std::sin(w) / (2 * q), a0 = 1 + al / A;
        b0 = (1 + al * A) / a0; b1 = -2 * std::cos(w) / a0; b2 = (1 - al * A) / a0; a1 = -2 * std::cos(w) / a0; a2 = (1 - al / A) / a0;
    }
    float process(float x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return float(y); }
};

template <typename Gen> Learner learn(Gen gen, double seconds = 14.0) {
    Learner l; l.prepare(kFs);
    std::vector<float> buf(512);
    for (int done = 0; done < int(seconds * kFs); done += 512) { for (auto& v : buf) v = gen(); l.push(buf.data(), 512); }
    return l;
}
bool has(const std::vector<Suggestion>& s, const std::string& title) {
    for (auto& x : s) if (x.title == title) return true;
    return false;
}
const Suggestion* nearest(const std::vector<Suggestion>& s, float f) {
    const Suggestion* best = nullptr;
    for (auto& x : s) if (x.kind == SuggestionKind::Bell && (!best || std::abs(std::log2(x.freq / f)) < std::abs(std::log2(best->freq / f)))) best = &x;
    return best;
}
} // namespace

TEST_CASE("Silence is not counted", "[assist]") {
    auto l = learn([] { return 0.0f; }, 5.0);
    CHECK(l.activeSeconds() == 0.0);
    CHECK(l.progress() == 0.0f);
    CHECK(l.analyse(SourceType::LeadVocalMale).empty());
}

TEST_CASE("Pink noise: the long-term spectrum is flat (profile scale)", "[assist]") {
    Pink p; auto l = learn([&] { return p.next(); });
    CHECK(l.progress() == 1.0f);
    const auto L = l.ltasDb();
    float lo = 1e9f, hi = -1e9f;
    for (int b = 0; b < l.numBands(); ++b) {
        const float f = l.bandCentre(b);
        if (f < 200.0f || f > 15000.0f) continue;
        lo = std::min(lo, L[size_t(b)]); hi = std::max(hi, L[size_t(b)]);
    }
    CHECK(hi - lo < 3.0f);   // per 1/24-octave band, 14 s of noise
}

TEST_CASE("A narrow resonance is found and cut", "[assist]") {
    Pink p; Peaking r(3150.0, 12.0, 12.0);
    auto l = learn([&] { return r.process(p.next()); });
    const auto s = l.analyse(SourceType::DrumOverheads);
    const auto* n = nearest(s, 3150.0f);
    REQUIRE(n != nullptr);
    CHECK(n->title == "Resonance");
    CHECK(std::abs(std::log2(n->freq / 3150.0f)) < 1.0f / 12.0f);
    CHECK(n->gainDb < -3.0f);
    CHECK(n->q >= 4.0f);
    CHECK(!n->reason.empty());
}

TEST_CASE("A broad low-mid excess is reported as muddy", "[assist]") {
    Pink p; Peaking m(280.0, 1.0, 8.0);
    auto l = learn([&] { return m.process(p.next()); });
    const auto s = l.analyse(SourceType::DrumOverheads);
    REQUIRE(has(s, "Muddy"));
    const auto* n = nearest(s, 280.0f);
    REQUIRE(n != nullptr);
    CHECK(std::abs(std::log2(n->freq / 280.0f)) < 0.5f);
    CHECK(n->gainDb < -2.0f);
    CHECK(n->gainDb >= -6.0f);
}

TEST_CASE("Plain pink noise with a near-flat profile: no broad cuts", "[assist]") {
    Pink p; auto l = learn([&] { return p.next(); });
    const auto s = l.analyse(SourceType::DrumOverheads);
    CHECK_FALSE(has(s, "Muddy"));
    CHECK_FALSE(has(s, "Boxy"));
    CHECK_FALSE(has(s, "Harsh"));
    CHECK_FALSE(has(s, "Resonance"));
    CHECK(s.size() <= Learner::kMaxSuggestions);
}

TEST_CASE("Sung notes: the low cut follows the lowest note, harmonics are no resonances", "[assist]") {
    // harmonic tone (12 partials, 1/k) whose pitch moves through 110 ... 220 Hz, plus quiet rumble at 35 Hz
    Pink p; double ph = 0, t = 0, rph = 0;
    auto l = learn([&] {
        const double f0 = 110.0 * std::pow(2.0, 0.5 + 0.5 * std::sin(2 * M_PI * 0.15 * t));
        ph += f0 / kFs; t += 1.0 / kFs; rph += 35.0 / kFs;
        double v = 0; for (int k = 1; k <= 12; ++k) v += std::sin(2 * M_PI * k * ph) / k;
        return float(0.15 * v + 0.02 * std::sin(2 * M_PI * rph) + 0.05 * p.next());
    });
    CHECK(l.lowF0() == Catch::Approx(117.0).margin(15.0));
    const auto s = l.analyse(SourceType::LeadVocalMale);
    REQUIRE_FALSE(s.empty());
    CHECK(s.front().kind == SuggestionKind::LowCut);
    CHECK(s.front().freq > 70.0f);
    CHECK(s.front().freq <= 90.0f);
    CHECK_FALSE(has(s, "Resonance"));
}

TEST_CASE("A melody sung in tune: its notes are no resonances; a lift of the room still gets a cut there", "[assist]") {
    // a voice singing a melody in A major (the scale up and down, 0.6 s per note, light vibrato): the notes come back all the
    // time, so their harmonics look persistent in the long-term spectrum. They are the music, not the room: no narrow cuts.
    auto melody = [](bool withResonance) {
        Pink p; Peaking r(2560.0, 8.0, 9.0); double ph = 0, t = 0;
        const double notes[14] = { 220.0, 246.94, 277.18, 293.66, 329.63, 369.99, 415.30, 440.0, 415.30, 369.99, 329.63, 293.66, 277.18, 246.94 };
        return learn([&, withResonance]() mutable {
            const double f0 = notes[int(t / 0.6) % 14] * (1.0 + 0.004 * std::sin(2 * M_PI * 5.5 * t));
            ph += f0 / kFs; t += 1.0 / kFs;
            // voice-like spectrum: 12 partials falling 6 dB per octave
            double v = 0; for (int k = 1; k <= 12; ++k) v += std::sin(2 * M_PI * k * ph) / double(k);
            const float x = float(0.12 * v + 0.01 * p.next());
            return withResonance ? r.process(x) : x;
        });
    };
    const auto clean = melody(false).analyse(SourceType::LeadVocalMale);
    std::string list; for (auto& x : clean) list += x.title + " " + std::to_string(int(x.freq)) + " Hz " + std::to_string(x.gainDb) + " dB; ";
    INFO(list);
    CHECK_FALSE(has(clean, "Resonance"));
    // a +9 dB lift at 2.56 kHz: a voice has energy only on its harmonics, and in a melody many of them sit near 2.6 kHz on the
    // semitone grid, so a narrow peak cannot be told from the notes there - but the lifted range gets a (broad) cut
    const auto room = melody(true).analyse(SourceType::LeadVocalMale);
    std::string list2; for (auto& x : room) list2 += x.title + " " + std::to_string(int(x.freq)) + " Hz " + std::to_string(x.gainDb) + " dB; ";
    INFO(list2);
    const auto* n = nearest(room, 2560.0f);
    REQUIRE(n != nullptr);
    CHECK(n->gainDb < 0.0f);
    CHECK(std::abs(std::log2(n->freq / 2560.0f)) < 1.0f / 3.0f);
    CHECK(n->gainDb >= -6.0f);
}

TEST_CASE("Every source has a help text built from its profile", "[assist]") {
    for (int t = 0; t < int(SourceType::Count); ++t) {
        const auto h = sourceHint(SourceType(t));
        CHECK(h.rfind(sourceName(SourceType(t)), 0) == 0);   // starts with the name
        CHECK(h.size() > 40);
    }
    CHECK(sourceHint(SourceType::Piano).find("note pitches") != std::string::npos);     // tonal sources
    CHECK(sourceHint(SourceType::LeadVocalMale).find("sung notes") != std::string::npos);
    CHECK(sourceHint(SourceType::Speech).find("note pitches") == std::string::npos);
    for (auto p : { DynPlugin::Press, DynPlugin::Ceiling, DynPlugin::Bands })
        for (int i = 0; i < DynLearner::sourceCount(p); ++i) {
            const auto h = DynLearner::sourceHint(p, i);
            CHECK(h.rfind(DynLearner::sourceName(p, i), 0) == 0);
            CHECK(h.size() > 40);
        }
    CHECK(DynLearner::sourceHint(DynPlugin::Press, 0).find("style Vocal") != std::string::npos);    // lead vocal -> Vocal
    CHECK(DynLearner::sourceHint(DynPlugin::Ceiling, 0).find("-14 LUFS") != std::string::npos);   // streaming
    CHECK(DynLearner::sourceHint(DynPlugin::Bands, 0).find("20 Hz - 200 Hz") != std::string::npos);
}

TEST_CASE("Every profile gives at most six finite suggestions", "[assist]") {
    Pink p; Peaking r(1200.0, 8.0, 9.0);
    auto l = learn([&] { return r.process(p.next()); }, 8.0);
    for (int t = 0; t < int(SourceType::Count); ++t) {
        const auto s = l.analyse(SourceType(t));
        CHECK(s.size() <= Learner::kMaxSuggestions);
        for (auto& x : s) {
            CHECK(std::isfinite(x.freq)); CHECK(std::isfinite(x.gainDb)); CHECK(std::isfinite(x.q));
            CHECK(x.freq >= 20.0f); CHECK(x.freq <= 20000.0f);
            CHECK(x.gainDb >= -6.0f); CHECK(x.gainDb <= 3.0f);   // moderate cuts and boosts
        }
        CHECK(std::string(sourceName(SourceType(t))).size() > 2);
    }
}

TEST_CASE("A resonance in a sung (harmonic) signal is found; a short event is not", "[assist]") {
    {   // gliding harmonic tone through a +10 dB, Q 10 resonance at 1.1 kHz
        Pink p; Peaking r(1100.0, 10.0, 10.0); double ph = 0, t = 0;
        auto l = learn([&] {
            const double f0 = 110.0 * std::pow(2.0, 0.5 + 0.5 * std::sin(2 * M_PI * 0.15 * t)); ph += f0 / kFs; t += 1.0 / kFs;
            double v = 0; for (int k = 1; k <= 24; ++k) v += std::sin(2 * M_PI * k * ph) / std::sqrt(double(k));
            return r.process(float(0.08 * v + 0.02 * p.next()));
        });
        const auto s = l.analyse(SourceType::LeadVocalMale);
        const auto* n = nearest(s, 1100.0f);
        REQUIRE(n != nullptr);
        CHECK(n->title == "Resonance");
        CHECK(std::abs(std::log2(n->freq / 1100.0f)) < 1.0f / 12.0f);
    }
    {   // the same resonance only during the first 3 s of 14 s: not persistent
        Pink p; Peaking r(2500.0, 12.0, 12.0); int i = 0;
        auto l = learn([&] { const float x = p.next(); const float y = r.process(x); return ++i < int(3 * kFs) ? y : x; });
        const auto s = l.analyse(SourceType::DrumOverheads);
        CHECK_FALSE(has(s, "Resonance"));
    }
}

// ------------------------------------------------------------------------------------- dynamics assists (Press, Ceiling, Bands)
namespace {
// interleaved stereo generator: gen(i, left, right)
template <typename Gen> DynLearner learnDyn(Gen gen, double seconds = 16.0, int channels = 2) {
    DynLearner l; l.prepare(kFs, channels);
    std::vector<float> buf(512 * 2);
    long i = 0;
    for (long done = 0; done < long(seconds * kFs); done += 512)
        { for (int k = 0; k < 512; ++k, ++i) { float a, b; gen(i, a, b); buf[size_t(2 * k)] = a; buf[size_t(2 * k + 1)] = b; } l.pushStereo(buf.data(), 512); }
    return l;
}
const DynSuggestion* find(const std::vector<DynSuggestion>& v, const std::string& title) {
    for (auto& s : v) if (s.title.rfind(title, 0) == 0) return &s;
    return nullptr;
}
float value(const DynSuggestion& s, const std::string& id) {
    for (auto& c : s.changes) if (c.id == id) return c.value;
    FAIL("no parameter " << id); return 0.0f;
}
bool hasParam(const DynSuggestion& s, const std::string& id) { for (auto& c : s.changes) if (c.id == id) return true; return false; }
float dbGain(float db) { return std::pow(10.0f, db / 20.0f); }
}

TEST_CASE("Press assist: threshold follows the loud passages, ratio and times are sensible") {
    Pink p;   // level alternates between about -30 and -12 dB RMS every 1.5 s
    auto l = learnDyn([&](long i, float& a, float& b) { const float g = ((i / long(1.5 * kFs)) % 2) ? dbGain(-12.0f) : dbGain(-30.0f); a = g * p.next() * 3.0f; b = g * p.next() * 3.0f; });
    const auto st = l.stats();
    CHECK(st.dynamicRangeDb() > 12.0f);
    const auto s = l.analyse(DynPlugin::Press, 0);   // Lead Vocal
    REQUIRE(s.size() == 4);
    const auto* t = find(s, "Threshold");
    REQUIRE(t != nullptr);
    CHECK(value(*t, "threshold") < st.rmsP90);                  // reduces the loud passages
    CHECK(value(*t, "threshold") > st.rmsP10 - 3.0f);           // but leaves the quiet ones alone
    CHECK(value(*t, "ratio") >= 3.0f); CHECK(value(*t, "ratio") <= 8.0f);
    CHECK(value(*find(s, "Style"), "style") == 3.0f);            // Vocal
    const auto* ar = find(s, "Attack");
    REQUIRE(ar != nullptr);
    CHECK(value(*ar, "attack") >= 0.5f); CHECK(value(*ar, "attack") <= 60.0f);
    CHECK(value(*find(s, "Level"), "auto_gain") == 1.0f);
    // the gain reduction the proposal aims at: about 5 dB on the loud passages, at the level the Vocal style's detector reads
    // (7.5 dB above the 50 ms RMS; fitted with the real plug-in, tools/assist/eval_press_ceiling.py)
    const float gr = (st.rmsP90 + 7.5f - value(*t, "threshold")) * (1.0f - 1.0f / value(*t, "ratio"));
    CHECK(gr > 2.5f); CHECK(gr < 6.5f);
}

TEST_CASE("Press assist: a steady signal needs nothing, a full mix gets auto release") {
    Pink p;
    auto steady = learnDyn([&](long, float& a, float& b) { a = p.next() * 0.3f; b = p.next() * 0.3f; });
    CHECK(steady.analyse(DynPlugin::Press, 0).empty());
    auto l = learnDyn([&](long i, float& a, float& b) { const float g = ((i / long(1.0 * kFs)) % 2) ? 1.0f : 0.15f; a = g * p.next() * 0.3f; b = g * p.next() * 0.3f; });
    const auto s = l.analyse(DynPlugin::Press, 9);   // Full Mix / Bus
    REQUIRE(!s.empty());
    CHECK(hasParam(*find(s, "Attack"), "auto_release"));
    CHECK(value(*find(s, "Style"), "style") == 5.0f);   // Bus
}

TEST_CASE("Press / Ceiling assist: style names match the plug-ins' style tables") {
    for (int src = 0; src < DynLearner::sourceCount(DynPlugin::Press); ++src) {
        Pink p;
        auto l = learnDyn([&](long i, float& a, float& b) { const float g = ((i / long(1.2 * kFs)) % 2) ? 1.0f : 0.1f; a = g * p.next() * 0.3f; b = g * p.next() * 0.3f; }, 12.0);
        const auto s = l.analyse(DynPlugin::Press, src);
        REQUIRE(!s.empty());
        for (auto& c : find(s, "Style")->changes) {
            const int idx = int(c.value);
            REQUIRE(idx >= 0); REQUIRE(idx < press::kNumStyles);
            CHECK(c.text == press::kStyles[idx].name);
        }
    }
    for (int dst = 0; dst < DynLearner::sourceCount(DynPlugin::Ceiling); ++dst) {
        Pink p;
        auto l = learnDyn([&](long, float& a, float& b) { a = p.next() * 0.25f; b = p.next() * 0.25f; }, 12.0);
        const auto s = l.analyse(DynPlugin::Ceiling, dst);
        REQUIRE(!s.empty());
        for (auto& c : find(s, "Style")->changes) { const int idx = int(c.value); REQUIRE(idx < ceiling::kNumStyles); CHECK(c.text == ceiling::kStyles[idx].name); }
    }
}

TEST_CASE("Ceiling assist: gain reaches the loudness target, ceiling and true peak follow the destination") {
    Pink p;
    auto l = learnDyn([&](long, float& a, float& b) { a = p.next() * 0.12f; b = p.next() * 0.12f; });   // quiet, uncorrelated stereo
    const auto st = l.stats();
    REQUIRE(st.integratedLufs > -40.0f); REQUIRE(st.integratedLufs < -14.0f);
    const auto s = l.analyse(DynPlugin::Ceiling, 0);   // streaming, -14 LUFS, -1 dBTP
    REQUIRE(find(s, "Gain") != nullptr);
    const float gain = value(*find(s, "Gain"), "gain");
    CHECK(gain == Catch::Approx(-14.0f - st.integratedLufs).margin(0.15f));
    CHECK(value(*find(s, "Gain"), "ceiling") == Catch::Approx(-1.0f));
    CHECK(value(*find(s, "True peak"), "true_peak") == 1.0f);
    CHECK(find(s, "Dither") == nullptr);
    const auto cd = l.analyse(DynPlugin::Ceiling, 3);   // CD / 16 bit
    REQUIRE(find(cd, "Dither") != nullptr);
    CHECK(value(*find(cd, "Dither"), "dither") == 1.0f);
    CHECK(value(*find(cd, "Gain"), "ceiling") == Catch::Approx(-0.3f));
    // the louder the target, the harder the limiter works, the more aggressive the style
    const int styleQuiet = int(value(*find(l.analyse(DynPlugin::Ceiling, 5), "Style"), "style"));   // keep dynamics
    const int styleLoud = int(value(*find(l.analyse(DynPlugin::Ceiling, 2), "Style"), "style"));    // club
    CHECK(styleLoud != styleQuiet);
    CHECK(int(value(*find(l.analyse(DynPlugin::Ceiling, 4), "Style"), "style")) == 7);   // broadcast: safe
}

TEST_CASE("Ceiling assist: a signal already louder than the target gets no gain; absurd targets are capped") {
    Pink p;
    auto loud = learnDyn([&](long, float& a, float& b) { a = p.next() * 0.9f; b = p.next() * 0.9f; });
    const auto st = loud.stats();
    REQUIRE(st.integratedLufs > -16.0f);
    CHECK(value(*find(loud.analyse(DynPlugin::Ceiling, 5), "Gain"), "gain") == 0.0f);   // -16 LUFS target
    // quiet noise with a loud click every half second: the peaks leave no room for the gain a -8 LUFS target would need
    auto quiet = learnDyn([&](long i, float& a, float& b) { const float c = (i % 24000 == 0) ? 0.9f : 0.0f; a = p.next() * 0.05f + c; b = p.next() * 0.05f + c; });
    const auto g = *find(quiet.analyse(DynPlugin::Ceiling, 2), "Gain");   // club -8 LUFS
    CHECK(value(g, "gain") <= 30.0f);
    CHECK(g.reason.find("only gets to") != std::string::npos);   // says that the target is not reached
}

TEST_CASE("Bands assist: only the band whose level varies gets compressed") {
    // low band: 100 Hz tone that swells by 18 dB for one second in three, against a steady (and dominant) 2 kHz tone: the low end
    // jumps out of the balance now and then
    std::mt19937 rng(7); std::normal_distribution<float> nd(0.0f, 1.0f);
    auto l = learnDyn([&](long i, float& a, float& b) {
        const float g = ((i / long(kFs)) % 3 == 2) ? 0.3f : 0.04f;
        const float low = g * std::sin(float(2.0 * M_PI * 100.0 * double(i) / kFs));
        const float mid = 0.3f * std::sin(float(2.0 * M_PI * 2000.0 * double(i) / kFs)) + 0.003f * nd(rng);
        a = b = low + mid;
    }, 16.0);
    const auto s = l.analyse(DynPlugin::Bands, 0);   // full mix: 20-200, 200-1200, 1.2-6k, 6k-20k
    REQUIRE(!s.empty());
    const auto* lowBand = find(s, "Band 1");
    REQUIRE(lowBand != nullptr);
    CHECK(value(*lowBand, "b1_on") == 1.0f);
    CHECK(value(*lowBand, "b1_lo") == Catch::Approx(20.0f)); CHECK(value(*lowBand, "b1_hi") == Catch::Approx(200.0f));
    CHECK(value(*lowBand, "b1_mode") == 0.0f);
    CHECK(value(*lowBand, "b1_ratio") >= 1.5f); CHECK(value(*lowBand, "b1_ratio") <= 2.0f);   // full mix: gentle
    // the loud 100 Hz tone has amplitude 0.3 = -10.5 dBFS peak: the threshold lies below that and above the quiet part (-28 dBFS)
    CHECK(value(*lowBand, "b1_thresh") < -10.5f); CHECK(value(*lowBand, "b1_thresh") > -35.0f);
    for (auto& x : s) CHECK(x.title.rfind("Band 3", 0) != 0);   // the steady 2 kHz range: its share of the whole does not move much
    // too short a pass: no proposals
    auto shortPass = learnDyn([&](long, float& a, float& b) { a = b = 0.1f * nd(rng); }, 1.0);
    CHECK(shortPass.analyse(DynPlugin::Bands, 0).empty());
}

TEST_CASE("Calm assist: depth nodes at a real resonance, nothing on plain noise, free-band placeholders") {
    {   // pink noise with a +9 dB, Q 8 resonance at 2.5 kHz: one node there, more depth, on a placeholder band
        Pink pa, pb; Peaking ra(2500.0, 8.0, 9.0), rb(2500.0, 8.0, 9.0);
        auto l = learnDyn([&](long, float& a, float& b) { a = ra.process(pa.next()); b = rb.process(pb.next()); });
        const auto s = l.analyse(DynPlugin::Calm, 0);
        REQUIRE_FALSE(s.empty());
        const auto* r = find(s, "Resonance");
        REQUIRE(r != nullptr);
        CHECK(std::abs(std::log2(value(*r, "cw?_freq") / 2500.0f)) < 1.0f / 12.0f);
        CHECK(value(*r, "cw?_sens") >= 2.0f); CHECK(value(*r, "cw?_sens") <= 8.0f);
        CHECK(value(*r, "cw?_q") >= 0.5f); CHECK(value(*r, "cw?_q") <= 8.0f);
        CHECK(value(*r, "cw?_on") == 1.0f);
        CHECK(s.size() <= 4);
    }
    {   // plain pink noise: nothing rings
        Pink pa, pb;
        auto l = learnDyn([&](long, float& a, float& b) { a = pa.next(); b = pb.next(); });
        CHECK(find(l.analyse(DynPlugin::Calm, 0), "Resonance") == nullptr);
    }
    CHECK(DynLearner::sourceCount(DynPlugin::Calm) == 10);
    CHECK(DynLearner::sourceHint(DynPlugin::Calm, 0).rfind("Lead Vocal (male)", 0) == 0);
}

TEST_CASE("Dynamics assists: silence is skipped, a mono pass works, every source returns finite values") {
    DynLearner sil; sil.prepare(kFs); std::vector<float> z(1024, 0.0f);
    for (int i = 0; i < 100; ++i) sil.pushStereo(z.data(), 512);
    CHECK(sil.activeSeconds() == 0.0);
    CHECK(sil.analyse(DynPlugin::Press, 0).empty());
    Pink p;
    auto mono = learnDyn([&](long i, float& a, float& b) { const float g = ((i / long(kFs)) % 2) ? 0.5f : 0.05f; a = g * p.next(); b = 99.0f; }, 14.0, 1);   // right channel ignored
    CHECK(mono.stats().peakDb < 0.0f);
    for (auto plug : { DynPlugin::Press, DynPlugin::Ceiling, DynPlugin::Bands })
        for (int src = 0; src < DynLearner::sourceCount(plug); ++src)
            for (auto& s : mono.analyse(plug, src)) {
                CHECK_FALSE(s.reason.empty());
                for (auto& c : s.changes) { CHECK(std::isfinite(c.value)); CHECK_FALSE(c.text.empty()); }
            }
}
