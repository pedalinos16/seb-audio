// Offline evaluation of Reveal's multi-track analysis on real stems (one folder per song, one WAV per stem; the file
// name without extension is the stem's name, e.g. vocal.wav, drums.wav, guitar.wav). WAV: 48 kHz, 2 channels, float32
// (tools/reveal_corpus/fetch_stems.py writes exactly this). Not part of the automatic tests.
//
//   reveal_corpus_eval <song folder> [<song folder> ...]
//
// Prints per song: loudness of every stem, the "who masks whom" matrix, the conflict list over time (stability) and
// the CPU needed (analysis time / audio time, all instances together on one thread).
#include "maskcore/SessionAnalysis.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

using namespace maskcore;
namespace fs = std::filesystem;

namespace {
size_t rd(void* p, size_t sz, size_t n, FILE* f) { return std::fread(p, sz, n, f); }   // (no warn_unused_result)
struct Wav { std::vector<float> l, r; int sr = 0; };

bool readWav(const fs::path& p, Wav& w) {
    FILE* f = std::fopen(p.string().c_str(), "rb"); if (!f) return false;
    char id[4]; uint32_t sz; if (rd(id, 1, 4, f) != 4 || std::memcmp(id, "RIFF", 4)) { std::fclose(f); return false; }
    rd(&sz, 4, 1, f); rd(id, 1, 4, f);
    int fmt = 0, ch = 0, bits = 0; w.sr = 0;
    while (rd(id, 1, 4, f) == 4 && rd(&sz, 4, 1, f) == 1) {
        if (!std::memcmp(id, "fmt ", 4)) {
            std::vector<uint8_t> b(sz); rd(b.data(), 1, sz, f);
            fmt = b[0] | (b[1] << 8); ch = b[2] | (b[3] << 8); w.sr = b[4] | (b[5] << 8) | (b[6] << 16) | (b[7] << 24); bits = b[14] | (b[15] << 8);
            if (fmt == 0xFFFE && sz >= 26) fmt = b[24] | (b[25] << 8);   // extensible: sub-format
        } else if (!std::memcmp(id, "data", 4)) {
            if (fmt != 3 || bits != 32 || ch < 1 || ch > 2) { std::fclose(f); return false; }
            const size_t n = sz / (4u * unsigned(ch)); std::vector<float> d(n * size_t(ch)); rd(d.data(), 4, d.size(), f);
            w.l.resize(n); w.r.resize(n);
            for (size_t i = 0; i < n; ++i) { w.l[i] = d[i * size_t(ch)]; w.r[i] = d[i * size_t(ch) + size_t(ch - 1)]; }
            std::fclose(f); return true;
        } else std::fseek(f, long(sz + (sz & 1u)), SEEK_CUR);
    }
    std::fclose(f); return false;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: %s <song folder> [...]\n", argv[0]); return 2; }
    constexpr double kFs = 48000; constexpr int block = 512;
    int rc = 0;
    for (int a = 1; a < argc; ++a) {
        std::map<std::string, Wav> stems;
        for (auto& e : fs::directory_iterator(argv[a]))
            if (e.path().extension() == ".wav") { Wav w; if (readWav(e.path(), w) && w.sr == int(kFs)) stems[e.path().stem().string()] = std::move(w); else std::fprintf(stderr, "skipped %s (need 48 kHz float32 WAV)\n", e.path().c_str()); }
        if (stems.size() < 2) { std::fprintf(stderr, "%s: need at least 2 stems\n", argv[a]); rc = 1; continue; }
        size_t n = ~size_t(0); for (auto& [k, w] : stems) n = std::min(n, w.l.size());
        std::printf("\n=== %s: %zu stems, %.1f s ===\n", fs::path(argv[a]).lexically_normal().parent_path().filename().string().empty() ? argv[a] : fs::canonical(argv[a]).filename().c_str(), stems.size(), double(n) / kFs);

        const std::string g = "reveal-corpus-" + std::to_string(bus::currentPid()) + "-" + std::to_string(a);
        bus::SharedBus::removeRegion(g);
        const int N = int(stems.size());
        std::vector<std::unique_ptr<bus::SharedBus>> buses; std::vector<std::unique_ptr<AnalysisWorker>> workers; std::vector<std::string> names;
        for (auto& [k, w] : stems) names.push_back(k);
        // the analyzer is the first stem (alphabetical); every stem has its own instance
        for (int i = 0; i < N; ++i) {
            buses.push_back(std::make_unique<bus::SharedBus>());
            if (!buses.back()->open(g)) { std::fprintf(stderr, "cannot open the bus\n"); return 1; }
            buses.back()->claim(names[size_t(i)], i == 0 ? bus::Role::Analyzer : bus::Role::Track, uint32_t(i + 1), kFs, 2.5);
            workers.push_back(std::make_unique<AnalysisWorker>());
            workers.back()->setBus(buses.back().get());
            workers.back()->prepare(kFs, block, defaultTuning(), false);
            workers.back()->role = i == 0 ? int(bus::Role::Analyzer) : int(bus::Role::Track);
        }
        const std::vector<float> z(static_cast<size_t>(block), 0.0f);
        SessionFrame last; bool have = false; int frames = 0;
        struct Snap { double t; std::vector<std::pair<std::string, std::string>> top; std::vector<float> loss; };
        std::vector<Snap> snaps; double nextSnap = 5.0;
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t p = 0; p + size_t(block) <= n; p += size_t(block)) {
            for (int i = 0; i < N; ++i) {
                const auto& w = stems[names[size_t(i)]];
                const float* m[2] = { w.l.data() + p, w.r.data() + p }; const float* s[2] = { z.data(), z.data() };
                workers[size_t(i)]->pushAudio(m, 2, s, 2, block, int64_t(p), true);
            }
            for (auto& wk : workers) wk->processPendingForTest();
            { DisplayFrame d; while (workers[0]->display.pop(d)) {} MultiFrame mf; while (workers[0]->multi.pop(mf)) {} }
            SessionFrame sfr; while (workers[0]->sessionFrames().pop(sfr)) { last = sfr; have = true; ++frames; }
            if (have && double(p) / kFs >= nextSnap) {
                Snap sn; sn.t = double(p) / kFs;
                for (int k = 0; k < last.nConflicts; ++k) sn.top.emplace_back(last.names[last.conflicts[k].masker], last.names[last.conflicts[k].target]);
                if (std::getenv("REVEAL_CORPUS_TRACE")) {
                    std::printf("  t=%4.0f s:", sn.t);
                    for (int k = 0; k < last.nConflicts; ++k) std::printf(" [%s>%s %.0f%% x%.2f]", last.names[last.conflicts[k].masker], last.names[last.conflicts[k].target], last.conflicts[k].contribution, last.conflicts[k].timeShare);
                    std::printf("\n");
                }
                snaps.push_back(sn); nextSnap += 5.0;
            }
        }
        const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / (double(n) / kFs);
        if (!have) { std::printf("no analysis frames (stems too short or silent)\n"); rc = 1; continue; }
        constexpr int K = SessionFrame::kN;
        std::printf("loudness alone (sone / phon at the assumed 90 dB SPL full scale):\n");
        for (int i = 0; i < last.nTracks; ++i)
            std::printf("  %-10s %6.2f sone  %5.1f phon   priority %-10s  loss in the mix %3.0f %%\n", last.names[i], last.loudness[i], last.phon[i],
                        bus::priorityName(bus::Priority(last.priority[i])), last.lossMix[i]);
        std::printf("who masks whom (%% of the column track's loudness that comes back without the row track):\n            ");
        for (int b = 0; b < last.nTracks; ++b) std::printf("%-9.9s", last.names[b]);
        std::printf("\n");
        for (int a2 = 0; a2 < last.nTracks; ++a2) {
            std::printf("  %-10.10s", last.names[a2]);
            for (int b = 0; b < last.nTracks; ++b) std::printf("%8.0f ", a2 == b ? 0.0f : last.matrix[a2 * K + b]);
            std::printf("\n");
        }
        std::printf("conflicts at the end:\n");
        for (int k = 0; k < last.nConflicts; ++k) {
            const auto& c = last.conflicts[k];
            std::printf("  %-7s %-8s masks %-8s %5.0f - %-5.0f Hz  takes %2.0f %% (%3.0f %% of the time; %2.0f %% lost in the mix)  costs %.1f dB -> cut %s%.0f dB -> +%.0f %%\n",
                        c.verdict == Verdict::Strong ? "STRONG" : c.verdict == Verdict::Audible ? "AUDIBLE" : "slight", last.names[c.masker], last.names[c.target],
                        c.f1, c.f2, c.contribution, 100 * c.timeShare, c.lossPercent, c.rangeLossDb, c.cutAtLimit ? ">=" : "", c.cutDb, c.recoverPercent);
        }
        // stability: how often does the SET of (masker, target) pairs change between snapshots (order ignored)? and how
        // often does a pair leave / enter the list?
        int changes = 0;
        for (size_t i = 1; i < snaps.size(); ++i) {
            auto a1 = snaps[i].top, b1 = snaps[i - 1].top; std::sort(a1.begin(), a1.end()); std::sort(b1.begin(), b1.end());
            if (a1 != b1) ++changes;
        }
        std::printf("stability: %zu snapshots every 5 s, the set of conflict pairs changed %d times\n", snaps.size(), changes);
        std::printf("cpu: %.1f %% of one core for %d instances (%.1f %% per instance), %d session frames\n", 100 * cpu, N, 100 * cpu / N, frames);
        bus::SharedBus::removeRegion(g);
    }
    return rc;
}
