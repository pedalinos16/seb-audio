#pragma once
#include "BreathProcessor.h"
#include "gui/BreathDisplay.h"
#include "FixUi.h"

class BreathEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit BreathEditor(BreathProcessor&);
    ~BreathEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    void setChoice(const juce::String& id, int v);
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    BreathProcessor& proc;
    int savedW, savedH; bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    fixbreath::ui::BreathDisplay display;
    fix::ui::Knob gain { true }, target { true }, fade, sens;
    juce::Label gainL, targetL, fadeL, sensL, modeL;
    peq::ui::IconButton deltaB { "Output removed only", peq::ui::Icon::Headphones };
    juce::TextButton gainB { "GAIN" }, targetB { "TARGET" };
    std::vector<std::unique_ptr<SA>> sAtt;
    std::unique_ptr<BA> deltaAtt;
    juce::Rectangle<int> header, status, pLeft, pRight;
};
