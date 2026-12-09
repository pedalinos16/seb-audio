#pragma once
// Align as ARA 2 plug-in.
//
// Model: Align is inserted on the guide track and on every dub track. Each track's role (GUIDE / DUB) is stored in its
// audio modifications. A dub playback region is aligned against the guide regions that overlap it in song time (on the
// chosen guide track, or on any guide track) - in song time, so moving a region, changing the tempo or editing the guide
// simply changes the region's signature and triggers a new alignment on the background thread. Until a result exists
// (or if no guide overlaps) the dub plays unchanged. Settings (Flexibility, Max shift, ...) of each dub are stored in its
// audio modification and archived with the host document, so save / reload and host undo restore them.
#include "AlignCore.h"
#include "../AlignSession.h"
#include "AraLog.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <deque>
#include <mutex>

namespace align::ara {

enum class Role { Dub = 0, Guide = 1 };

// immutable result of one alignment job (playback reads it; the view draws it)
struct Rendered {
    double rate = 48000;
    juce::int64 songStartSample = 0;     // song sample (at rate) where `aligned` starts
    std::shared_ptr<const AlignResult> result;
    std::shared_ptr<const Peaks> guidePeaks, dubPeaks, alignedPeaks;
    std::shared_ptr<const Features> guideFeatures;
    std::shared_ptr<const PitchTrack> guidePitch;
    bool plain = false;                  // unprocessed audio of the region (guide, or dub without guide)
};

class Modification : public juce::ARAAudioModification {
public:
    Modification(juce::ARAAudioSource* src, ARA::ARAAudioModificationHostRef ref, const juce::ARAAudioModification* clone);
    Role role = Role::Dub;
    bool roleExplicit = false;           // false: derived from the track name ("guide" in the name -> Guide)
    juce::String guideTrack;             // name of the guide track; empty = any guide track
    AlignParams params;
};

class Region : public juce::ARAPlaybackRegion {
public:
    using juce::ARAPlaybackRegion::ARAPlaybackRegion;
    ~Region() override;
    Modification* mod() const { return getAudioModification<Modification>(); }
    enum class State { Idle, NoGuide, Queued, Running, Done, Failed };
    // Shared with background jobs and outliving the region. Holds the published result: the audio thread reads it
    // through a hazard pointer (acquire / release), publishing and garbage collection happen under `m`.
    struct Ctl {
        std::mutex m;
        bool alive = true;
        std::atomic<int> generation { 0 };       // bumped on every new job and on destruction -> stale jobs drop out
        std::atomic<State> state { State::Idle };
        std::atomic<float> progress { 0 };
        juce::String error;
        std::atomic<const Rendered*> current { nullptr }, inUse { nullptr };
        std::shared_ptr<const Rendered> owned;
        std::vector<std::shared_ptr<const Rendered>> retired;
        void publish(std::shared_ptr<const Rendered>);   // caller holds m
        void collect();                                  // caller holds m
    };
    std::shared_ptr<Ctl> ctl = std::make_shared<Ctl>();
    // audio thread
    const Rendered* acquire() noexcept { const Rendered* r; for (;;) { r = ctl->current.load(); ctl->inUse.store(r); if (ctl->current.load() == r) return r; } }
    void release() noexcept { ctl->inUse.store(nullptr); }
    // other threads
    void publish(std::shared_ptr<const Rendered> r) { std::lock_guard<std::mutex> l(ctl->m); ctl->publish(std::move(r)); }
    void collectGarbage() { std::lock_guard<std::mutex> l(ctl->m); ctl->collect(); }
    std::shared_ptr<const Rendered> result() const { std::lock_guard<std::mutex> l(ctl->m); return ctl->owned; }
    juce::String errorText() const { std::lock_guard<std::mutex> l(ctl->m); return ctl->error; }
    juce::String signature;              // inputs of the current / queued result (message thread)
};

class DocumentController : public juce::ARADocumentControllerSpecialisation, private juce::Timer, private juce::Thread {
public:
    explicit DocumentController(const ARA::PlugIn::PlugInEntry* entry, const ARA::ARADocumentControllerHostInstance* instance);
    ~DocumentController() override;

