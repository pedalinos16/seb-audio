// align-cli — align one or more dub recordings to a guide and export the aligned dubs (WAV).
//
//   align-cli --guide guide.wav [options] dub1.wav [dub2.wav ...]
//     --out-dir DIR        output folder (default: next to each dub), file name <dub>_aligned.wav
//     --out FILE           output file (single dub only)
//     --flex PCT           Flexibility 0..100 %        (default 50)
//     --max-shift MS       Max shift 10..1000 ms       (default 250)
//     --transient PCT      Transient protection 0..100 % (default 50)
//     --pitch MODE         pitch alignment: off | contour (note pitch and vibrato follow the guide) |
//                          notes (note pitch follows, the dub keeps its own vibrato)   (default off)
//     --pitch-amount PCT   0..100 % (default 100)
//     --level PCT          level match 0..100 % (default 0 = off)
//     --pitch-range CENTS  larger guide/dub differences are not corrected (default 150 = unison doubles; 1200 = all)
//     --bits 24|32         output format (default 32 = float)
//     --map-csv FILE       write the warp map (guide_s, dub_s) of the (last) dub
//     --pitch-csv FILE     write guide / dub pitch and the applied correction (with --pitch)
//     --scale auto|single|multi   DTW resolution (default auto: multiscale for long files)
//     --no-render          analysis only (with --map-csv)
//     --quiet              no progress output
//   align-cli render --in dub.wav --map map.csv --out out.wav --frames N [--varispeed | --pv]
//     renders a file through a given warp map (test material generation: WSOLA, --pv phase vocoder, or cubic varispeed)
// A JSON summary per dub is printed to stdout.
#include "AlignCore.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {
[[noreturn]] void usage(const char* msg = nullptr) {
    if (msg) std::fprintf(stderr, "error: %s\n", msg);
    std::fprintf(stderr, "usage: align-cli --guide GUIDE.wav [--out-dir DIR | --out FILE] [--flex PCT] [--max-shift MS]\n"
                         "                 [--transient PCT] [--pitch off|contour|notes] [--pitch-amount PCT] [--level PCT]\n"
                         "                 [--bits 24|32] [--map-csv FILE] [--pitch-csv FILE] [--scale auto|single|multi]\n"
                         "                 [--no-render] [--quiet] DUB.wav [DUB2.wav ...]\n"
                         "       align-cli render --in DUB.wav --map MAP.csv --out OUT.wav --frames N [--varispeed | --pv]\n");
    std::exit(2);
}

std::string stem(const std::string& p) {
    const size_t s = p.find_last_of("/\\"); std::string n = s == std::string::npos ? p : p.substr(s + 1);
    const size_t d = n.find_last_of('.'); return d == std::string::npos ? n : n.substr(0, d);
}
std::string dirOf(const std::string& p) {
    const size_t s = p.find_last_of("/\\"); return s == std::string::npos ? "." : p.substr(0, s);
}

align::WarpMap readMapCsv(const std::string& path, double hopSec) {
    std::ifstream in(path); if (!in) throw std::runtime_error("cannot read " + path);
    std::vector<std::pair<double, double>> pts; std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || !(std::isdigit(static_cast<unsigned char>(line[0])) || line[0] == '-' || line[0] == '.')) continue;
        std::istringstream ss(line); double a, b; char c;
        if (ss >> a >> c >> b) pts.push_back({ a, b });
    }
    if (pts.size() < 2) throw std::runtime_error("map has fewer than 2 points");
    align::WarpMap m; m.hopSec = hopSec;
    const int n = int(std::ceil(pts.back().first / hopSec)) + 1;
    size_t k = 0;
    for (int i = 0; i < n; ++i) {
        const double t = i * hopSec;
        while (k + 2 < pts.size() && pts[k + 1].first < t) ++k;
        const auto [t0, d0] = pts[k]; const auto [t1, d1] = pts[k + 1];
        const double f = (t - t0) / (t1 - t0);
        m.dubFrame.push_back((d0 + f * (d1 - d0)) / hopSec);
    }
    return m;
}

void writeMapCsv(const std::string& path, const align::WarpMap& m) {
    FILE* f = std::fopen(path.c_str(), "w"); if (!f) throw std::runtime_error("cannot write " + path);
    std::fprintf(f, "guide_s,dub_s\n");
    for (size_t i = 0; i < m.dubFrame.size(); ++i) std::fprintf(f, "%.6f,%.6f\n", double(i) * m.hopSec, m.dubFrame[i] * m.hopSec);
    std::fclose(f);
}

