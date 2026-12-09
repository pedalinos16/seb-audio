// AnalysisWorker (audio thread -> analysis thread -> GUI) and formatting tests
#include "maskcore/AnalysisWorker.h"
#include "maskcore/RevealFormat.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <thread>

using namespace maskcore;

namespace {
struct Sig { std::vector<float> l, r, sl, sr; };
// main = masker (band noise 70 dB around 1-2 kHz), side chain = target (tone complex 60 dB)
Sig makeSignals(double fs, int n, bool stereoMasker = false) {
    Sig s; s.l.resize(size_t(n)); s.r.resize(size_t(n)); s.sl.resize(size_t(n)); s.sr.resize(size_t(n));
    std::mt19937 rng(3); std::normal_distribution<double> nd(0, 1);
    double lp1 = 0, lp2 = 0, hp = 0;
    const double aT = std::pow(10.0, (60.0 - 90.0) / 20.0);
    for (int i = 0; i < n; ++i) {
        double w = nd(rng); lp1 += 0.3 * (w - lp1); lp2 += 0.3 * (lp1 - lp2); hp = lp2 - hp * 0.0;
        const double m = 0.08 * lp2;
        double t = 0; for (int h = 1; h <= 8; ++h) t += aT / h * std::sin(2 * std::numbers::pi * 220.0 * h * i / fs);
        s.l[size_t(i)] = float(m); s.r[size_t(i)] = float(stereoMasker ? -m : m);
        s.sl[size_t(i)] = float(t); s.sr[size_t(i)] = float(t);
    }
    return s;
}
void feed(AnalysisWorker& w, const Sig& s, int n, int block, int64_t hostStart, bool runInline,
          int64_t jumpAt = -1, int64_t jumpTo = 0) {
    int64_t host = hostStart;
    for (int p = 0; p < n; p += block) {
        const int len = std::min(block, n - p);
        if (jumpAt >= 0 && p >= jumpAt && p < jumpAt + block) host = jumpTo;
        const float* m[2] = { s.l.data() + p, s.r.data() + p }; const float* sc[2] = { s.sl.data() + p, s.sr.data() + p };
        w.pushAudio(m, 2, sc, 2, len, host, true);
        host += len;
        if (runInline) w.processPendingForTest();
    }
}
std::vector<DisplayFrame> drain(AnalysisWorker& w) {
    std::vector<DisplayFrame> out; DisplayFrame d; while (w.display.pop(d)) out.push_back(d); return out;
}
} // namespace

TEST_CASE("worker: side-chain target masked by the main input; host time stamps", "[worker]") {
    const double fs = 48000; const int n = int(fs * 1.5);
    const auto s = makeSignals(fs, n);
    auto w = std::make_unique<AnalysisWorker>();
    w->prepare(fs, 512, defaultTuning(), false);
    w->targetIsMain = false; w->stereo = int(StereoAnalysis::Mono);
    std::vector<DisplayFrame> all;
    for (int p = 0; p < n; p += 512 * 8) {
        Sig part; const int len = std::min(512 * 8, n - p);
        part.l.assign(s.l.begin() + p, s.l.begin() + p + len); part.r.assign(s.r.begin() + p, s.r.begin() + p + len);
        part.sl.assign(s.sl.begin() + p, s.sl.begin() + p + len); part.sr.assign(s.sr.begin() + p, s.sr.begin() + p + len);
        feed(*w, part, len, 512, 100000 + p, true);
        auto d = drain(*w); all.insert(all.end(), d.begin(), d.end());   // the GUI drains regularly (ring of 64)
    }
    REQUIRE(all.size() > 400);
    const auto& d = all.back();
    std::printf("worker: target %.2f sone alone, %.2f in the mix (loss %.0f %%), masker %.2f sone, levels %.1f / %.1f dB SPL\n",
                d.stlTarget, d.stlPartial, d.lossPercent, d.stlMasker, d.targetLevelDb, d.maskerLevelDb);
    CHECK(d.stlTarget > 1.0); CHECK(d.stlMasker > 1.0);
    CHECK(d.lossPercent > 5.0); CHECK(d.lossPercent < 100.0);
    CHECK(d.targetLevelDb == Catch::Approx(60.0 + 10 * std::log10(1.0 + 1 / 4.0 + 1 / 9.0 + 1 / 16.0 + 1 / 25.0 + 1 / 36.0 + 1 / 49.0 + 1 / 64.0)).margin(0.5));
    // time stamps: host = stream + offset, frames in order
    for (size_t i = 1; i < all.size(); ++i) {
        CHECK(all[i].stream > all[i - 1].stream);
        CHECK(all[i].host - all[i].stream == 100000);
    }
    CHECK(w->overruns.load() == 0);
}

