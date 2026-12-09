#pragma once
// Reveal / maskcore - multi-track masking analysis for the Analyzer view (Phase E).
// Input: aligned MultiFrames (all instances of a group, every 10 ms). Output: SessionFrames with
//   - the selected target's excitation, its masked threshold and per-band loss caused by the selected masker(s)
//     (full model incl. temporal masking: a MaskingEvaluator running at the 10-ms frame rate),
//   - per track: its loudness loss in the whole mix (all other tracks together),
//   - the matrix "who masks whom": for every pair, how much of the target's loudness comes back when that one masker is
//     removed from the mix (leave-one-out, % of the target's loudness alone) and the time share in which that is >= 5 %,
//     long-term averages over the time the target plays,
//   - the conflicts: pairs where a track takes loudness from a track that is at least as important (priority), with a
//     verdict, the frequency range where that masker matters (at most 2 octaves) and a cut as large as the loss (dB)
//     the masker causes the target in that range (3 / 6 / 9 / 12 dB), with the model's estimate of what it gets back.
//     Two equally important tracks that mask each other (e.g. drums and bass) give one conflict, the stronger direction,
//     marked as mutual; the listed direction changes only when the other one becomes clearly (25 %) stronger.
//     Rules only, no ML.
// Pure C++, runs on the analysis thread.
#include "AnalysisWorker.h"
#include <atomic>
#include <vector>

namespace maskcore {

// verdict of a conflict (rule of thumb for "should I do something about it?")
enum class Verdict : int32_t { Slight = 0, Audible = 1, Strong = 2 };
// what a track's Reveal has in its side chain (identified by correlating its side-chain level with every track's level)
enum ScState : int32_t { kScNone = -2, kScSilent = -3, kScUnknown = -1 };   // >= 0: index of the identified track

struct Conflict {
    int32_t masker = -1, target = -1;   // indices into SessionFrame tracks
    float severity = 0;                 // contribution x time share (sort key)
    float lossPercent = 0;              // the target's loudness loss in the whole mix (%)
    float contribution = 0;             // loudness of the target (% of it alone) that comes back without the masker
    float timeShare = 0;                // share of the target's playing time with contribution >= 5 %
    float f1 = 0, f2 = 0;               // range where the masker matters most (<= 2 octaves)
    float cutDb = 0;                    // suggested (maximum) cut of the masker in that range
    float rangeLossDb = 0;              // what the masker costs the target in that range (dB-equivalent loudness)
    float recoverPercent = 0;           // estimated loudness of the target regained by that cut (% of it alone)
    bool cutAtLimit = false;            // the masker costs more than 12 dB there: it is far louder than the target
    Verdict verdict = Verdict::Slight;
    bool recommended = false;           // audible or strong: worth trying (always check by ear)
    bool mutual = false;                // the target also masks the masker (equal priority): only this, the stronger direction, is listed
    float mutualContribution = 0;       // ... and that is how much of the masker's loudness the target takes (%)
};

struct SessionFrame {
    static constexpr int kN = kMaxTracks + 1;
    int64_t host = 0; int32_t nTracks = 0, nch = 0;
    uint64_t owners[kN] {}; int32_t slots[kN] {}; uint32_t colours[kN] {}; char names[kN][bus::kNameLen] {};
    int32_t target = 0, masker = -1;   // selected pair (masker -1 = all other tracks)
    float targetDb[kFrameChannels] {}, maskerDb[kFrameChannels] {}, thresholdDb[kFrameChannels] {};
    float marginDb[kFrameChannels] {}, lossDb[kFrameChannels] {};
    float targetStl = 0, targetPartial = 0, lossPercent = 0;
    float loudness[kN] {}, phon[kN] {};   // short-term loudness of every track on its own (sone, phon)
    float lossMix[kN] {};              // long-term loudness loss of every track in the whole mix (%)
    int32_t priority[kN] {};           // bus::Priority of every track
    float matrix[kN * kN] {};          // [masker * kN + target]: loudness of the target (%) that comes back without the masker
    float share[kN * kN] {};           // time share (0..1) with that >= 5 %
    int32_t nConflicts = 0; Conflict conflicts[8];
    int32_t scOf[kN] {};               // side chain of each track's Reveal: ScState or the index of the identified track
    float scMatch[kN] {};              // correlation of that identification (0..1)
};

class SessionAnalysis {
public:
    void prepare(const MaskTuning& t, double sampleRate, int frameHopSamples);
    // selection by owner token (0 = this instance as target / all others as maskers); any thread
    std::atomic<uint64_t> targetOwner { 0 }, maskerOwner { 0 };
    std::atomic<bool> levelModel { false };   // calibration-free Level model for the pair and the matrix
    bool push(const MultiFrame& m, SessionFrame& out) noexcept;   // true when `out` is valid
    void reset() noexcept;
private:
    static constexpr int kCuts = 4;
    static constexpr float kCutDb[kCuts] = { 3.0f, 6.0f, 9.0f, 12.0f };
    struct Pair {   // masker slot a -> target slot b; long-term averages while b plays
        float contrib = 0, share = 0, active = 0;   // % of b's loudness that comes back without a; share >= 5 %; seconds
        float gFull[kFrameChannels] {};             // per band: loudness of b regained without a (sone, weighted)
        float gCut[kCuts][kFrameChannels] {};       // ... with a cut by kCutDb (only for pairs that matter)
        bool cutsValid = false, listed = false;
        int lo = -1, hi = -1; float cut = 0, rangeDb = -1;
        int dir = 0;   // stored on pair(lower slot, higher slot): which direction of a mutual conflict is listed (+1 low->high, -1 high->low)
    };
    struct TargetStat {   // per slot, long-term while it plays
        float lossMix = 0; double alone = 0;                        // loss in the mix (%), loudness alone (sone)
        float np[kFrameChannels] {};                                // specific partial loudness in the mix per band
    };
    std::vector<TargetStat> targets;
    // level-envelope statistics: side chain of slot a vs. level of slot b (exponential averages, ~5 s)
    struct ScStat { double x = 0, y = 0, xx = 0, yy = 0, xy = 0, w = 0; };
    ScStat& scStat(int a, int b) noexcept { return scStats[size_t(a * bus::kSlots + b)]; }
    std::vector<ScStat> scStats; std::vector<double> scLevel;   // per slot: average side-chain level (dBFS)
    void identifySideChains(const MultiFrame& m, SessionFrame& out) noexcept;
    Pair& pair(int a, int b) noexcept { return pairs[size_t(a * bus::kSlots + b)]; }
    void updateMatrix(const MultiFrame& m) noexcept;
    void findConflicts(const MultiFrame& m, SessionFrame& out) noexcept;
    MaskTuning tune; double fs = 48000; int hop = 480;
    MaskingEvaluator ev; ExcitationBank bank;
    std::vector<Pair> pairs; std::vector<uint64_t> slotOwner;
    uint64_t curT = ~0ull, curM = ~0ull; int64_t lastHost = 0; bool lastPlaying = false;
    int sub = 0;
    AnalysisFrame tf, mf[kMaxTracks + 1];
    EvalFrame e;
    std::vector<double> nA, noiseAll, thrAll, npAll, noiseA, thrA;   // scratch (per band)
    std::vector<double> loudS;   // per bus slot
};

} // namespace maskcore