int renderMode(int argc, char** argv) {
    std::string in, map, out; long frames = -1; bool vari = false, pv = false;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { if (i + 1 >= argc) usage(("missing value for " + a).c_str()); return argv[++i]; };
        if (a == "--in") in = next(); else if (a == "--map") map = next(); else if (a == "--out") out = next();
        else if (a == "--frames") frames = std::atol(next().c_str()); else if (a == "--varispeed") vari = true; else if (a == "--pv") pv = true;
        else usage(("unknown option " + a).c_str());
    }
    if (in.empty() || map.empty() || out.empty()) usage("render needs --in, --map and --out");
    const align::Audio a = align::readWav(in);
    const align::WarpMap m = readMapCsv(map, 0.001);
    const size_t n = frames > 0 ? size_t(frames) : a.frames();
    align::Audio o;
    if (vari) { o.rate = a.rate; for (const auto& c : a.ch) o.ch.push_back(align::warpSignal(c, a.rate, m, n)); }
    else { align::StretchOptions so; so.phaseVocoder = pv; o = align::renderAligned(a, m, n, so); }
    align::writeWav(out, o, 32);
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc > 1 && std::string(argv[1]) == "render") return renderMode(argc, argv);
        std::string guidePath, outDir, outFile, mapCsv, pitchCsv;
        align::AlignParams p; int bits = 32; bool render = true, quiet = false;
        std::vector<std::string> dubs;
        for (int i = 1; i < argc; ++i) {
            const std::string a = argv[i];
            auto next = [&]() -> std::string { if (i + 1 >= argc) usage(("missing value for " + a).c_str()); return argv[++i]; };
            auto num = [&](double lo, double hi) {
                const std::string v = next(); char* e = nullptr; const double x = std::strtod(v.c_str(), &e);
                if (!e || *e || x < lo || x > hi) usage((a + " must be a number in [" + std::to_string(int(lo)) + ", " + std::to_string(int(hi)) + "]").c_str());
                return x;
            };
            if (a == "--guide") guidePath = next();
            else if (a == "--out-dir") outDir = next();
            else if (a == "--out") outFile = next();
            else if (a == "--flex") p.flexibility = num(0, 100);
            else if (a == "--max-shift") p.maxShiftMs = num(10, 1000);
            else if (a == "--transient") p.transientProtect = num(0, 100);
            else if (a == "--bits") bits = int(num(24, 32));
            else if (a == "--pitch") {
                const std::string v = next();
                p.pitch = v == "off" ? align::AlignParams::Pitch::Off : v == "contour" ? align::AlignParams::Pitch::Contour
                        : v == "notes" ? align::AlignParams::Pitch::Notes : (usage("--pitch must be off, contour or notes"), p.pitch);
            }
            else if (a == "--pitch-amount") p.pitchAmount = num(0, 100);
            else if (a == "--level") p.levelMatch = num(0, 100);
            else if (a == "--pitch-range") p.pitchRangeCents = num(10, 1200);
            else if (a == "--pitch-csv") pitchCsv = next();
            else if (a == "--map-csv") mapCsv = next();
            else if (a == "--scale") {
                const std::string v = next();
                p.scale = v == "single" ? align::AlignParams::Scale::Single : v == "multi" ? align::AlignParams::Scale::Multi
                        : v == "auto" ? align::AlignParams::Scale::Auto : (usage("--scale must be auto, single or multi"), p.scale);
            }
            else if (a == "--no-render") render = false;
            else if (a == "--quiet") quiet = true;
            else if (a == "-h" || a == "--help") usage();
            else if (!a.empty() && a[0] == '-') usage(("unknown option " + a).c_str());
            else dubs.push_back(a);
        }
        if (guidePath.empty() || dubs.empty()) usage("need --guide and at least one dub");
        if (!outFile.empty() && dubs.size() > 1) usage("--out works with one dub only; use --out-dir");

        auto prog = [&](const char* what) -> align::Progress {
            if (quiet) return {};
            return [what, last = -1](double x) mutable {
                const int pc = int(x * 100);
                if (pc / 10 != last / 10) { std::fprintf(stderr, "\r%s %3d %%", what, pc); std::fflush(stderr); last = pc; }
                return true;
            };
        };
        align::Aligner al;
        const auto t0 = std::chrono::steady_clock::now();
        al.setGuide(align::readWav(guidePath), prog("guide"));
        const double guideSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (!quiet) std::fprintf(stderr, "\n");
        std::printf("[\n");
        for (size_t k = 0; k < dubs.size(); ++k) {
            const align::Audio dub = align::readWav(dubs[k]);
            const align::AlignResult r = al.align(dub, p, prog(stem(dubs[k]).c_str()), render);
            if (!quiet) std::fprintf(stderr, "\n");
            std::string out;
            if (render) {
                out = !outFile.empty() ? outFile : (outDir.empty() ? dirOf(dubs[k]) : outDir) + "/" + stem(dubs[k]) + "_aligned.wav";
                align::writeWav(out, r.aligned, bits);
            }
            if (!mapCsv.empty()) writeMapCsv(mapCsv, r.map);
            if (!pitchCsv.empty()) {   // guide pitch, dub pitch on the guide timeline, applied correction (cents; -1 = unvoiced)
                FILE* f = std::fopen(pitchCsv.c_str(), "w"); if (!f) throw std::runtime_error("cannot write " + pitchCsv);
                std::fprintf(f, "guide_s,guide_cents,dub_cents,correction_cents\n");
                const auto& gp = al.guidePitch().cents;
                for (size_t i = 0; i < gp.size(); ++i)
                    std::fprintf(f, "%.3f,%.1f,%.1f,%.1f\n", double(i) * r.map.hopSec, double(gp[i]),
                                 i < r.dubPitchMapped.size() ? double(r.dubPitchMapped[i]) : -1.0, i < r.pitchCorr.size() ? double(r.pitchCorr[i]) : 0.0);
                std::fclose(f);
            }
            double maxOff = 0, sumOff = 0;
            for (size_t i = 0; i < r.map.dubFrame.size(); ++i) {
                const double o = std::fabs(r.map.dubFrame[i] - double(i)) * r.map.hopSec * 1000.0;
                maxOff = std::max(maxOff, o); sumOff += o;
            }
            std::printf("  {\"dub\": \"%s\", \"out\": \"%s\", \"guide_analysis_s\": %.3f, \"analysis_s\": %.3f, \"render_s\": %.3f, "
                        "\"multiscale\": %s, \"mean_abs_shift_ms\": %.1f, \"max_abs_shift_ms\": %.1f}%s\n",
                        dubs[k].c_str(), out.c_str(), guideSec, r.analysisSec, r.renderSec, r.multiscale ? "true" : "false",
                        sumOff / double(std::max<size_t>(1, r.map.dubFrame.size())), maxOff, k + 1 < dubs.size() ? "," : "");
        }
        std::printf("]\n");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "\nerror: %s\n", e.what());
        return 1;
    }
}
