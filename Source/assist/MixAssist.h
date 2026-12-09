#pragma once
// PEQ Mixing Assist: rule-based EQ starting points from a short "learn" pass (no machine learning).
//
// The learner collects the long-term average spectrum (LTAS) of the playing signal in 1/24-octave bands,
// a per-frame persistence count of narrow peaks and (for pitched sources) the fundamental frequency.
// analyse() compares the LTAS with a tonal-balance profile of the chosen source type and turns the
// differences into at most kMaxSuggestions EQ bands, each with a plain-language reason.
// Everything here is plain C++ (no JUCE) so it can be unit-tested; see docs/MIX_ASSIST.md.
#include <algorithm>
#include <array>
#include <complex>
#include <memory>
#include <string>
#include <vector>
#include "../dsp/FFT.h"

namespace peq::assist {

enum class SourceType {
    LeadVocalMale, LeadVocalFemale, BackingVocals, Speech, AcousticGuitar, ElectricGuitar,
    Bass, Kick, Snare, DrumOverheads, Piano, SynthPad, FullMix, Count
};
const char* sourceName(SourceType);   // GUI text, e.g. "Lead Vocal (male)"
std::string sourceHint(SourceType);   // GUI help text: what choosing this source changes (built from its profile)

// Same numbering as the PEQ band types used here.
enum class SuggestionKind { Bell = 0, LowShelf = 1, HighShelf = 2, LowCut = 3 };

struct Suggestion {
    SuggestionKind kind = SuggestionKind::Bell;
    float freq = 1000.0f, gainDb = 0.0f, q = 1.0f;
    int slopeDbPerOct = 12;            // low cut only
    float severity = 0.0f;             // ranking (higher = more important)
    std::string title;                 // short, e.g. "Resonance"
    std::string reason;                // one sentence for the user
};

class Learner {
public:
    static constexpr int kBandsPerOct = 24;
    static constexpr float kFLow = 20.0f, kFHigh = 20000.0f;
    static constexpr double kNeededSeconds = 12.0;   // active (non-silent) audio needed
    static constexpr size_t kMaxSuggestions = 6;

    void prepare(double sampleRate);
    void reset();
    // Mono samples (GUI thread). Silent frames are skipped, so the pass can run during normal playback.
    void push(const float* x, int n);
    double activeSeconds() const { return double(frames.size()) * double(hop) / fs; }
    float progress() const { return float(std::min(1.0, activeSeconds() / kNeededSeconds)); }
    bool ready() const { return activeSeconds() >= kNeededSeconds * 0.5; }   // enough for a first result

    std::vector<Suggestion> analyse(SourceType) const;
    // after analyse(): median distance (dB) of the balance from the profile, 100 Hz - 10 kHz.
    // Above kMismatchWarnDb the signal does not look like the chosen source type.
    float lastMismatchDb() const { return mismatch; }
    static constexpr float kMismatchWarnDb = 6.0f;

    // analysis details (also used by tests / the GUI)
    int numBands() const { return int(centres.size()); }
    float bandCentre(int b) const { return centres[size_t(b)]; }
    std::vector<float> ltasDb() const;          // gated long-term spectrum per band
    float medianF0() const;                     // 0 if not pitched / unknown
    float lowF0() const;                        // 10th percentile of the voiced frames, 0 if unknown

private:
    void analyseFrame();
    double fs = 48000.0;
    int order = 13, n = 8192, hop = 4096;
    std::unique_ptr<FFT> fft;
    std::vector<float> ring, window;
    int fill = 0;
    std::vector<std::complex<double>> work;
    std::vector<float> centres;                 // band centre frequencies
    std::vector<std::vector<int>> binsOf;       // FFT bins per band (may be empty at low f)
    std::vector<int> nearestBin;
    struct Frame { float levelDb; std::vector<float> bandDb; float f0; };
    std::vector<Frame> frames;
    mutable float mismatch = 0.0f;
};

} // namespace peq::assist
