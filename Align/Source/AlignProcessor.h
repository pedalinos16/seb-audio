#pragma once
// AlignProcessor — the Align app (standalone; later also the plug-in shell). Holds the parameters, the session (guide +
// dubs, background jobs) and a real-time safe player: the audio callback only reads an immutable PlaySet published with a
// hazard pointer (no locks, no allocations in processBlock).
#include <juce_audio_processors/juce_audio_processors.h>
#include "AlignParameters.h"
#include "AlignSession.h"
#include <set>
#include <mutex>

struct PlaySet {
    std::shared_ptr<const align::Audio> guide, dub, aligned;   // all on the guide's timeline and rate
    double rate = 48000;
    size_t length = 0;
};

namespace align::ara { class Region; class DocumentController; }

class AlignProcessor : public juce::AudioProcessor, public juce::AudioProcessorARAExtension, private juce::Timer {
public:
    AlignProcessor();
    ~AlignProcessor() override;
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Align"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { double t = 0; return getTailLengthSecondsForARA(t) ? t : 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(align::params::kBypass); }

    // ---- message thread API ----
    align::AlignParams currentParams() const;
    void processAll();                    // Process button: all new / stale dubs
    void selectDub(int id);               // the dub shown and played
    int selectedDub() const { return selected; }
    void play(); void stop(); bool isPlaying() const { return playing.load(); }
    void seek(double seconds);
    double position() const;              // seconds on the guide timeline
    double length() const;                // guide length in seconds
    void refreshPlaySet();                // rebuild the PlaySet after session changes

    // ---- ARA (message thread) ----
    bool araMode() const { return isBoundToARA(); }
    std::vector<align::ara::Region*> araRegions() const;         // this instance's playback regions (this track)
    align::ara::DocumentController* araController() const;
    void setAraRole(int role);                                  // 0 dub, 1 guide: all regions of this track
    int araRole() const;                                        // -1 none / mixed
    void setAraGuideTrack(const juce::String&);
    juce::String araGuideTrack() const;
    double hostPositionSeconds() const { return hostPos.load(); }

    // ---- Transfer (plug-in without ARA): record the host's playback, align in memory, play the aligned dub ----
    bool forceTransferForTests = false;
    bool transferMode() const;                  // plug-in wrapper (AU / VST3) and not bound to ARA
    void setTransferRole(int role);             // 0 dub, 1 guide
    int transferRole() const { return xferRole.load(); }
    void clearRecording();                      // forget this track's recording (it records again while the host plays)
    double captureSeconds() const;              // recorded length (seconds of the timeline that were played)
    void autoTransfer();                        // message thread (timer): guide shows its recording, dubs align after stop
    std::vector<std::pair<double, double>> unrecordedRanges(double upToSec) const;   // passages not played yet (seconds)
    juce::StringArray transferOverview() const; // guide track: one line per dub track ("name - state")
    static juce::StringArray transferGuideNames();   // the guide tracks (Transfer) of this project
    std::shared_ptr<const align::AlignResult> shownResult() const;
    bool isTransferBusy() const { return xferJobs.load() > 0 || session.isBusy(); }   // copying / writing / aligning
    bool varispeedDetected() const { return varispeedFlag.load(); }   // the host played at another speed: not recorded
    size_t captureBytes() const { return capOwned ? capOwned->bytes() : 0; }
    static juce::File transferDirOverride;      // tests: where the recordings go (default: the application-data folder)   // the dub's finished alignment or nullptr
    juce::String exportAligned(const juce::File&) const;   // aligned dub from the project start, 24-bit WAV; "" or an error
    juce::File exportForDrag() const;           // the aligned dub as a file to drag into the host (empty on error)
    juce::String exportName() const;            // "<track> aligned"
    // dub shifted by an even, constant amount (median over the voiced guide, ms) - hint at latency before Align
    bool constantOffset(double& medianMs) const;
    juce::String transfer();                    // dub instance: take the guide's recording, align; returns "" or an error text
    juce::String transferStatus() const { const juce::SpinLock::ScopedLockType l(trackLock); return xferStatus; }

