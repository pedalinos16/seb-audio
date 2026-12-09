// Multi-track masking analysis (Phase E): matrix, conflicts with suggestions, selection, CPU
#include "maskcore/SessionAnalysis.h"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>

using namespace maskcore;

namespace {
constexpr double kFs = 48000;
std::vector<float> vocalSig(int n) {   // harmonic complex, formants 700/1200/2600 Hz, syllables, ~62 dB SPL
    std::vector<float> y(static_cast<size_t>(n)); double ph = 0;
    for (int i = 0; i < n; ++i) {
        const double t = i / kFs, f0 = 210 + 20 * std::sin(2 * std::numbers::pi * 0.7 * t);
        const double env = std::fmod(t, 0.4) < 0.28 ? 1.0 : 0.0;
        ph += 2 * std::numbers::pi * f0 / kFs;
        double s = 0;
        for (int h = 1; h * f0 < 6000; ++h) {
            const double f = h * f0;
            const double a = 1 / (1 + std::pow((f - 700) / 110, 2)) + 0.6 / (1 + std::pow((f - 1200) / 140, 2)) + 0.35 / (1 + std::pow((f - 2600) / 250, 2));
            s += (a + 0.02) * std::sin(h * ph) / std::sqrt(double(h));
        }
        y[size_t(i)] = float(0.02 * env * s);
    }
    return y;
}
std::vector<float> bandNoise(int n, double lo, double hi, double amp, unsigned seed) {
    std::vector<float> y(static_cast<size_t>(n)); std::mt19937 rng(seed); std::normal_distribution<double> nd(0, 1);
    double h = 0, x1 = 0, l1 = 0, l2 = 0;
    const double ah = std::exp(-2 * std::numbers::pi * lo / kFs), al = 1 - std::exp(-2 * std::numbers::pi * hi / kFs);
    for (int i = 0; i < n; ++i) { const double w = nd(rng); h = ah * (h + w - x1); x1 = w; l1 += al * (h - l1); l2 += al * (l1 - l2); y[size_t(i)] = float(amp * l2); }
    return y;
}
std::string grp() { return "reveal-session-" + std::to_string(bus::currentPid()); }
} // namespace

