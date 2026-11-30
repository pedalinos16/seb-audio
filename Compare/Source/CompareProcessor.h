#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "dsp/CompareEngine.h"
#include "dsp/SendRing.h"
#include <memory>
#include <mutex>
#include <deque>

namespace compare::params {
inline const juce::String kListen = "listen_ref", kSelected = "selected", kMirror = "mirror", kMix = "mix_both", kMatchOn = "level_match",
    kMatchMode = "match_mode", kMatchAll = "match_all", kSoloOn = "solo", kSoloLo = "solo_lo", kSoloHi = "solo_hi", kOrigGain = "orig_gain", kBypass = "bypass";
}

// Per-slot editable state (message thread), mirrored into the engine's atomics.
struct LoopRegion { int64_t start = 0, end = 0; };
struct SlotInfo {
    juce::String name, path; bool loading = false; double lufsWhole = -200;
    float gainDb = 0; int64_t align = 0; std::vector<LoopRegion> loops; int activeLoop = -1;
};

class CompareProcessor : public juce::AudioProcessor, private juce::Timer, private juce::AudioProcessorValueTreeState::Listener {
public:
    CompareProcessor();
    ~CompareProcessor() override;
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Compare"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(compare::params::kBypass); }

    // ---- message-thread API (GUI)
    void addFiles(const juce::StringArray& paths);      // loads into free slots (background thread)
    void removeSlot(int s);
    void renameSlot(int s, const juce::String& n) { slotInfo[size_t(s)].name = n; sendChangeMessage(); }
    void setSlotGain(int s, float db, bool disengageMatch);
    void setOrigGain(float db, bool disengageMatch);
    void addLoop(int s, int64_t a, int64_t b);           // snapped to beats
    void activateLoop(int s, int idx);                   // -1 = none
    void removeLoop(int s, int idx);
    void moveLoop(int s, int idx, int64_t a, int64_t b);
    void seek(int64_t pos) { engine.seekTo = pos; }
    void requestAlign(bool allTracks);                  // automatic track align (background)
    void setManualAlign(int s, int64_t offset) { slotInfo[size_t(s)].align = offset; engine.slots[size_t(s)].align = offset; }
    int64_t snapToBeat(int64_t pos) const;
    const compare::Track* track(int s) const { return s >= 0 && s < compare::kSlots ? owned[size_t(s)].get() : nullptr; }
    bool isLoading() const { return pendingLoads.load() > 0; }
    std::atomic<double> hostBpm { 120.0 };
    std::atomic<bool> sendConnected { false };
    std::array<SlotInfo, compare::kSlots> slotInfo;
    double lastAlignScore = 0;
    juce::ChangeBroadcaster changes;                    // track list / gains changed (GUI listens)
    void sendChangeMessage() { changes.sendChangeMessage(); }
    void tick() { timerCallback(); }                    // tests
    bool waitForLoads(int timeoutMs);                   // tests

    // analysis display data (thread-safe snapshot). refresh: 0 short (3 s), 1 medium (10 s), 2 integrated (since reset)
    struct Analysis {
        std::array<double, compare::kLineBands> line{}, widthOrig{}, widthRef{};
        std::array<double, compare::kPunchBands> punch{}; std::array<bool, compare::kPunchBands> punchValid{};
        int origFrames = 0; bool haveRef = false;
    };
    Analysis analysis(int refresh);
    void resetAnalysis();

    juce::UndoManager undo;
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    compare::CompareEngine engine;
    std::atomic<double> currentRate { 48000.0 };
private:
    template <typename T> void processT(juce::AudioBuffer<T>&);
    void timerCallback() override;
    void parameterChanged(const juce::String&, float) override;
    void install(int slot, std::unique_ptr<compare::Track> t);
    void syncSlotToEngine(int s);
    double refLoudness(int s) const;
    juce::AudioFormatManager formats;
    juce::ThreadPool pool { 1 };
    std::array<std::unique_ptr<compare::Track>, compare::kSlots> owned;
    struct Retired { std::unique_ptr<compare::Track> t; uint64_t epoch; };
    std::vector<Retired> retired;
    std::atomic<int> pendingLoads { 0 };
    std::atomic<bool> prepared { false };
    compare::SendRing sendRing; juce::AudioBuffer<float> sendBuf; juce::AudioBuffer<double> sendBufD;
    // live analysis (background thread)
    struct LiveAnalysis { compare::Analyzer an; std::deque<compare::AnalysisFrame> recent; compare::SummaryAccum all; int64_t read = 0; };
    LiveAnalysis liveOrig, liveRef;
    std::mutex analysisMutex;
    std::unique_ptr<juce::Thread> analysisThread;
    void analysisStep();
    friend class AnalysisThread;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CompareProcessor)
};
