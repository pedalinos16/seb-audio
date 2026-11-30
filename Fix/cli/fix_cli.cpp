// fix-cli: runs the Fix modules offline on WAV files (for evaluation and listening examples).
//   fix-cli hum <in.wav> <out.wav> [--base auto|50|60|<Hz>] [--harmonics N] [--fundamental dB] [--harmonics-db dB]
//                                  [--slope dB/oct] [--q Q] [--protect] [--linear] [--delta]
//                                  [--also truth.wav --also-out truth_out.wav]   (evaluation: filter a ground truth alike, mono)
//   fix-cli plosive <in.wav> <out.wav> [--sensitivity %] [--strength %] [--limit Hz] [--mode gentle|strong] [--delta]
//                                  [--also truth.wav --also-out truth_out.wav]
//   fix-cli breath <in.wav> <out.wav> [--mode gain|target] [--gain dB] [--target dBFS] [--fade ms] [--sensitivity %] [--delta]
//   fix-cli click <in.wav> <out.wav> [--mode clicks|mouth] [--sensitivity 0..10] [--widen ms] [--skew -1..1] [--delta]
//   fix-cli crackle <in.wav> <out.wav> [--amount %] [--quality low|medium|high] [--delta]
//   fix-cli clip <in.wav> <out.wav> [--threshold dBFS (manual; default auto)] [--quality 1..8] [--gain dB] [--no-auto-gain] [--delta]
//   fix-cli noise <in.wav> <out.wav> [--reduction dB] [--tonal dB] [--threshold dB] [--artifact %] [--learn noise.wav] [--delta]
// The output is latency-compensated (same length and alignment as the input). A JSON status line goes to stdout.
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <map>
#include <thread>
#include "HumEngine.h"
#include "PlosiveEngine.h"
#include "BreathEngine.h"
#include "ClickEngine.h"
#include "CrackleEngine.h"
#include "ClipEngine.h"
#include "NoiseEngine.h"
#include "Wav.h"

using namespace fixcli;

static int usage() {
    std::cerr << "usage: fix-cli hum <in.wav> <out.wav> [--base auto|50|60|<Hz>] [--harmonics N] [--fundamental dB]\n"
                 "                    [--harmonics-db dB] [--slope dB/oct] [--q Q] [--protect] [--linear] [--delta]\n"
                 "       fix-cli plosive <in.wav> <out.wav> [--sensitivity %] [--strength %] [--limit Hz] [--mode gentle|strong] [--delta]\n"
                 "       fix-cli breath <in.wav> <out.wav> [--mode gain|target] [--gain dB] [--target dBFS] [--fade ms] [--sensitivity %] [--delta]\n"
                 "       fix-cli click <in.wav> <out.wav> [--mode clicks|mouth] [--sensitivity 0..10] [--widen ms] [--skew -1..1] [--delta]\n"
                 "       fix-cli crackle <in.wav> <out.wav> [--amount %] [--quality low|medium|high] [--delta]\n"
                 "       fix-cli clip <in.wav> <out.wav> [--threshold dBFS] [--quality 1..8] [--gain dB] [--no-auto-gain] [--delta]\n"
                 "       fix-cli noise <in.wav> <out.wav> [--reduction dB] [--tonal dB] [--threshold dB] [--artifact %] [--learn noise.wav] [--delta]\n"
                 "       (hum, plosive, breath, noise: --also truth.wav --also-out truth_out.wav)\n";
    return 2;
}