TEST_CASE("session: guitar masking the vocal is found with a frequency range and a suggestion", "[session]") {
    const auto g = grp(); bus::SharedBus::removeRegion(g);
    const int n = int(kFs * 7.0), block = 512;
    const auto voc = vocalSig(n), gtr = bandNoise(n, 400, 3000, 0.25, 3), bass = bandNoise(n, 40, 150, 0.3, 5);
    const std::vector<float> z(static_cast<size_t>(n), 0.0f);
    bus::SharedBus bv, bg, bb; REQUIRE(bv.open(g)); REQUIRE(bg.open(g)); REQUIRE(bb.open(g));
    bv.claim("Vocal", bus::Role::Analyzer, 1, kFs, 2.5); bg.claim("Guitar", bus::Role::Track, 2, kFs, 2.5); bb.claim("Bass", bus::Role::Track, 3, kFs, 2.5);
    auto wv = std::make_unique<AnalysisWorker>(), wg = std::make_unique<AnalysisWorker>(), wb = std::make_unique<AnalysisWorker>();
    wv->setBus(&bv); wg->setBus(&bg); wb->setBus(&bb);
    for (auto* w : { wv.get(), wg.get(), wb.get() }) w->prepare(kFs, block, defaultTuning(), false);
    wv->role = int(bus::Role::Analyzer); wg->role = int(bus::Role::Track); wb->role = int(bus::Role::Track);
    SessionFrame last; int frames = 0;
    for (int p = 0; p + block <= n; p += block) {
        const float* sv[2] = { voc.data() + p, voc.data() + p }; const float* sg[2] = { gtr.data() + p, gtr.data() + p };
        const float* sb[2] = { bass.data() + p, bass.data() + p }; const float* sz[2] = { z.data() + p, z.data() + p };
        wg->pushAudio(sg, 2, sz, 2, block, p, true); wb->pushAudio(sb, 2, sz, 2, block, p, true); wv->pushAudio(sv, 2, sz, 2, block, p, true);
        wg->processPendingForTest(); wb->processPendingForTest(); wv->processPendingForTest();
        DisplayFrame d; while (wv->display.pop(d)) {}
        MultiFrame m; while (wv->multi.pop(m)) {}
        SessionFrame s; while (wv->sessionFrames().pop(s)) { last = s; ++frames; }
    }
    REQUIRE(frames > 300);
    REQUIRE(last.nTracks == 3);
    auto idx = [&](const char* nm) { for (int i = 0; i < last.nTracks; ++i) if (std::string(last.names[i]) == nm) return i; return -1; };
    const int iv = idx("Vocal"), ig = idx("Guitar"), ib = idx("Bass");
    REQUIRE(iv >= 0); REQUIRE(ig >= 0); REQUIRE(ib >= 0);
    // (names of this instance come from the processor; the worker leaves its own name empty -> index 0)
    constexpr int N = SessionFrame::kN;
    const float gv = last.matrix[ig * N + iv], bv2 = last.matrix[ib * N + iv], vg = last.matrix[iv * N + ig];
    std::printf("matrix: guitar->vocal %.0f %% (share %.2f), bass->vocal %.0f %%, vocal->guitar %.0f %%; %d conflicts\n",
                gv, last.share[ig * N + iv], bv2, vg, last.nConflicts);
    for (int k = 0; k < last.nConflicts; ++k) {
        const auto& c = last.conflicts[k];
        std::printf("  %d: %s masks %s at %.0f-%.0f Hz, loss %.0f %% for %.0f %% of the time -> cut about %.0f dB\n", k,
                    last.names[c.masker], last.names[c.target], c.f1, c.f2, c.lossPercent, 100 * c.timeShare, c.cutDb);
    }
    CHECK(gv > 20.0f); CHECK(gv > bv2); CHECK(gv > vg);
    REQUIRE(last.nConflicts >= 1);
    int found = -1;
    for (int k = 0; k < last.nConflicts; ++k) if (last.conflicts[k].masker == ig && last.conflicts[k].target == iv) { found = k; break; }
    REQUIRE(found >= 0);
    const auto& c = last.conflicts[found];
    CHECK(c.f1 < 1200.0f); CHECK(c.f2 > 700.0f);   // the range covers the vocal's first formants inside the guitar band
    CHECK(c.f1 > 100.0f); CHECK(c.f2 < 8000.0f);
    CHECK(c.cutDb >= 3.0f); CHECK(c.cutDb <= 12.0f);
    // no conflict is reported where nothing masks: the vocal does not mask the guitar
    for (int k = 0; k < last.nConflicts; ++k) CHECK(!(last.conflicts[k].masker == iv && last.conflicts[k].target == ig));
    // selecting the guitar as the only masker: the pair's loss is shown
    wv->session().targetOwner = 0; wv->session().maskerOwner = last.owners[ig];
    bus::SharedBus::removeRegion(g);
}

TEST_CASE("session: the side chain of a track's Reveal is identified (right track, none, silent) and conflicts get a verdict", "[session]") {
    const auto g = grp() + "-sc"; bus::SharedBus::removeRegion(g);
    const int n = int(kFs * 9.0), block = 512;
    const auto voc = vocalSig(n), gtr = bandNoise(n, 400, 3000, 0.25, 3), bass = bandNoise(n, 40, 150, 0.3, 5);
    const std::vector<float> z(static_cast<size_t>(n), 0.0f);
    bus::SharedBus bv, bg, bb; REQUIRE(bv.open(g)); REQUIRE(bg.open(g)); REQUIRE(bb.open(g));
    bv.claim("Vocal", bus::Role::Analyzer, 1, kFs, 2.5); bg.claim("Guitar", bus::Role::Track, 2, kFs, 2.5); bb.claim("Bass", bus::Role::Track, 3, kFs, 2.5);
    auto wv = std::make_unique<AnalysisWorker>(), wg = std::make_unique<AnalysisWorker>(), wb = std::make_unique<AnalysisWorker>();
    wv->setBus(&bv); wg->setBus(&bg); wb->setBus(&bb);
    for (auto* w : { wv.get(), wg.get(), wb.get() }) w->prepare(kFs, block, defaultTuning(), false);
    wv->role = int(bus::Role::Analyzer); wg->role = int(bus::Role::Track); wb->role = int(bus::Role::Track);
    wg->sidechainConnected = true;   // the guitar's Reveal hears the vocal (Cut Masker routing)
    wb->sidechainConnected = true;   // the bass's Reveal has a side chain, but nothing plays into it
    SessionFrame last; int frames = 0;
    for (int p = 0; p + block <= n; p += block) {
        const float* sv[2] = { voc.data() + p, voc.data() + p }; const float* sg[2] = { gtr.data() + p, gtr.data() + p };
        const float* sb[2] = { bass.data() + p, bass.data() + p }; const float* sz[2] = { z.data() + p, z.data() + p };
        wg->pushAudio(sg, 2, sv, 2, block, p, true); wb->pushAudio(sb, 2, sz, 2, block, p, true); wv->pushAudio(sv, 2, sz, 2, block, p, true);
        wg->processPendingForTest(); wb->processPendingForTest(); wv->processPendingForTest();
        DisplayFrame d; while (wv->display.pop(d)) {}
        MultiFrame m; while (wv->multi.pop(m)) {}
        SessionFrame s; while (wv->sessionFrames().pop(s)) { last = s; ++frames; }
    }
    REQUIRE(last.nTracks == 3);
    auto idx = [&](const char* nm) { for (int i = 0; i < last.nTracks; ++i) if (std::string(last.names[i]) == nm) return i; return -1; };
    const int iv = idx("Vocal"), ig = idx("Guitar"), ib = idx("Bass");
    REQUIRE(iv >= 0); REQUIRE(ig >= 0); REQUIRE(ib >= 0);
    std::printf("side chains: guitar -> %d (match %.2f, vocal = %d), bass -> %d, vocal -> %d\n", last.scOf[ig], last.scMatch[ig], iv, last.scOf[ib], last.scOf[iv]);
    CHECK(last.scOf[ig] == iv);
    CHECK(last.scMatch[ig] > 0.6f);
    CHECK(last.scOf[ib] == kScSilent);
    CHECK(last.scOf[iv] == kScNone);
    int found = -1;
    for (int k = 0; k < last.nConflicts; ++k) if (last.conflicts[k].masker == ig && last.conflicts[k].target == iv) found = k;
    REQUIRE(found >= 0);
    const auto& c = last.conflicts[found];
    std::printf("guitar -> vocal: loss %.0f %%, share %.2f, verdict %d, recommended %d\n", c.lossPercent, c.timeShare, int(c.verdict), int(c.recommended));
    CHECK(c.verdict != Verdict::Slight); CHECK(c.recommended);
    bus::SharedBus::removeRegion(g);
}

