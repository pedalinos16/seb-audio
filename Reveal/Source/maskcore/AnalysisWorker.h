#pragma once
// Reveal / maskcore - bridge between the audio thread and the analysis.
// Audio thread: pushAudio() only copies samples (and one time stamp per block) into lock-free SPSC rings.
// Analysis thread (owned here): runs the excitation analysers and the masking evaluation, publishes DisplayFrames.
// GUI thread: pops DisplayFrames from a lock-free ring. Pure C++, no JUCE.
#include "MaskEngine.h"
#include "SharedBus.h"
#include "../../../Ess/Source/dsp/SpscRing.h"
#include <atomic>
#include <memory>
#include <thread>

namespace maskcore {

// Lock-free single-producer / single-consumer ring of interleaved sample frames (kWidth floats per frame).
class SampleRing {
public:
    static constexpr int kWidth = 4;   // main L, main R, side-chain L, side-chain R
    void allocate(int capacityFrames);
    int writable() const noexcept;
    int readable() const noexcept;
    // producer: write n frames (returns frames written; drops the rest when full)
    int write(const float* const* main, int mainCh, const float* const* sc, int scCh, int n) noexcept;
    // consumer: read up to n frames into dst (n x kWidth)
    int read(float* dst, int n) noexcept;
    void clear() noexcept { r.store(w.load()); }
private:
    std::vector<float> buf;
    int cap = 0;                       // power of two
    std::atomic<int64_t> w { 0 }, r { 0 };
};

// Time stamp of one audio block: where the block starts in the analysis stream and on the host time line.
struct BlockStamp { int64_t stream = 0; int64_t host = 0; int64_t wallNs = 0; bool playing = false; };

enum class StereoAnalysis { Mono = 0, LeftRight = 1, MidSide = 2 };

// Everything the GUI shows for one frame (combined over the analysed channels).
struct DisplayFrame {
    int64_t stream = 0, host = 0; bool playing = false; int32_t nch = 0;
    float targetDb[kFrameChannels]{}, maskerDb[kFrameChannels]{}, thresholdDb[kFrameChannels]{};
    float marginDb[kFrameChannels]{}, lossDb[kFrameChannels]{}, maskerTonality[kFrameChannels]{};
    float stlTarget = 0, stlPartial = 0, stlMasker = 0;          // sone
    float phonTarget = 0, phonPartial = 0, phonMasker = 0;       // phon
    float lossPercent = 0, lossPhon = 0;
    float targetLevelDb = -100, maskerLevelDb = -100;            // dB SPL (free field, all components)
};

// Loudness of a signal on its own from its analysis frames (short-term, like the evaluator).
class LoudnessMeter {
public:
    void prepare(const MaskTuning& t, double sampleRate, int hop);
    void reset() noexcept { stl = 0; }
    double push(const AnalysisFrame& f, double earFactor) noexcept;   // returns short-term loudness (sone)
private:
    MaskTuning tune; ExcitationBank bank; double aA = 0.1, aR = 0.05, stl = 0;
};

// Multi-track snapshot for the Analyzer view (Phase D/E): this instance and all other live instances of the group,
// aligned on the host time line.
constexpr int kMaxTracks = 32;
struct TrackSnap {
    int32_t slot = -1; uint64_t owner = 0; char name[bus::kNameLen] {}; uint32_t colour = 0; int32_t role = 0;
    int32_t priority = int32_t(bus::Priority::Normal);
    bool alive = false, aligned = false, otherProcess = false; float levelDb = -100, lagMs = 0;
    bool scConnected = false; float scLevelDb = -100;   // this track's Reveal: side-chain input (identifies the side-chain track)
    float E[kFrameChannels] {}, tonality[kFrameChannels] {};
};
struct MultiFrame {
    int64_t host = 0; bool playing = false; int32_t nch = 0, nTracks = 0;   // tracks[0] = this instance
    TrackSnap tracks[kMaxTracks + 1];
};

class SessionAnalysis; struct SessionFrame;

class AnalysisWorker {
public:
    AnalysisWorker();
    ~AnalysisWorker();
    // message thread: (re)allocate for a sample rate; stops and restarts the thread
    void prepare(double sampleRate, int maxBlock, const MaskTuning& t = defaultTuning(), bool withThread = true);
    void stop();

    // audio thread (real-time safe)
    void pushAudio(const float* const* main, int mainCh, const float* const* sc, int scCh, int n,
                   int64_t hostPos, bool playing) noexcept;
    // wall-clock time of the block start is taken inside pushAudio (CLOCK_MONOTONIC)

