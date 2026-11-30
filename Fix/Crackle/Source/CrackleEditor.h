#pragma once
#include "CrackleProcessor.h"
#include "gui/CrackleDisplay.h"
#include "FixUi.h"

class CrackleEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit CrackleEditor(CrackleProcessor&);
    ~CrackleEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    void setChoice(const juce::String& id, int v);
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    CrackleProcessor& proc;
    int savedW, savedH; bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    fixcrackle::ui::CrackleDisplay display;
    fix::ui::Knob amount { true };
    juce::Label amountL, qualityL;
    peq::ui::IconButton deltaB { "Output crackle only", peq::ui::Icon::Headphones };
    juce::TextButton lowB { "LOW" }, medB { "MEDIUM" }, highB { "HIGH" }, linkB { "STEREO LINK" };
    std::vector<std::unique_ptr<SA>> sAtt;
    std::unique_ptr<BA> deltaAtt, linkAtt;
    juce::Rectangle<int> header, status, pLeft, pRight;
};