TEST_CASE("session: the suggested range and cut do not flicker (hysteresis)", "[session]") {
    SessionAnalysis sa; sa.prepare(defaultTuning(), kFs, 480);
    MultiFrame m; m.nch = 83; m.nTracks = 2; m.playing = true;
    std::mt19937 rng(7); std::uniform_real_distribution<float> u(-1, 1);
    for (int t = 0; t < 2; ++t) { auto& s = m.tracks[t]; s.slot = t; s.owner = uint64_t(t + 1); s.aligned = true; s.alive = true; }
    SessionFrame out; float f1 = 0, f2 = 0, cut = 0; int changes = 0, seen = 0;
    for (int k = 0; k < 1500; ++k) {   // 15 s; masker band 500-3000 Hz with jitter of +-1.5 dB per frame
        for (int i = 0; i < 83; ++i) {
            const double cam = 0.75 + 0.5 * i;
            const bool band = cam > 10 && cam < 24;
            m.tracks[0].E[i] = float(std::pow(10.0, (band ? 6.5 : 2.0) + 0.15 * u(rng)));   // masker
            m.tracks[1].E[i] = float(std::pow(10.0, 5.0 + 0.15 * u(rng)));                  // target
            m.tracks[0].tonality[i] = 0.0f; m.tracks[1].tonality[i] = 0.5f;
        }
        m.host = int64_t(k) * 480;
        if (!sa.push(m, out) || k < 500) continue;
        for (int q = 0; q < out.nConflicts; ++q) {
            const auto& c = out.conflicts[q];
            if (c.masker != 0 || c.target != 1) continue;
            ++seen;
            if (f1 != 0 && (c.f1 != f1 || c.f2 != f2 || c.cutDb != cut)) ++changes;
            f1 = c.f1; f2 = c.f2; cut = c.cutDb;
        }
    }
    std::printf("hysteresis: %d frames with the conflict, %d changes of range / cut (%.0f-%.0f Hz, %.0f dB)\n", seen, changes, f1, f2, cut);
    CHECK(seen > 500);
    CHECK(changes <= 3);
}

