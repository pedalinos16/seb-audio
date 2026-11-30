#pragma once
#include "ClickProcessor.h"
#include "gui/ClickDisplay.h"
#include "FixUi.h"

class ClickEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit ClickEditor(ClickProcessor&);
    ~ClickEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    void setChoice(const juce::String& id, int v);
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    ClickProcessor& proc;
    int savedW, savedH; bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    fixclick::ui::ClickDisplay display;
    fix::ui::Knob sens { true }, widen, skew;
    juce::Label sensL, widenL, skewL, modeL;
    peq::ui::IconButton deltaB { "Output clicks only", peq::ui::Icon::Headphones };
    juce::TextButton clicksB { "CLICKS" }, mouthB { "MOUTH CLICKS" }, linkB { "STEREO LINK" };
    std::vector<std::unique_ptr<SA>> sAtt;
    std::unique_ptr<BA> deltaAtt, linkAtt;
    juce::Rectangle<int> header, status, pLeft, pRight;
};
