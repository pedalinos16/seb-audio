#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "presets/FactoryPresets.h"
#include "RevealParameters.h"
#include "maskcore/AnalysisWorker.h"

// Reveal: psychoacoustic masking analyser / unmasking processor.
// The main input and the side chain are analysed on a background thread for the display (target vs. masker); the
// unmasking processor makes its own, deterministic decision in the audio thread (UnmaskEngine).
class RevealProcessor : public juce::AudioProcessor, private juce::Timer, private juce::ValueTree::Listener {
public:
    RevealProcessor();
    ~RevealProcessor() override;
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Reveal"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    SA_PRESET_PROGRAMS
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter(reveal::params::kBypass); }
    void updateTrackProperties(const TrackProperties&) override;

    juce::UndoManager undo;
    sa::PresetBank presetBank {};
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };   // width, height, axis, trackName (user), hostTrackName, hostTrackColour,
                                        // role (0 Track, 1 Analyzer), group, offsetMs (delay compensation)
    maskcore::bus::SharedBus bus;       // declared before `analysis`: the worker (which publishes) stops first
    maskcore::AnalysisWorker analysis;
    reveal::UnmaskEngine unmask;
    std::atomic<double> currentRate { 48000.0 };
    // name shown for this instance: user-edited name, else the host's track name, else "Track"
    juce::String displayName() const;
    juce::String groupName() const { auto g = uiState.getProperty("group").toString(); return g.isNotEmpty() ? g : juce::String("Default"); }
    maskcore::bus::Role role() const { return int(uiState.getProperty("role", 1)) == 0 ? maskcore::bus::Role::Track : maskcore::bus::Role::Analyzer; }
    // what this track is meant to be in the mix (uiState "priority": 0 auto from the name, 1 lead, 2 normal, 3 background)
    maskcore::bus::Priority priority() const;
    juce::String busStatus() const;
    int otherInstances() const;   // live instances of the group besides this one (message thread)
    // one-click suggestion: applied here (this instance is the masker) or sent to the masker's instance
    void applyCommand(const maskcore::bus::SharedBus::Command&);
    bool sendSuggestion(int slot, uint64_t owner, const maskcore::bus::SharedBus::Command&);
    juce::String lastReceived;    // shown in the editor after a remote suggestion arrived
    // the last suggestion applied here (LOWER in an Analyzer's conflict list): the values before it, for UNDO
    struct AppliedSuggestion { std::array<float, 6> before {}, applied {}; juce::String from; int fromSlot = -1; bool active = false; };
    AppliedSuggestion suggestion;
    int suggestionState() const;   // 0 none, 1 values set by a suggestion, 2 set by a suggestion and changed by hand since
    void undoSuggestion();         // back to the values before the suggestion (one undo step)
    juce::String suggestionText() const;
    // effective calibration (full-scale sine = X dB SPL) after Auto / Manual and the listening profile
    std::atomic<float> effectiveCal { 90.0f };
    std::atomic<float> scLevelDbfs { -100.0f };   // side-chain input level (fast rise, ~3 s fall), dBFS re a full-scale sine
    // what this instance does right now, in plain words (status line); colour: 0 active, 1 warning, 2 inactive
    juce::String whatHappens(const juce::String& sideChainName, int& state) const;
    bool autoLevel() const { return int(apvts.getRawParameterValue(reveal::params::kLevelMode)->load()) < 3; }
    bool headphones() const { return int(apvts.getRawParameterValue(reveal::params::kListening)->load()) == 1; }
    bool levelModel() const { return int(apvts.getRawParameterValue(reveal::params::kModel)->load()) == 1; }

    // ---- calibration assistant ----
    // reference noise: pink, -20 dBFS RMS (re a full-scale sine), replaces the output while on (fades in over 1 s);
    std::atomic<bool> calNoise { false };
    static constexpr float kNoiseDbfs = -20.0f;
    // full-scale-sine calibration from a measured SPL of the reference noise; sets the active profile, Manual level
    void applyMeasuredSpl(float splOfNoise);
private:
    void timerCallback() override;
    void valueTreePropertyChanged(juce::ValueTree&, const juce::Identifier&) override;
    void openBus();
    reveal::params::Refs refs;
    uint32_t cmdSeq = 0xffffffffu;
    void syncGroupSettings();
    uint32_t setSeq = 0; bool haveLocal = false; bool publishLocalSettings = false; maskcore::bus::SharedBus::Settings lastLocal; int lastListening = -1;
    juce::String lastName; int lastRole = -1; uint32_t lastColour = 0; int lastPriority = -1;
    int64_t fallbackPos = 0;
    std::atomic<int> wantedLatency { 0 };
    // pink-noise generator (Paul Kellet's filter), audio thread
    uint32_t rng = 22222; double pk[7] {}; double noiseGain = 1, noiseFade = 0;
    float nextNoise() noexcept;
    JUCE_DECLARE_WEAK_REFERENCEABLE(RevealProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RevealProcessor)
};