    juce::UndoManager undo;
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    align::AlignSession session;
    std::function<void()> onSessionChange;   // editor hook (message thread)

private:
    void timerCallback() override;
    void publish(std::shared_ptr<PlaySet>);
    std::atomic<PlaySet*> current { nullptr };
    std::atomic<PlaySet*> inUse { nullptr };
    std::shared_ptr<PlaySet> owned;                       // keeps `current` alive
    std::vector<std::shared_ptr<PlaySet>> retired;        // freed once the audio thread no longer uses them
    std::atomic<bool> playing { false };
    std::atomic<double> pos { 0 };                        // samples at the PlaySet rate
    std::atomic<double> deviceRate { 48000 };
    std::atomic<double> hostPos { 0 };
    void pushParamsToARA();
    static BusesProperties busesFor();
    mutable std::vector<const void*> thisTrack;   // ARA: region sequences of this window (fallback: view selection, locked once found)
    juce::String trackName; juce::SpinLock trackLock;   // name of the host track this instance sits on
    std::set<const void*> pushedRegions; align::AlignParams lastPushed; bool pushedOnce = false;
public:
    void updateTrackProperties(const TrackProperties&) override;
    juce::String hostTrackName() const { const juce::SpinLock::ScopedLockType l(trackLock); return trackName; }
private:
    // Transfer recording of one track on the host timeline. Memory is taken in chunks of 5 s only where the song is played
    // (allocated on the message thread around the play position; the audio thread only writes into allocated chunks).
    struct Capture {
        static constexpr int kBlock = 1024; static constexpr double kSeconds = 600.0;   // 10 minutes from the project start
        static constexpr double kChunkSec = 5.0;
        Capture(double rate, int channels);
        double rate = 48000; int channels = 1; int64_t length = 0, chunkLen = 0; size_t chunks = 0;
        std::vector<std::unique_ptr<float[]>> mem;                                      // [ch * chunks + k] (message thread)
        std::unique_ptr<std::atomic<float*>[]> chunk;                                   // same index, read by the audio thread
        std::unique_ptr<std::atomic<uint8_t>[]> covered; size_t blocks = 0;            // blocks of the timeline played
        std::atomic<int64_t> end { 0 }, coveredBlocks { 0 };
        std::atomic<uint32_t> version { 0 };                                            // + 1 for new or changed audio
        std::unique_ptr<std::atomic<uint32_t>[]> stamp;                                 // version of the last change per block
        std::atomic<int64_t> missedAt { -1 };                                           // played where no memory was yet
        bool changedSince(uint32_t ver, int64_t& from, int64_t& to) const;              // blocks changed after `ver` (samples)
        void allocate(int64_t from, int64_t to);                                        // message thread
        bool allocated(int64_t from, int64_t to) const;
        float* at(int ch, int64_t pos) const { return chunk[size_t(ch) * chunks + size_t(pos / chunkLen)].load() + pos % chunkLen; }
        std::shared_ptr<align::Audio> copy() const;                                     // recorded audio (zeros where not played)
        size_t bytes() const;
    };
    void processTransfer(juce::AudioBuffer<float>&);
    static void record(Capture&, const juce::AudioBuffer<float>&, std::int64_t t);
    std::shared_ptr<align::Audio> captureAudio() const { return capOwned && capOwned->coveredBlocks.load() > 0 ? capOwned->copy() : nullptr; }
    void showGuideRecording();
    void ensureCapture();
    void prepareCaptureMemory();
    void seedCapture(const align::Audio&);
    void decideTransferRole();
    bool hostStopped() const;
    AlignProcessor* findGuideLocked(double rate) const;    // hub mutex held
    void replaceUnsavedFiles(const juce::StringArray&);
    static juce::String writeTransferWav(const juce::String& track, const juce::String& kind, const juce::String& id, const align::Audio&, juce::File& out);
    // copying the recording and writing the files runs on a background thread; `work` returns what to apply on the message thread
    void runOffThread(std::function<std::function<void()>()> work);
    std::shared_ptr<Capture> capOwned; std::atomic<Capture*> capPtr { nullptr }; std::atomic<bool> capBusy { false };
    std::atomic<bool> hostPlayingFlag { false }; std::atomic<uint32_t> lastPlayMs { 0 };
    std::int64_t lastT = -1; int lastN = 0, oddSteps = 0, evenSteps = 0;   // audio thread: varispeed detection
    std::atomic<bool> varispeedFlag { false };
    int instanceId = 0; bool roleDecided = false, restored = false, adoptOnRestore = false;
    uint32_t shownVer = 0, usedGuideVer = 0, usedSelfVer = 0; int usedGuideId = 0;
    std::mutex filesMutex; juce::StringArray unsavedFiles;
    std::shared_ptr<const align::Audio> heldAligned;   // Transfer: keeps playing while the dub re-aligns
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
    std::atomic<int> xferJobs { 0 };
    juce::ThreadPool xferPool { 1 };
    juce::String pendingRestoreGuideName; juce::StringArray pendingRestoreDubNames;
    std::atomic<int> xferRole { 0 };
    juce::String xferStatus;
    std::atomic<std::int64_t> hostSamples { 0 };
    std::atomic<float>* monitor = nullptr; std::atomic<float>* bypass = nullptr; std::atomic<float>* volume = nullptr;
    float gainSmoothed = 1.0f;
    int selected = 0;
    juce::StringArray pendingRestoreDubs, pendingRestoreAnchors; juce::String pendingRestoreGuide;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AlignProcessor)
};