static int runHum(const Audio& in, Audio& out, const std::map<std::string, std::string>& opt) {
    fixhum::Params p;
    auto num = [&](const char* k, double def) { auto it = opt.find(k); return it == opt.end() ? def : std::atof(it->second.c_str()); };
    if (auto it = opt.find("base"); it != opt.end()) {
        if (it->second == "50") p.base = fixhum::Base::Hz50; else if (it->second == "60") p.base = fixhum::Base::Hz60;
        else if (it->second != "auto") { p.base = fixhum::Base::Manual; p.manualHz = std::atof(it->second.c_str()); }
    }
    p.harmonics = int(num("harmonics", p.harmonics)); p.fundamentalDb = num("fundamental", p.fundamentalDb); p.harmonicsDb = num("harmonics-db", p.harmonicsDb);
    p.slopeDbPerOct = num("slope", p.slopeDbPerOct); p.q = num("q", p.q);
    p.protect = opt.count("protect") > 0; p.linearPhase = opt.count("linear") > 0; p.deltaOnly = opt.count("delta") > 0;
    // --also <truth.wav> <truth_out.wav>: a ground-truth signal (e.g. the hum alone) is filtered exactly like the input
    // (mono mix of both; the analysis sees only the input), so the hum residual and the signal damage are measured exactly
    Audio work = in, truth;
    const bool also = opt.count("also") > 0;
    if (also) {
        truth = readWav(opt.at("also"));
        auto mono = [](const Audio& a) { std::vector<double> m(a.frames(), 0.0); for (auto& c : a.ch) for (size_t i = 0; i < m.size(); ++i) m[i] += c[i] / double(a.ch.size()); return m; };
        work.ch = { mono(in), mono(truth) }; work.ch[1].resize(work.ch[0].size(), 0.0);
    }
    const Audio& src = work;
    const int nch = int(std::min<size_t>(2, src.ch.size())), block = 512;
    fixhum::HumEngine e; e.setNonRealtime(true); e.setParams(p); e.prepare(in.rate, block, nch); e.setParams(p); e.reset();
    if (also) e.setAnalysisChannels(1);
    const int L = e.latencySamples(); const size_t n = in.frames(), total = n + size_t(L);
    out.rate = in.rate; out.ch.assign(size_t(nch), std::vector<double>(n));
    std::vector<std::vector<double>> buf(static_cast<size_t>(nch), std::vector<double>(static_cast<size_t>(block)));
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t s = 0; s < total; s += size_t(block)) {
        const int m = int(std::min<size_t>(size_t(block), total - s));
        double* ptr[2] {};
        for (int c = 0; c < nch; ++c) {
            for (int i = 0; i < m; ++i) buf[size_t(c)][size_t(i)] = s + size_t(i) < n ? src.ch[size_t(c)][s + size_t(i)] : 0.0;
            ptr[c] = buf[size_t(c)].data();
        }
        e.process(ptr, nch, m);
        if (opt.count("trace") && (s / size_t(block)) % 47 == 0) {   // ~0.5 s status trace on stderr
            const auto st = e.status();
            std::fprintf(stderr, "t %6.2f f %.3f fam %d locked %d prom %5.1f applied", double(s) / in.rate, st.frequency, st.family, int(st.locked), st.prominenceDb);
            for (int k = 0; k < std::min(p.harmonics, 12); ++k) std::fprintf(stderr, " %4.1f", st.appliedDb[size_t(k)]);
            std::fprintf(stderr, "\n");
        }
        for (int c = 0; c < nch; ++c)
            for (int i = 0; i < m; ++i) { const long o = long(s) + i - L; if (o >= 0 && size_t(o) < n) out.ch[size_t(c)][size_t(o)] = buf[size_t(c)][size_t(i)]; }
    }
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (also) { Audio t; t.rate = in.rate; t.ch = { out.ch[1] }; writeWav(opt.at("also-out"), t); out.ch.resize(1); }
    const auto st = e.status();
    std::printf("{\"module\":\"hum\",\"family\":%d,\"frequency\":%.3f,\"locked\":%s,\"prominence_db\":%.1f,\"latency\":%d,\"realtime_factor\":%.1f,\"applied_db\":[",
                st.family, st.frequency, st.locked ? "true" : "false", st.prominenceDb, L, (double(n) / in.rate) / std::max(1e-9, sec));
    for (int k = 0; k < p.harmonics; ++k) std::printf("%s%.1f", k ? "," : "", st.appliedDb[size_t(k)]);
    std::printf("]}\n");
    return 0;
}