namespace {
// two tracks in a MultiFrame: a masker band 500-3000 Hz at `maskDb` and a flat target at 50 dB (excitation dB)
void fillPair(MultiFrame& m, double maskDb, int prioMasker, int prioTarget, std::mt19937& rng) {
    std::uniform_real_distribution<float> u(-1, 1);
    m.nch = 83; m.nTracks = 2; m.playing = true;
    for (int t = 0; t < 2; ++t) { auto& s = m.tracks[t]; s.slot = t; s.owner = uint64_t(t + 1); s.aligned = true; s.alive = true; }
    m.tracks[0].priority = prioMasker; m.tracks[1].priority = prioTarget;
    for (int i = 0; i < 83; ++i) {
        const double cam = 0.75 + 0.5 * i;
        const bool band = cam > 10 && cam < 24;
        m.tracks[0].E[i] = float(std::pow(10.0, ((band ? maskDb : 20.0) + 1.0 * u(rng)) / 10.0));
        m.tracks[1].E[i] = float(std::pow(10.0, (50.0 + 1.0 * u(rng)) / 10.0));
        m.tracks[0].tonality[i] = 0.0f; m.tracks[1].tonality[i] = 0.5f;
    }
}
SessionFrame runPair(double maskDb, int prioMasker, int prioTarget) {
    SessionAnalysis sa; sa.prepare(defaultTuning(), kFs, 480);
    MultiFrame m; std::mt19937 rng(3); SessionFrame out, last;
    for (int k = 0; k < 1000; ++k) { fillPair(m, maskDb, prioMasker, prioTarget, rng); m.host = int64_t(k) * 480; if (sa.push(m, out)) last = out; }
    return last;
}
} // namespace

TEST_CASE("session: conflicts follow the priorities (the intended balance is not a conflict)", "[session]") {
    constexpr int bg = int(bus::Priority::Background), nm = int(bus::Priority::Normal), ld = int(bus::Priority::Lead);
    const auto a = runPair(62.0, nm, ld);   // a normal track covers the lead: conflict
    const auto b = runPair(62.0, ld, nm);   // the lead covers a normal track: intended
    const auto c = runPair(62.0, nm, bg);   // anything may cover a background track
    const auto d = runPair(62.0, nm, nm);   // equal priority: reported
    auto has = [](const SessionFrame& f, int masker, int target) {   // a conflict "masker -> target" is listed
        for (int k = 0; k < f.nConflicts; ++k) if (f.conflicts[k].masker == masker && f.conflicts[k].target == target) return true;
        return false;
    };
    std::printf("priorities (track 0 band masker -> track 1 flat target): normal->lead %d, lead->normal %d, normal->background %d, normal->normal %d\n",
                int(has(a, 0, 1)), int(has(b, 0, 1)), int(has(c, 0, 1)), int(has(d, 0, 1)));
    CHECK(has(a, 0, 1));
    CHECK(!has(b, 0, 1));
    CHECK(!has(c, 0, 1));
    CHECK(has(d, 0, 1));
    CHECK(a.matrix[0 * SessionFrame::kN + 1] > 10.0f);   // the matrix shows the masking either way
    CHECK(b.matrix[0 * SessionFrame::kN + 1] > 10.0f);
}

TEST_CASE("session: two tracks that mask each other give one conflict, not both directions, and it does not flip", "[session]") {
    // drums-and-bass case: two equally important tracks overlap in the same range at similar levels, the balance between them
    // drifts. Lowering both would be wrong: the list shows one direction (the stronger) and changes it only on a clear change.
    SessionAnalysis sa; sa.prepare(defaultTuning(), kFs, 480);
    MultiFrame m; std::mt19937 rng(5); std::uniform_real_distribution<float> u(-1, 1); SessionFrame out;
    m.nch = 83; m.nTracks = 2; m.playing = true;
    for (int t = 0; t < 2; ++t) { auto& s = m.tracks[t]; s.slot = t; s.owner = uint64_t(t + 1); s.aligned = true; s.alive = true;
                                  s.priority = int(bus::Priority::Normal); }
    int both = 0, frames = 0, switches = 0, lastDir = 0, mutualSeen = 0;
    for (int k = 0; k < 3000; ++k) {
        const double drift = 2.0 * std::sin(2 * std::numbers::pi * k / 700.0);   // +-2 dB, slow: who is louder changes
        for (int i = 0; i < 83; ++i) {
            const double cam = 0.75 + 0.5 * i;
            const bool lowA = cam > 3 && cam < 14, lowB = cam > 4 && cam < 15;   // overlapping low ranges
            m.tracks[0].E[i] = float(std::pow(10.0, ((lowA ? 56.0 + drift : 20.0) + 1.0 * u(rng)) / 10.0));
            m.tracks[1].E[i] = float(std::pow(10.0, ((lowB ? 56.0 - drift : 20.0) + 1.0 * u(rng)) / 10.0));
            m.tracks[0].tonality[i] = 0.2f; m.tracks[1].tonality[i] = 0.6f;
        }
        m.host = int64_t(k) * 480;
        if (!sa.push(m, out) || k < 800) continue;
        bool d01 = false, d10 = false;
        for (int q = 0; q < out.nConflicts; ++q) {
            const auto& c = out.conflicts[q];
            if (c.masker == 0 && c.target == 1) d01 = true;
            if (c.masker == 1 && c.target == 0) d10 = true;
            if (c.mutual) ++mutualSeen;
        }
        ++frames; if (d01 && d10) ++both;
        const int dir = d01 ? 1 : d10 ? -1 : 0;
        if (dir != 0 && lastDir != 0 && dir != lastDir) ++switches;
        if (dir != 0) lastDir = dir;
    }
    std::printf("mutual masking: %d frames, %d with both directions, %d direction changes, %d frames marked mutual\n", frames, both, switches, mutualSeen);
    CHECK(frames > 1000);
    CHECK(both == 0);            // never "lower A" and "lower B" at the same time
    CHECK(switches <= 2);        // a +-2 dB drift over 7 s does not make the list jump back and forth
    CHECK(mutualSeen > 0);       // the row says that the two tracks mask each other
}