    // settings (any thread)
    std::atomic<float> fullScaleDbSpl { 90.0f };
    std::atomic<int> stereo { int(StereoAnalysis::Mono) };
    std::atomic<bool> targetIsMain { false };   // false: Cut masker (target in the side chain); true: Lift target
    std::atomic<bool> sidechainConnected { false };
    // listening profile / model (group-wide settings, set by the processor)
    std::atomic<bool> headphones { false };      // diffuse-field outer ear
    std::atomic<bool> levelModel { false };      // calibration-free Level model
    // automatic listening level: target loudness of the mix (phon); 0 = off (manual calibration). The estimate of the
    // calibration that makes the mix (this track + side chain + all other instances) that loud is in autoCal.
    std::atomic<float> autoTargetPhon { 0.0f };
    std::atomic<float> autoCal { 90.0f };
    std::atomic<float> mixPhon { 0.0f };          // loudness level of the mix at the current calibration
    // multi-instance (Phase D): role (bus::Role), delay compensation offset subtracted from the host time (samples),
    // the bus (owned by the processor; set before prepare()), and this instance's name / colour for its own snapshot
    std::atomic<int> role { int(bus::Role::Analyzer) };
    std::atomic<int64_t> hostOffset { 0 };
    void setBus(bus::SharedBus* b) noexcept { busPtr = b; }
    ess::SpscRing<MultiFrame, 8> multi;   // GUI: aligned multi-track frames (every 4th frame = 10 ms)
    std::atomic<int> remoteCount { 0 };
    // Phase E: multi-track masking analysis of the aligned frames (Analyzer role) and its output for the GUI
    SessionAnalysis& session() noexcept;
    ess::SpscRing<SessionFrame, 4>& sessionFrames() noexcept;

    // GUI
    ess::SpscRing<DisplayFrame, 64> display;
    std::atomic<int> overruns { 0 };
    // analysis delay behind the audio (frame centre + backward-masking lookahead), samples
    int analysisDelaySamples() const noexcept;
    double sampleRate() const noexcept { return fs; }
    int hop() const noexcept { return H; }
    const ExcitationBank& bank() const noexcept { return ev[0].bank(); }
    const PhonTable& phon() const noexcept { return ev[0].phon(); }

    // test hook: process everything that is queued on the calling thread (thread must not be running)
    void processPendingForTest() { runOnce(); }
    void startThread();
private:
    void run();
    bool runOnce();
    void configure(int stereoMode, bool tMain, float spl) noexcept;
    void emit(int nAna) noexcept;
    bool stampFor(int64_t stream, int64_t& host, int64_t& wallNs, bool& playing) const noexcept;
    void multiTrack(const AnalysisFrame* own, int nOwn) noexcept;
    bus::SharedBus* busPtr = nullptr;
    ExcitationAnalyzer anaBus;                 // mono sum of the main input: what this instance broadcasts
    std::vector<AnalysisFrame> fBus;
    std::vector<float> xBus, ownScDb;
    static constexpr int kScRing = 32768;   // side-chain power: running sum per stream position (ring)
    std::vector<double> scCum; double scTotal = 0;
    struct Remote { int slot = -1; uint64_t owner = 0; uint64_t cursor = 0; bus::FrameAligner al; bus::InstanceInfo info; int64_t newest = 0; };
    std::vector<Remote> remotes;               // indexed by bus slot
    std::vector<bus::InstanceInfo> infos;
    std::vector<bus::FrameCopy> readBuf;
    bus::FrameAligner ownAl;
    static constexpr int kOwnDelay = 20;       // frames the multi-track evaluation waits for other instances (50 ms)
    bus::FrameCopy ownQ[64]; int ownHead = 0, ownCount = 0; int multiSub = 0; int64_t lastList = 0;
    MultiFrame mf;
    std::unique_ptr<SessionAnalysis> sessionAna;
    std::unique_ptr<ess::SpscRing<SessionFrame, 4>> sessionOut;
    std::unique_ptr<SessionFrame> sf;
    MaskTuning tune;
    double fs = 48000; int H = 120, maxChunk = 1024;
    SampleRing ring;
    ess::SpscRing<BlockStamp, 512> stamps;
    BlockStamp stampHist[64]{}; int stampCount = 0;
    int64_t written = 0;   // audio thread: frames pushed so far (stream position)
    int64_t consumed = 0;  // analysis thread
    ExcitationAnalyzer anaMain[2], anaSc[2];
    MaskingEvaluator ev[2];
    LoudnessMeter mMeter[2];
    std::vector<float> chunk, x[4];
    std::vector<AnalysisFrame> fMain[2], fSc[2];
    EvalFrame eOut[2];
    // per analysis frame: values that are shown with the (lookahead-delayed) evaluation of the same frame
    static constexpr int kHist = 64;
    struct Hist { double mStl[2]{}; float tLvl[2]{ -100, -100 }, mLvl[2]{ -100, -100 }; };
    Hist hist[kHist]{}; int64_t frameCount = 0;
    int curStereo = -1; bool curTargetMain = false; float curSpl = -1; int curFlags = -1;
    void autoLevel(const float* mixE, int nch) noexcept;
    double mixLogN = 0; bool mixInit = false;
    AnalysisFrame lastSc; bool lastScValid = false;
    std::thread thread; std::atomic<bool> running { false };
    bool prepared = false;
};

} // namespace maskcore