// mono mix of the input plus an optional ground truth riding along (analysis on channel 0 only)
static Audio withTruth(const Audio& in, const std::map<std::string, std::string>& opt, bool& also) {
    also = opt.count("also") > 0; if (!also) return in;
    auto mono = [](const Audio& a) { std::vector<double> m(a.frames(), 0.0); for (auto& c : a.ch) for (size_t i = 0; i < m.size(); ++i) m[i] += c[i] / double(a.ch.size()); return m; };
    Audio w; w.rate = in.rate; w.ch = { mono(in), mono(readWav(opt.at("also"))) }; w.ch[1].resize(w.ch[0].size(), 0.0); return w;
}
// runs any engine with prepare / process / latencySamples, latency-compensated
template <typename Engine>
static void render(Engine& e, const Audio& src, Audio& out, int nch, int L) {
    const int block = 512; const size_t n = src.frames(), total = n + size_t(L);
    out.rate = src.rate; out.ch.assign(size_t(nch), std::vector<double>(n));
    std::vector<std::vector<double>> buf(static_cast<size_t>(nch), std::vector<double>(static_cast<size_t>(block)));
    for (size_t s = 0; s < total; s += size_t(block)) {
        const int m = int(std::min<size_t>(size_t(block), total - s)); double* ptr[2] {};
        for (int c = 0; c < nch; ++c) { for (int i = 0; i < m; ++i) buf[size_t(c)][size_t(i)] = s + size_t(i) < n ? src.ch[size_t(c)][s + size_t(i)] : 0.0; ptr[c] = buf[size_t(c)].data(); }
        e.process(ptr, nch, m);
        for (int c = 0; c < nch; ++c) for (int i = 0; i < m; ++i) { const long o = long(s) + i - L; if (o >= 0 && size_t(o) < n) out.ch[size_t(c)][size_t(o)] = buf[size_t(c)][size_t(i)]; }
    }
}

static int runPlosive(const Audio& in, Audio& out, const std::map<std::string, std::string>& opt) {
    fixplosive::Params p;
    auto num = [&](const char* k, double def) { auto it = opt.find(k); return it == opt.end() ? def : std::atof(it->second.c_str()); };
    p.sensitivity = num("sensitivity", p.sensitivity); p.strength = num("strength", p.strength); p.freqLimitHz = num("limit", p.freqLimitHz);
    if (auto it = opt.find("mode"); it != opt.end() && it->second == "strong") p.mode = fixplosive::Mode::Strong;
    p.deltaOnly = opt.count("delta") > 0;
    bool also = false; const Audio src = withTruth(in, opt, also);
    const int nch = int(std::min<size_t>(2, src.ch.size()));
    fixplosive::PlosiveEngine e; e.setParams(p); e.prepare(in.rate, 512, nch); e.setParams(p); e.reset();
    if (also) e.setAnalysisChannels(1);
    std::vector<long> ev; ev.reserve(100000); e.eventLog = &ev;
    const auto t0 = std::chrono::steady_clock::now();
    render(e, src, out, nch, e.latencySamples());
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (also) { Audio t; t.rate = in.rate; t.ch = { out.ch[1] }; writeWav(opt.at("also-out"), t); out.ch.resize(1); }
    std::printf("{\"module\":\"plosive\",\"events\":%d,\"latency\":%d,\"realtime_factor\":%.1f,\"event_times\":[", e.eventCount.load(), e.latencySamples(), (double(in.frames()) / in.rate) / std::max(1e-9, sec));
    for (size_t i = 0; i < ev.size(); ++i) std::printf("%s%.3f", i ? "," : "", double(std::max(0L, ev[i])) / in.rate);
    std::printf("]}\n");
    return 0;
}

static int runBreath(const Audio& in, Audio& out, const std::map<std::string, std::string>& opt) {
    fixbreath::Params p;
    auto num = [&](const char* k, double def) { auto it = opt.find(k); return it == opt.end() ? def : std::atof(it->second.c_str()); };
    if (auto it = opt.find("mode"); it != opt.end() && it->second == "target") p.mode = fixbreath::Mode::Target;
    p.gainDb = num("gain", p.gainDb); p.targetDb = num("target", p.targetDb); p.fadeMs = num("fade", p.fadeMs); p.sensitivity = num("sensitivity", p.sensitivity);
    p.deltaOnly = opt.count("delta") > 0;
    bool also = false; const Audio src = withTruth(in, opt, also);
    const int nch = int(std::min<size_t>(2, src.ch.size()));
    fixbreath::BreathEngine e; e.setParams(p); e.prepare(in.rate, 512, nch); e.setParams(p); e.reset();
    if (also) e.setAnalysisChannels(1);
    std::vector<long> ev; ev.reserve(100000); e.eventLog = &ev;
    const auto t0 = std::chrono::steady_clock::now();
    render(e, src, out, nch, e.latencySamples());
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (also) { Audio t; t.rate = in.rate; t.ch = { out.ch[1] }; writeWav(opt.at("also-out"), t); out.ch.resize(1); }
    std::printf("{\"module\":\"breath\",\"events\":%d,\"latency\":%d,\"realtime_factor\":%.1f,\"event_times\":[", e.breathCount.load(), e.latencySamples(), (double(in.frames()) / in.rate) / std::max(1e-9, sec));
    for (size_t i = 0; i < ev.size(); ++i) std::printf("%s%.3f", i ? "," : "", double(std::max(0L, ev[i])) / in.rate);
    std::printf("]}\n");
    return 0;
}

