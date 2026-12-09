#pragma once
// AlignSession — one guide, many dubs (batch). All analysis and rendering runs on one background thread with progress and
// cancel; the public methods are called from the message thread. Never touched by the audio thread (the processor gets
// immutable PlaySets instead).
#include "AlignCore.h"
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <deque>
#include <memory>
#include <mutex>

namespace align {

// min/max envelope for drawing (one pair per block of `blockSize` samples)
struct Peaks {
    double rate = 48000; int blockSize = 48; size_t frames = 0;
    std::vector<float> lo, hi;
    static std::shared_ptr<const Peaks> make(const Audio& a, int blockSize = 48);
};

struct DubItem {
    enum class State { Waiting, Running, Done, Stale, Failed, Cancelled };
    int id = 0;
    juce::String path, name;
    std::shared_ptr<const Audio> audio;         // as loaded
    std::shared_ptr<const Audio> atGuideRate;   // for playback / drawing (same timeline as the guide)
    std::shared_ptr<const Peaks> peaks, alignedPeaks;
    std::shared_ptr<const AlignResult> result;
    AlignParams used;
    std::vector<Anchor> anchors;                // manual sync points (merged into the parameters of every job)
    State state = State::Waiting;
    float progress = 0;
    juce::String error;
};

class AlignSession : private juce::Thread, private juce::AsyncUpdater {
public:
    AlignSession();
    ~AlignSession() override;

    // ---- message thread ----
    juce::String setGuide(const juce::File&, bool analyse = true, const juce::String& name = {});   // returns an error text or ""; analyse = false: display only
    juce::String addDub(const juce::File&, const juce::String& name = {});               // returns an error text or ""
    juce::String setGuideAudio(const juce::String& path, const juce::String& name, std::shared_ptr<Audio>, bool analyse = true);   // from memory (Transfer)
    juce::String addDubAudio(const juce::String& path, const juce::String& name, std::shared_ptr<Audio>);
    void removeDub(int id);
    void clear();
    void process(const AlignParams&, bool onlyChanged = true);   // queue all dubs whose result is missing or stale
    void processOne(int id, const AlignParams&);
    // Transfer: the dub was re-recorded and differs from the aligned one only in [fromSec, toSec]: align that passage (with
    // margins, against the same guide) and splice it into the current result; the old result plays until then. Without a
    // finished result, or for a large passage, the whole dub is aligned again. `audio` is the whole new dub.
    // newGuide (optional): the guide changed too (same length); it replaces the session's guide (analysed again afterwards).
    void realignRange(int id, const juce::String& path, std::shared_ptr<const Audio> audio, double fromSec, double toSec, const AlignParams&,
                      const juce::String& guidePath = {}, std::shared_ptr<const Audio> newGuide = {});
    void setAnchors(int id, std::vector<Anchor>, const AlignParams& current);   // stores the sync points and re-aligns
    void setAnchorsNoProcess(int id, std::vector<Anchor>);                     // state restore
    void cancel();                                         // cancels the running job and empties the queue
    void markStale(const AlignParams& current);            // Done items with other parameters -> Stale
    bool isBusy() const;
    bool waitUntilIdle(int timeoutMs);                     // tests / command line

    struct GuideInfo { juce::String path, name; std::shared_ptr<const Audio> audio; std::shared_ptr<const Peaks> peaks;
                       bool analysed = false; float progress = 0; juce::String error; };
    GuideInfo guide() const;
    std::vector<DubItem> dubs() const;                     // snapshot copy (cheap: shared pointers)
    int numDubs() const;
    std::shared_ptr<const Features> guideFeatures() const;
    std::shared_ptr<const PitchTrack> guidePitch() const;

    // export the aligned dubs (Done only); returns the number of files written, errors in `err`
    int exportAligned(const juce::File& dir, int bits, juce::String& err, int onlyId = -1) const;

    std::function<void()> onChange;                        // called on the message thread after any state change
    std::atomic<int> changeCount { 0 };

private:
    void run() override;
    void handleAsyncUpdate() override;
    void changed();
    DubItem* find(int id);

    mutable std::mutex m;
    GuideInfo g;
    std::shared_ptr<Aligner> aligner;        // guide analysis (built on the worker thread)
    std::vector<DubItem> items;
    std::deque<std::pair<int, AlignParams>> queue;
    struct RangeJob { int id = 0; AlignParams p; std::shared_ptr<const Audio> audio, guide; juce::String path, guidePath; double from = 0, to = 0; };
    std::deque<RangeJob> rangeQueue;
    bool runRangeJob();                        // worker: false if there was none
    int nextId = 1;
    bool guideJob = false;
    std::atomic<bool> cancelFlag { false };
    std::atomic<int> runningId { 0 };
    juce::WaitableEvent wake;
};
}
