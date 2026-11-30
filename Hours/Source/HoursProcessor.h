#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/TimeTracker.h"

// Hours: project time tracking. Audio passes through untouched; the audio thread only notes whether the host plays.
class HoursProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    HoursProcessor();
    ~HoursProcessor() override;
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override { notePlayhead(); }
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override { notePlayhead(); }
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Hours"; }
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
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter("bypass"); }

    juce::UndoManager undo;
    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };
    hours::TimeTracker tracker;            // message thread only

    // settings (stored with the project)
    juce::String projectId, projectName { "Untitled project" }, currency { "EUR" };
    double rate = 0, budgetHours = 0;
    juce::StringArray taskNames { "Production", "Recording", "Editing", "Mixing", "Mastering", "Revisions" };
    double recoveredSeconds = 0;           // time restored from the journal at load (shown once)

    // overview over all projects from the journal folder: seconds in [from, to)
    double allProjectsBetween(double from, double to) const;
    void writeJournal() const;
    static juce::File journalDir();
    static double nowUnix() { return juce::Time::getCurrentTime().toMilliseconds() / 1000.0; }

    std::function<double()> clock = [] { return nowUnix(); };               // injectable for tests
    std::function<hours::Inputs()> inputs;                                  // default: real host / system state
    void tickForTest() { timerCallback(); }
    bool isLeader() const;

private:
    void notePlayhead() noexcept;
    void timerCallback() override;
    juce::ValueTree toTree() const;
    void fromTree(const juce::ValueTree&);
    void registerInstance();
    std::atomic<bool> playing { false };
    std::atomic<juce::int64> lastBlockMs { 0 };
    int ticks = 0;
};