TEST_CASE("worker: transport jump is reflected in the frame time stamps", "[worker]") {
    const double fs = 48000; const int n = int(fs * 0.6);
    const auto s = makeSignals(fs, n);
    auto w = std::make_unique<AnalysisWorker>();
    w->prepare(fs, 256, defaultTuning(), false);
    // feed block by block, draining like the GUI does
    std::vector<DisplayFrame> all;
    int64_t host = 0;
    for (int p = 0; p < n; p += 256) {
        if (p == 256 * 60) host = 5000000;
        const float* m[2] = { s.l.data() + p, s.r.data() + p }; const float* sc[2] = { s.sl.data() + p, s.sr.data() + p };
        w->pushAudio(m, 2, sc, 2, std::min(256, n - p), host, true); host += 256;
        w->processPendingForTest();
        auto d = drain(*w); all.insert(all.end(), d.begin(), d.end());
    }
    // frames whose centre lies after the jump block carry host times near 5 000 000, earlier ones the old time line
    bool sawJump = false;
    for (auto& d : all) if (d.stream < 256 * 60) CHECK(d.host == d.stream);
    for (auto& d : all) if (d.stream >= 256 * 61) { CHECK(d.host >= 5000000); CHECK(d.host < 5000000 + n); sawJump = true; }
    CHECK(sawJump);
}

TEST_CASE("worker: analysis thread delivers frames; stereo modes agree for a centred source", "[worker][thread]") {
    const double fs = 48000; const int n = int(fs * 1.0);
    const auto s = makeSignals(fs, n);
    double loud[3]{};
    for (int mode = 0; mode < 3; ++mode) {
        auto w = std::make_unique<AnalysisWorker>();
        w->prepare(fs, 512);   // with thread
        w->stereo = mode;
        std::vector<DisplayFrame> all;
        for (int p = 0; p < n; p += 512) {
            const float* m[2] = { s.l.data() + p, s.r.data() + p }; const float* sc[2] = { s.sl.data() + p, s.sr.data() + p };
            w->pushAudio(m, 2, sc, 2, std::min(512, n - p), p, true);
            std::this_thread::sleep_for(std::chrono::microseconds(1500));
            auto d = drain(*w); all.insert(all.end(), d.begin(), d.end());
        }
        for (int k = 0; k < 300; ++k) {   // let the thread finish the queue (slow CI machines)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            auto d = drain(*w); all.insert(all.end(), d.begin(), d.end());
        }
        w->stop();
        REQUIRE(all.size() > 100);
        loud[mode] = all[all.size() / 2 + 50].stlTarget;
        std::printf("stereo mode %d: %zu frames, target %.2f sone\n", mode, all.size(), loud[mode]);
    }
    CHECK(loud[1] == Catch::Approx(loud[0]).epsilon(0.03));   // L/R: two ears of one each
    CHECK(loud[2] == Catch::Approx(loud[0]).epsilon(0.03));   // M/S: side = 0
}

TEST_CASE("formatting: units, no raw floats, zero for near-zero values", "[format]") {
    using namespace reveal::fmt;
    CHECK(db(-0.04) == "0.0 dB"); CHECK(db(-0.06) == "-0.1 dB"); CHECK(db(1e-12) == "0.0 dB"); CHECK(db(30) == "30.0 dB");
    CHECK(dbSigned(0.0) == "0.0 dB"); CHECK(dbSigned(3.25) == "+3.3 dB"); CHECK(dbSigned(-1e-9) == "0.0 dB"); CHECK(dbSigned(-12) == "-12.0 dB");
    CHECK(dbSpl(70) == "70 dB SPL"); CHECK(dbSpl(110) == "110 dB SPL"); CHECK(dbSpl(90.4) == "90 dB SPL");
    CHECK(hz(20) == "20 Hz"); CHECK(hz(999.6) == "1000 Hz"); CHECK(hz(1000) == "1.00 kHz"); CHECK(hz(20000) == "20.0 kHz");
    CHECK(ms(0.0001) == "0.0 ms"); CHECK(ms(5) == "5.0 ms"); CHECK(ms(250) == "250 ms"); CHECK(ms(2000) == "2.00 s");
    CHECK(sone(0.0) == "0.00 sone"); CHECK(sone(1e-7) == "0.00 sone"); CHECK(sone(-3) == "0.00 sone"); CHECK(sone(1.234) == "1.23 sone");
    CHECK(sone(57.24) == "57.2 sone"); CHECK(sone(340.6) == "341 sone");
    CHECK(phon(-5) == "0 phon"); CHECK(phon(40.2) == "40 phon");
    CHECK(percent(99.96) == "100 %"); CHECK(percent(-0.2) == "0 %");
    CHECK(db(std::nan("")) == "0.0 dB"); CHECK(db(1e300) == "1000000000.0 dB");
    for (double v : { 1e-20, -1e-20, 1e20, 123456.789 })
        for (const auto& s : { db(v), sone(v), hz(std::abs(v)), ms(std::abs(v)), phon(v), percent(v) }) {
            bool sci = false;   // never scientific notation: no digit followed by e / E
            for (size_t i = 1; i < s.size(); ++i) sci |= (s[i] == 'e' || s[i] == 'E') && std::isdigit(static_cast<unsigned char>(s[i - 1]));
            CHECK(!sci);
            CHECK(s.find(' ') != std::string::npos);   // always a unit
        }
}