TEST_CASE("session: the suggested cut follows how much louder the masker is; range at most 2 octaves", "[session]") {
    constexpr int nm = int(bus::Priority::Normal), ld = int(bus::Priority::Lead);
    float lastCut = 0;
    for (double maskDb : { 42.0, 46.0, 50.0, 54.0 }) {
        const auto f = runPair(maskDb, nm, ld);
        const Conflict* c = nullptr;
        for (int k = 0; k < f.nConflicts; ++k) if (f.conflicts[k].masker == 0 && f.conflicts[k].target == 1) c = &f.conflicts[k];
        REQUIRE(c != nullptr);
        std::printf("masker %.0f dB vs a 50 dB target: takes %.0f %%, range %.0f-%.0f Hz, cut %.0f dB%s -> +%.0f %%\n", maskDb, c->contribution,
                    c->f1, c->f2, c->cutDb, c->cutAtLimit ? " (limit)" : "", c->recoverPercent);
        CHECK(c->f2 / c->f1 <= 4.3f);       // at most 2 octaves (band edges)
        CHECK(c->cutDb >= lastCut);         // a louder masker needs at least as much cut
        CHECK(c->recoverPercent > 0.0f);
        lastCut = c->cutDb;
        if (maskDb == 42.0) CHECK(c->cutDb <= 6.0f);   // a quieter masker: a small cut is enough
    }
    CHECK(lastCut >= 9.0f);
}

TEST_CASE("session: priority from the track name", "[session]") {
    using bus::Priority; using bus::autoPriority;
    CHECK(autoPriority("Lead Vocal") == Priority::Lead);
    CHECK(autoPriority("Vox") == Priority::Lead);
    CHECK(autoPriority("vocals_main") == Priority::Lead);
    CHECK(autoPriority("BVox") == Priority::Background);
    CHECK(autoPriority("Backing Vocals") == Priority::Background);
    CHECK(autoPriority("Synth Pad") == Priority::Background);
    CHECK(autoPriority("Room Mics") == Priority::Background);
    CHECK(autoPriority("Guitars") == Priority::Normal);
    CHECK(autoPriority("Bass") == Priority::Normal);
    CHECK(autoPriority("Drums") == Priority::Normal);
    CHECK(autoPriority("") == Priority::Normal);
}

TEST_CASE("session: CPU of the multi-track analysis with 32 tracks", "[session][cpu]") {
    SessionAnalysis sa; sa.prepare(defaultTuning(), kFs, 480);
    MultiFrame m; m.nch = 83; m.nTracks = 33; m.playing = true;
    std::mt19937 rng(1); std::uniform_real_distribution<float> u(0, 1);
    for (int t = 0; t < 33; ++t) {
        auto& s = m.tracks[t]; s.slot = t; s.owner = uint64_t(t + 1); s.aligned = true; s.alive = true;
        for (int i = 0; i < 83; ++i) { s.E[i] = std::pow(10.0f, 3.0f + 4.0f * u(rng)); s.tonality[i] = u(rng); }
    }
    SessionFrame out; int got = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (int k = 0; k < 300; ++k) { m.host = int64_t(k) * 480; got += sa.push(m, out) ? 1 : 0; }   // 3 s at 10 ms
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("session analysis, 33 tracks: %.1f %% of one core (this machine), %d frames, %d conflicts\n", 100 * s / 3.0, got, out.nConflicts);
    CHECK(s < 3.0);
}
