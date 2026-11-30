#pragma once
#include "Track.h"
#include "dsp/Loudness.h"
#include <array>
#include <atomic>
#include <vector>

namespace compare {
enum class Match { Off = 0, ToOriginal, ToQuietest, Minus14 };

// Level matching (pure function; the plugin calls it from the message thread and writes the gains to the engine).
// origLufs = loudness of the original (pre-gain), refLufs[s] = loudness of slot s (whole track or its active loop;
// <= -150 = empty slot). Single-track mode changes only the selected slot (and the original where the mode needs it).
struct Gains { double orig = 0; std::array<double, kSlots> ref{}; };
Gains levelMatch(Match mode, bool allTracks, int selected, double origLufs, const std::array<double, kSlots>& refLufs, const Gains& current);

struct Slot {
    std::atomic<const Track*> track{nullptr};
    std::atomic<float> gainDb{0};
    std::atomic<int64_t> align{0};                     // Mirror: track sample = host position + align
    std::atomic<int64_t> loopStart{-1}, loopEnd{-1};   // active loop (Free mode), -1 = none
};

class CompareEngine {
public:
    void prepare(double sampleRate, int maxBlock, int numChannels);
    template <typename T>
    void process(T* const* io, int numCh, int n, bool hostPlaying, int64_t hostPos, const T* const* send = nullptr, int sendCh = 0) noexcept;
    void reset() noexcept;

    // controls (any thread)
    std::array<Slot, kSlots> slots;
    std::atomic<int> selected{0};
    std::atomic<bool> listenRef{false}, mirror{false}, mixBoth{false};
    std::atomic<float> origGainDb{0};
    std::atomic<int64_t> seekTo{-1};                   // Free mode: jump request (track samples)
    std::atomic<bool> soloOn{false};
    std::atomic<float> soloLo{200}, soloHi{2000};
    // published
    std::atomic<int64_t> refPos{0};
    std::atomic<uint64_t> epoch{0};                    // incremented after every block: safe-delete handshake for tracks
    std::atomic<float> origPeakDb{-120}, refPeakDb{-120};
    peq::LoudnessMeter origMeter, refMeter;            // original pre-gain, reference post-gain
    std::atomic<bool> resetMeters{false};
    // capture of the original (mono) for track align
    void captureSnapshot(std::vector<float>& out, int64_t& hostPosOfFirst) const;
    // analysis feed (phase B): stereo original / reference (post-gain) for the GUI analysis thread
    struct Feed { std::vector<float> buf; std::atomic<int64_t> write{0}; int size = 1 << 17; };
    Feed origFeed, refFeed;
private:
    double fs = 48000; int nch = 2;
    int activeSlot = 0; double trackFade = 1, xf = 0, gO = 1, gR = 1, soloMix = 0;
    int64_t freePos = 0;
    std::vector<float> cap; std::atomic<int64_t> capWrite{0}, capHostPos{0};
    struct Svf { double g = 0.1, k = 1.4142, s1[2]{}, s2[2]{}; double run(double x, int c, int mode) noexcept; };
    Svf soloHp[2], soloLp[2];
    std::vector<double> scratchL, scratchR, refL, refR;
};
}
