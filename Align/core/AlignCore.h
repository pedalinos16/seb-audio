#pragma once
// aligncore — vocal alignment DSP core (no JUCE). Used by align-cli, the Align app and the Align ARA plug-in.
//
// Pipeline (Aligner::align):
//   1. Features (Features.cpp): log-mel -> MFCC c1..c12 (+ deltas), spectral flux, onset strength, frame level; hop 5 ms.
//   2. Voice activity (Vad.cpp): adaptive noise floor, hang time, gap bridging -> soft voicing per frame.
//   3. DTW (Dtw.cpp): guide-indexed step pattern with slope limits [0.5, 2], band = Max shift, coarse-to-fine for long files.
//   4. Warp map (WarpMap.cpp): offsets linear across guide pauses, tolerance window + smoothing from Flexibility,
//      Max shift clamp, rate limits, transient protection (stretch moved away from consonant onsets).
//   5. Stretcher (Stretcher.cpp): phase vocoder with identity phase locking and phase reset at transients, driven by the map;
//      transparent at rate 1.
// All tuning constants: AlignTuning.h.
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace align {

struct Audio {
    double rate = 48000;
    std::vector<std::vector<float>> ch;
    size_t frames() const noexcept { return ch.empty() ? 0 : ch[0].size(); }
    int channels() const noexcept { return int(ch.size()); }
    std::vector<float> mono() const;
};

// Progress callback: fraction 0..1; return false to cancel (the job then throws Cancelled).
using Progress = std::function<bool(double)>;
struct Cancelled : std::runtime_error { Cancelled() : std::runtime_error("cancelled") {} };
// Scaled sub-range of a progress callback (for nested stages).
Progress subProgress(const Progress& p, double from, double to);

struct Features {
    double rate = 48000;       // audio sample rate
    double hopSamples = 240;   // exact hop in samples (may be fractional)
    int n = 0;                 // number of frames; frame i is centred at i * hopSamples
    std::vector<float> mfcc;   // n x kNumMfcc, normalised (mean 0, std 1 over voiced frames)
    std::vector<float> delta;  // n x kNumMfcc
    std::vector<float> flux;   // spectral flux, 95th-percentile normalised
    std::vector<float> onset;  // onset strength, 95th-percentile normalised
    std::vector<float> levelDb;// frame level (dB, relative)
    std::vector<float> voiced; // voicing 0..1 (VAD)
    std::vector<uint8_t> vadMask;  // hard VAD decision
    std::vector<int> onsets;   // onset frames (peaks of the onset strength inside voiced regions)
    double hopSec() const noexcept { return hopSamples / rate; }
};

Features analyze(const std::vector<float>& mono, double rate, const Progress& progress = {});
void detectVoice(Features& f);          // fills voiced / vadMask (called by analyze)
void detectOnsets(Features& f);         // fills onsets (called by analyze)

// User anchor ("sync point"): at guide time guideSec the dub is shifted by exactly offsetMs (dub time - guide time).
struct Anchor { double guideSec = 0, offsetMs = 0; bool operator==(const Anchor& o) const noexcept { return guideSec == o.guideSec && offsetMs == o.offsetMs; } };

struct AlignParams {
    double flexibility = 50.0;       // %  (0 = only large timing errors corrected, 100 = tight)
    double maxShiftMs = 250.0;       // ms (hard limit of |dub time - guide time|)
    double transientProtect = 50.0;  // %  (keep consonant onsets at rate 1, stretch vowels / sustains)
    enum class Scale { Auto, Single, Multi } scale = Scale::Auto;
    // pitch alignment: Off, Contour (note pitch + vibrato follow the guide), Notes (note pitch follows, own vibrato kept)
    enum class Pitch { Off = 0, Contour = 1, Notes = 2 } pitch = Pitch::Off;
    double pitchAmount = 100.0;      // %
    double levelMatch = 0.0;         // %  (0 = off)
    double pitchRangeCents = 150.0;  // larger guide/dub differences are left alone (harmonies); 1200 = match everything
    std::vector<Anchor> anchors;     // manual sync points (sorted by guideSec)
    bool sameResult(const AlignParams& o) const noexcept { return sameSettings(o) && anchors == o.anchors; }
    bool sameSettings(const AlignParams& o) const noexcept {   // everything except the anchors
        auto eq = [](double x, double y) { return std::fabs(x - y) < 1e-9; };
        return eq(flexibility, o.flexibility) && eq(maxShiftMs, o.maxShiftMs) && eq(transientProtect, o.transientProtect)
            && pitch == o.pitch && (pitch == Pitch::Off || (eq(pitchAmount, o.pitchAmount) && eq(pitchRangeCents, o.pitchRangeCents))) && eq(levelMatch, o.levelMatch);
    }
};

// Pitch track: cents (MIDI note x 100, A4 = 6900) per frame, kUnvoiced where unvoiced.
inline constexpr float kUnvoiced = -1.0f;
struct PitchTrack {
    double hopSec = 0.005;
    std::vector<float> cents, voicedProb;
    float at(double sec) const noexcept;   // interpolated (kUnvoiced if a neighbour is unvoiced)
};
PitchTrack trackPitch(const std::vector<float>& mono, double rate, int frames, double hopSec, const Progress& progress = {});
double centsToHz(double cents);

// Warp map: for each guide frame i, the dub position (in dub frames, fractional) that plays at guide time i * hop.
struct WarpMap {
    double hopSec = 0.005;
    std::vector<double> dubFrame;
    double dubSecAt(double guideSec) const noexcept;   // linear interpolation, slope-1 extrapolation outside
    double offsetMsAt(double guideSec) const noexcept { return 1000.0 * (dubSecAt(guideSec) - guideSec); }
};

// DTW over the guide/dub features. Returns the dub frame for every guide frame (monotonic, slope 0.5..2 on average).
struct DtwResult { std::vector<int> path; bool multiscale = false; double cost = 0; };
DtwResult dtwAlign(const Features& guide, const Features& dub, int bandFrames, double stepPenalty, bool multiscale,
                   const Progress& progress = {});
double frameDistance(const Features& g, int i, const Features& d, int j) noexcept;

// Path -> smoothed, constrained, transient-protected warp map.
WarpMap buildWarpMap(const std::vector<int>& path, const Features& guide, const Features& dub, const AlignParams& p);
void applyTransientProtection(WarpMap& m, const Features& guide, double amount01);
// Bend the map through the user anchors (linear between anchors, fading out over kAnchorFadeMs outside them)
void applyAnchors(WarpMap& m, const std::vector<Anchor>& anchors, double maxShiftMs);

// Pitch correction per guide frame (cents to add to the dub), from the guide's and the time-mapped dub's pitch tracks.
// dubMapped (optional) receives the dub pitch on the guide timeline.
std::vector<float> pitchCorrection(const PitchTrack& guide, const PitchTrack& dub, const WarpMap& map, AlignParams::Pitch mode,
                                   double amount01, std::vector<float>* dubMapped = nullptr, double rangeCents = 150.0);
// Loudness contour (RMS dB per frame) and level matching gain (dB per guide frame)
// Pitch correction of the (time-aligned) dub by TD-PSOLA: f0Cents = its pitch, corrCents = shift per frame (hopSec)
Audio psolaPitch(const Audio& x, const std::vector<float>& f0Cents, const std::vector<float>& corrCents, double hopSec,
                 const Progress& progress = {});
std::vector<float> rmsContourDb(const std::vector<float>& mono, double rate, int frames, double hopSec);
std::vector<float> levelMatchGain(const std::vector<float>& guideDb, const std::vector<float>& alignedDb, double amount01);
void applyGainDb(Audio& a, const std::vector<float>& gainDb, double hopSec);

// Phase-vocoder renderer: output sample t (guide timeline) = dub at map.dubSecAt(t). Output has outFrames samples.
// pitchCents (optional): pitch shift per output frame (hop pitchHopSec), formant preserving.
struct StretchOptions {
    const Features* dubFeatures = nullptr; double transientAmount = 0.5;
    const std::vector<float>* pitchCents = nullptr; double pitchHopSec = 0.005;
    double medianF0 = 0;   // dub's median f0 (Hz) -> window length when shifting pitch (0 = 100 Hz)
    bool phaseVocoder = false;   // time stretching by the phase vocoder (default: time-domain WSOLA, transparent for the voice)
    std::vector<float>* playedMs = nullptr;   // out (time-domain renderer): offset actually played per piece (ms, NaN = silence)
    double* playedHopSec = nullptr;           // out: spacing of playedMs (piece i is centred at (i + 1) * hop)
};
Audio renderAligned(const Audio& dub, const WarpMap& map, size_t outFrames, const StretchOptions& opt = {},
                    const Progress& progress = {});

struct AlignResult {
    WarpMap map;
    Audio aligned;
    std::vector<float> dubPitchMapped;   // dub pitch on the guide timeline (cents, kUnvoiced) - pitch mode only
    std::vector<float> pitchCorr;        // applied pitch correction (cents per guide frame)
    std::vector<float> levelGain;        // applied level gain (dB per guide frame)
    std::vector<float> playedMs;         // offset actually played (ms per piece, NaN in silence); empty = follows the map
    double playedHopSec = 0;
    bool multiscale = false;
    double analysisSec = 0, renderSec = 0;
};

class Aligner {
public:
    // Analyse the guide once (batch: one guide, many dubs).
    void setGuide(const Audio& guide, const Progress& progress = {});
    const Features& guideFeatures() const noexcept { return g; }
    const PitchTrack& guidePitch() const noexcept { return gp; }
    size_t guideFrames() const noexcept { return guideLen; }
    double guideRate() const noexcept { return g.rate; }
    // Align one dub to the guide (dub is resampled to the guide rate if needed).
    AlignResult align(const Audio& dub, const AlignParams& p, const Progress& progress = {}, bool render = true) const;
private:
    Features g; PitchTrack gp; std::vector<float> gLevel; size_t guideLen = 0;
};

// Utilities
Audio resample(const Audio& a, double newRate);          // windowed-sinc resampler (offline)
std::vector<float> warpSignal(const std::vector<float>& x, double rate, const WarpMap& m, size_t outFrames); // cubic varispeed (tests)

// WAV I/O (PCM 16/24/32, float 32/64 read; float 32 or PCM 24 write)
Audio readWav(const std::string& path);
void writeWav(const std::string& path, const Audio& a, int bits = 32);
}
