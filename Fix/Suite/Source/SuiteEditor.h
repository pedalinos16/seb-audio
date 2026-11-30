#pragma once
#include "SuiteProcessor.h"
#include "FixUi.h"

// Left: the chain (stations in processing order: on / off, up / down, latency); right: the page of the selected
// station - the module's own editor, exactly as in the single plug-in.
class SuiteEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit SuiteEditor(SuiteProcessor&);
    ~SuiteEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void showPage(int station);
    int currentPage() const noexcept { return page; }
private:
    struct Row : juce::Component {
        Row(SuiteEditor&, int station);
        void paint(juce::Graphics&) override;
        void resized() override;
        void mouseUp(const juce::MouseEvent&) override;
        SuiteEditor& ed; const int station;
        juce::TextButton up { juce::String::charToString(0x25b2) }, down { juce::String::charToString(0x25bc) };
        peq::ui::IconButton power { "On / off", peq::ui::Icon::Power };
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;
    };
    void timerCallback() override;
    void layoutRows();
    SuiteProcessor& proc;
    int savedW, savedH, page = 0; bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    std::vector<std::unique_ptr<Row>> rows;
    std::unique_ptr<juce::AudioProcessorEditor> pageEd;
    juce::Rectangle<int> header, status, chain, pageArea;
};
