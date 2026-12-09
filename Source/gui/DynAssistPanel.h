#pragma once
// Mixing Assist panel for the dynamics plug-ins (Press, Ceiling, Bands): choose the source (or the destination),
// LEARN on the playing input, get a few proposals as parameter changes, ADD them one by one or all at once
// (one undo step each). Analysis: Source/assist/DynAssist.*, docs/MIX_ASSIST.md ("Dynamics assists").
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../assist/DynAssist.h"
#include "../AnalyzerFifo.h"
#include "AssistList.h"

namespace peq::ui {

class DynSuggestionRow : public juce::Component, public juce::SettableTooltipClient {
public:
    DynSuggestionRow();
    void set(int number, const assist::DynSuggestion&, const juce::String& values, bool applied);
    void setReasonLines(int lines) { reasonLines = lines; }
    int preferredHeight() const { return 22 + 14 * valueLines + 14 * reasonLines + 8; }
    void paint(juce::Graphics&) override;
    void resized() override;
    std::function<void()> onAdd;
private:
    int number = 1, reasonLines = 3, valueLines = 1; bool done = false;
    juce::String title, values, reason;
    juce::TextButton add { "ADD" };
};

class DynAssistPanel : public juce::Component, private juce::Timer {
public:
    struct Host {
        juce::AudioProcessorValueTreeState& apvts;
        juce::UndoManager& undo;
        juce::ValueTree& uiState;
        peq::AnalyzerFifo& fifo;                 // interleaved L, R of the input, filled while `active` is set
        std::atomic<bool>& active;
        std::atomic<double>& sampleRate;
        assist::DynPlugin plugin;
        std::function<int()> inputChannels;      // 1 or 2
    };
    explicit DynAssistPanel(const Host&);
    ~DynAssistPanel() override;
    static constexpr int kWidth = 300;
    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    // tests: feed interleaved audio directly and finish the pass
    void learnFromForTest(const float* interleaved, int frames, double rate, int channels = 2);
    int numProposals() const { return int(suggestions.size()); }
    void showSuggestionsForTest(std::vector<assist::DynSuggestion> s) { suggestions = std::move(s); applied.assign(suggestions.size(), 0); refreshRows(); }
    AssistList& listForTest() { return list; }
    int rowCountForTest() const { return rows.size(); }
    void applyAllForTest() { h.undo.beginNewTransaction(); for (size_t i = 0; i < suggestions.size(); ++i) apply(int(i)); refreshRows(); }
private:
    void timerCallback() override;
    void startLearning();
    void stopLearning(bool analyseResult);
    void reanalyse();
    void apply(int index);
    void refreshRows();
    juce::String valuesText(const assist::DynSuggestion&) const;
    juce::Rectangle<int> statusArea() const;

    Host h;
    assist::DynLearner learner;
    bool learning = false;
    std::vector<assist::DynSuggestion> suggestions;
    std::vector<char> applied;
    juce::ComboBox source;
    juce::TextButton learnB { "LEARN" }, addAll { "ADD ALL" }, clearB { "CLEAR" };
    AssistList list;
    juce::OwnedArray<DynSuggestionRow> rows;   // children of `list` (declared after it: deleted first)
    std::vector<float> pullBuf; int carry = 0; float carryVal = 0;
    juce::Rectangle<int> listArea, footArea;
    juce::String status;
};
} // namespace peq::ui
