#pragma once
#include "HumProcessor.h"
#include "gui/HumDisplay.h"
#include "gui/PeqLookAndFeel.h"

namespace fixhum::ui {
inline const juce::Colour kSignature { 0xffffc061 };   // Fix suite: warm amber
class Knob : public juce::Slider {
public:
    explicit Knob(bool hero = false) : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow) {
        setTextBoxStyle(juce::Slider::TextBoxBelow, false, 86, hero ? 18 : 15);
        setColour(juce::Slider::textBoxTextColourId, peq::ui::colours::curve);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        getProperties().set("hero", hero);
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { showTextBox(); }
};
} // namespace fixhum::ui

class HumEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit HumEditor(HumProcessor&);
    ~HumEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    void setChoice(const juce::String& id, int v);
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    HumProcessor& proc;
    int savedW, savedH; bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    fixhum::ui::HumDisplay display;
    fixhum::ui::Knob fund { true }, harmDb { true }, slope, q, lines;
    juce::Slider manual { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Label fundL, harmL, slopeL, qL, linesL, baseL, optL;
    peq::ui::IconButton deltaB { "Output removed only", peq::ui::Icon::Headphones };
    juce::TextButton autoB { "AUTO" }, b50 { "50 Hz" }, b60 { "60 Hz" }, manB { "MANUAL" }, protectB { "PROTECT MUSIC" }, linearB { "LINEAR PHASE" };
    std::vector<std::unique_ptr<SA>> sAtt;
    std::unique_ptr<BA> deltaAtt, protectAtt, linearAtt;
    juce::Rectangle<int> header, status, pLeft, pMid, pRight;
};