    // ---- message thread ----
    void requestUpdate();                                  // re-check all regions soon (debounced)
    void updateNow();                                      // check signatures, queue changed regions
    std::vector<Region*> allRegions();
    juce::StringArray guideTrackNames();                   // names of region sequences with guide regions
    std::atomic<int> changeCount { 0 };
    juce::ScopedTryReadLock processingLock() { return juce::ScopedTryReadLock(lock); }
    juce::String describe();                               // diagnostic summary of the ARA document
    std::atomic<int> lastProblem { 0 };                    // set by any playback renderer (Logic renders in a hidden instance)
    std::atomic<juce::uint32> lastProblemMs { 0 };         // when (shown for 3 s only)
    std::atomic<double> hostRate { 0 };                    // sample rate of the playback renderers (results are produced at it)

protected:
    void willBeginEditing(juce::ARADocument*) override;
    void didEndEditing(juce::ARADocument*) override;
    juce::ARAAudioModification* doCreateAudioModification(juce::ARAAudioSource*, ARA::ARAAudioModificationHostRef,
                                                          const juce::ARAAudioModification*) noexcept override;
    juce::ARAPlaybackRegion* doCreatePlaybackRegion(juce::ARAAudioModification*, ARA::ARAPlaybackRegionHostRef) noexcept override;
    juce::ARAPlaybackRenderer* doCreatePlaybackRenderer() noexcept override;
    bool doRestoreObjectsFromStream(juce::ARAInputStream&, const juce::ARARestoreObjectsFilter*) noexcept override;
    bool doStoreObjectsToStream(juce::ARAOutputStream&, const juce::ARAStoreObjectsFilter*) noexcept override;

private:
    struct GuideSlice { std::shared_ptr<juce::AudioFormatReader> reader; double srcRate; juce::int64 srcStart, length; juce::int64 destOffset; };
    struct Job {
        Region* region; std::shared_ptr<Region::Ctl> ctl; int generation = 0; juce::String signature;
        std::shared_ptr<juce::AudioFormatReader> dubReader; juce::int64 dubStart = 0, length = 0; double rate = 48000; int channels = 1;
        juce::int64 songStartSample = 0;
        std::vector<GuideSlice> guide; double guideRate = 48000; juce::int64 guideLength = 0;
        AlignParams params;
        bool plain = false;              // just load the region's audio (no alignment)
        double outRate = 0;              // host rate (0 = source rate)
    };
    void timerCallback() override;
    void run() override;
    juce::String signatureFor(Region*, std::vector<Region*>& guides);
    std::shared_ptr<juce::AudioFormatReader> readerFor(juce::ARAAudioSource*);

    juce::ReadWriteLock lock;                              // write while the host edits the document
    std::mutex jobsMutex;
    std::deque<Job> jobs;
    juce::WaitableEvent wake;
    bool updatePending = false;
};

class PlaybackRenderer : public juce::ARAPlaybackRenderer {
public:
    PlaybackRenderer(ARA::PlugIn::DocumentController* dc, DocumentController& owner) : juce::ARAPlaybackRenderer(dc), controller(owner) {}
    void prepareToPlay(double sampleRate, int maxBlock, int numChannels, juce::AudioProcessor::ProcessingPrecision,
                       AlwaysNonRealtime) override;
    void releaseResources() override;
    bool processBlock(juce::AudioBuffer<float>&, juce::AudioProcessor::Realtime, const juce::AudioPlayHead::PositionInfo&) noexcept override;
    using juce::ARAPlaybackRenderer::processBlock;
    void didAddPlaybackRegion(ARA::PlugIn::PlaybackRegion*) noexcept override;
    void willRemovePlaybackRegion(ARA::PlugIn::PlaybackRegion*) noexcept override;
    std::atomic<int> lastProblem { 0 };   // 0 ok, 1 sample-rate mismatch, 2 no reader, 3 read failed (shown in the editor)
private:
    DocumentController& controller;
    double rate = 48000; int maxBlock = 512, channels = 2;
    std::map<juce::ARAAudioSource*, std::unique_ptr<juce::AudioFormatReader>> passthrough;
    juce::AudioBuffer<float> temp;
    struct ReadAheadThread : juce::TimeSliceThread { ReadAheadThread() : juce::TimeSliceThread("Align read-ahead") { startThread(); } };
    juce::SharedResourcePointer<ReadAheadThread> readAhead;
};
} // namespace align::ara