static int runClick(const Audio& in, Audio& out, const std::map<std::string, std::string>& opt) {
    fixclick::Params p;
    auto num = [&](const char* k, double def) { auto it = opt.find(k); return it == opt.end() ? def : std::atof(it->second.c_str()); };
    if (auto it = opt.find("mode"); it != opt.end() && it->second == "mouth") { p.mode = fixclick::Mode::Mouth; p.maxLenMs = 5; }
    p.sensitivity = num("sensitivity", p.mode == fixclick::Mode::Mouth ? 6.0 : p.sensitivity); p.widenMs = num("widen", p.widenMs); p.skew = num("skew", p.skew);
    if (opt.count("delta")) p.listen = fixclick::Listen::Clicks;
    // (a repair is an interpolation, not a filter: no ground truth can ride along - compare the output with the clean file)
    const int nch = int(std::min<size_t>(2, in.ch.size()));
    fixclick::ClickEngine e; e.setParams(p); e.prepare(in.rate, 512, nch); e.setParams(p); e.reset();
    const auto t0 = std::chrono::steady_clock::now();
    render(e, in, out, nch, e.latencySamples());
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("{\"module\":\"click\",\"events\":%d,\"latency\":%d,\"realtime_factor\":%.1f,\"repairs\":[", e.totalRepairs.load(), e.latencySamples(), (double(in.frames()) / in.rate) / std::max(1e-9, sec));
    const int nev = std::min(e.eventWrite.load(), fixclick::ClickEngine::kEvents);
    for (int k = 0; k < nev; ++k) std::printf("%s[%lld,%d]", k ? "," : "", (long long)e.events[k].pos, e.events[k].len);
    std::printf("]}\n");
    return 0;
}

static int runCrackle(const Audio& in, Audio& out, const std::map<std::string, std::string>& opt) {
    fixcrackle::Params p;
    if (auto it = opt.find("amount"); it != opt.end()) p.amount = std::atof(it->second.c_str());
    if (auto it = opt.find("quality"); it != opt.end()) p.quality = it->second == "low" ? fixcrackle::Quality::Low : it->second == "high" ? fixcrackle::Quality::High : fixcrackle::Quality::Medium;
    p.deltaOnly = opt.count("delta") > 0;
    const int nch = int(std::min<size_t>(2, in.ch.size()));
    fixcrackle::CrackleEngine e; e.setParams(p); e.prepare(in.rate, 512, nch); e.setParams(p); e.reset();
    const auto t0 = std::chrono::steady_clock::now();
    render(e, in, out, nch, e.latencySamples());
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("{\"module\":\"crackle\",\"events\":%d,\"latency\":%d,\"realtime_factor\":%.1f}\n", e.totalRepairs(), e.latencySamples(), (double(in.frames()) / in.rate) / std::max(1e-9, sec));
    return 0;
}

static int runClip(const Audio& in, Audio& out, const std::map<std::string, std::string>& opt) {
    fixclip::Params p;
    if (auto it = opt.find("threshold"); it != opt.end()) { p.autoThreshold = false; p.thresholdDb = std::atof(it->second.c_str()); }
    if (auto it = opt.find("quality"); it != opt.end()) p.quality = std::atoi(it->second.c_str());
    if (auto it = opt.find("gain"); it != opt.end()) p.outputGainDb = std::atof(it->second.c_str());
    p.autoGain = opt.count("no-auto-gain") == 0; p.deltaOnly = opt.count("delta") > 0;
    const int nch = int(std::min<size_t>(2, in.ch.size()));
    fixclip::ClipEngine e; e.setParams(p); e.prepare(in.rate, 512, nch); e.setParams(p); e.reset();
    const auto t0 = std::chrono::steady_clock::now();
    render(e, in, out, nch, e.latencySamples());
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("{\"module\":\"clip\",\"clip_level_db\":%.2f,\"gain_db\":%.2f,\"latency\":%d,\"realtime_factor\":%.1f}\n", e.clipLevelDb.load(), e.gainDb.load(), e.latencySamples(), (double(in.frames()) / in.rate) / std::max(1e-9, sec));
    return 0;
}

