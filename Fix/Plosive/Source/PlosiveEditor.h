#pragma once
#include "PlosiveProcessor.h"
#include "gui/PlosiveDisplay.h"
#include "FixUi.h"

class PlosiveEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit PlosiveEditor(PlosiveProcessor&);
    ~PlosiveEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    void setChoice(const juce::String& id, int v);
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    PlosiveProcessor& proc;
    int savedW, savedH; bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    fixplosive::ui::PlosiveDisplay display;
    fix::ui::Knob sens { true }, strength { true }, limit;
    juce::Label sensL, strengthL, limitL, modeL;
    peq::ui::IconButton deltaB { "Output removed only", peq::ui::Icon::Headphones };
    juce::TextButton gentleB { "GENTLE" }, strongB { "STRONG" };
    std::vector<std::unique_ptr<SA>> sAtt;
    std::unique_ptr<BA> deltaAtt;
    juce::Rectangle<int> header, status, pLeft, pRight;
};
