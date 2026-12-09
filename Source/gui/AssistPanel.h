#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "../assist/MixAssist.h"
#include "EqCurveView.h"
#include "AssistList.h"

class PeqProcessor;

namespace peq::ui {

// One proposal in the Mixing Assist list: number, title, values, reason (full text in the help bubble), ADD.
class SuggestionRow : public juce::Component, public juce::SettableTooltipClient {
public:
    SuggestionRow();
    void set(int number, const assist::Suggestion&, int appliedBand);
    void setReasonLines(int lines) { reasonLines = lines; }
    int preferredHeight(int width) const;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseEnter(const juce::MouseEvent&) override { if (onHover) onHover(number); }
    void mouseExit(const juce::MouseEvent&) override { if (onHover) onHover(-1); }
    std::function<void(int)> onHover;
    std::function<void()> onAdd;
private:
    int number = 1, applied = -1, reasonLines = 2;
    assist::Suggestion s;
    juce::TextButton add { "ADD" };
};

// Mixing Assist: pick the source type, LEARN on the playing input (before the EQ), get up to six proposals
// as dashed ghost bands in the graph, ADD them one by one or all at once. docs/MIX_ASSIST.md.
class AssistPanel : public juce::Component, private juce::Timer {
public:
    AssistPanel(PeqProcessor&, EqCurveView&);
    ~AssistPanel() override;
    static constexpr int kWidth = 300;
    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    // tests: feed audio directly and finish the pass
    void learnFromForTest(const float* x, int n, double rate);
    void showSuggestionsForTest(std::vector<assist::Suggestion> s) { suggestions = std::move(s); appliedBand.assign(suggestions.size(), -1); refreshRows(); }
    AssistList& listForTest() { return list; }
    int rowCountForTest() const { return rows.size(); }
private:
    void timerCallback() override;
    void startLearning();
    void stopLearning(bool analyseResult);
    void reanalyse();
    void addSuggestion(int index);
    void refreshRows();
    void updateGhosts();
    juce::Rectangle<int> statusArea() const;

    PeqProcessor& proc;
    EqCurveView& curve;
    assist::Learner learner;
    bool learning = false;
    std::vector<assist::Suggestion> suggestions;
    std::vector<int> appliedBand;                  // per suggestion: band index once added, else -1
    juce::ComboBox source;
    juce::TextButton learnB { "LEARN" }, addAll { "ADD ALL" }, clearB { "CLEAR" };
    AssistList list;
    juce::OwnedArray<SuggestionRow> rows;   // children of `list` (declared after it: deleted first)
    std::vector<float> pullBuf;
    juce::Rectangle<int> listArea, footArea;
    juce::String status;
};
} // namespace peq::ui