static int runNoise(const Audio& in, Audio& out, const std::map<std::string, std::string>& opt) {
    fixnoise::Params p;
    auto num = [&](const char* k, double def) { auto it = opt.find(k); return it == opt.end() ? def : std::atof(it->second.c_str()); };
    p.reductionDb = num("reduction", p.reductionDb); p.tonalReductionDb = num("tonal", p.tonalReductionDb); p.thresholdDb = num("threshold", p.thresholdDb);
    p.artifactControl = num("artifact", p.artifactControl); p.deltaOnly = opt.count("delta") > 0;
    bool also = false; const Audio src = withTruth(in, opt, also);
    const int nch = int(std::min<size_t>(2, src.ch.size()));
    fixnoise::NoiseEngine e; e.setParams(p); e.prepare(in.rate, 512, nch); e.setParams(p); e.reset();
    if (auto it = opt.find("learn"); it != opt.end()) {   // learn the profile from a noise-only file first
        const Audio nz = readWav(it->second); fixnoise::Params pl = p; pl.learn = true; e.setParams(pl);
        std::vector<double> b0(512), b1(512); double* bp[2] = { b0.data(), b1.data() };
        for (size_t s0 = 0; s0 < nz.frames(); s0 += 512) {
            const int m = int(std::min<size_t>(512, nz.frames() - s0));
            for (int i = 0; i < m; ++i) b0[size_t(i)] = b1[size_t(i)] = nz.ch[0][s0 + size_t(i)];
            e.process(bp, nch, m);
        }
        pl.learn = false; e.setParams(pl); std::fill(b0.begin(), b0.end(), 0.0); std::fill(b1.begin(), b1.end(), 0.0);
        for (int r = 0; r < 8; ++r) e.process(bp, nch, 512);   // a frame without LEARN commits the profile
        p.mode = fixnoise::Mode::Learned; const auto prof = e.learnedProfile(); e.reset(); e.setLearnedProfile(prof); e.setParams(p);
    }
    if (also) e.setAnalysisChannels(1);
    const auto t0 = std::chrono::steady_clock::now();
    render(e, src, out, nch, e.latencySamples());
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (also) { Audio t; t.rate = in.rate; t.ch = { out.ch[1] }; writeWav(opt.at("also-out"), t); out.ch.resize(1); }
    std::printf("{\"module\":\"noise\",\"latency\":%d,\"realtime_factor\":%.1f}\n", e.latencySamples(), (double(in.frames()) / in.rate) / std::max(1e-9, sec));
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 4) return usage();
    const std::string mod = argv[1];
    std::map<std::string, std::string> opt;
    for (int i = 4; i < argc; ++i) {
        std::string a = argv[i]; if (a.rfind("--", 0) != 0) return usage(); a = a.substr(2);
        if (i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0) opt[a] = argv[++i]; else opt[a] = "1";
    }
    try {
        const Audio in = readWav(argv[2]); Audio out;
        int rc = 0;
        if (mod == "hum") rc = runHum(in, out, opt);
        else if (mod == "plosive") rc = runPlosive(in, out, opt);
        else if (mod == "breath") rc = runBreath(in, out, opt);
        else if (mod == "click") rc = runClick(in, out, opt);
        else if (mod == "crackle") rc = runCrackle(in, out, opt);
        else if (mod == "clip") rc = runClip(in, out, opt);
        else if (mod == "noise") rc = runNoise(in, out, opt);
        else return usage();
        if (rc == 0) writeWav(argv[3], out);
        return rc;
    } catch (const std::exception& ex) { std::cerr << "fix-cli: " << ex.what() << "\n"; return 1; }
}
