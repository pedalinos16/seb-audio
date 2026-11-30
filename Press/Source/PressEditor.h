#pragma once
#include "PressProcessor.h"
#include "gui/PressViews.h"
#include "gui/PeqLookAndFeel.h"

namespace press::ui {
class Knob : public juce::Slider {
public:
    Knob() : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow) {
        setTextBoxStyle(juce::Slider::TextBoxBelow, false, 66, 15);
        setColour(juce::Slider::textBoxTextColourId, peq::ui::colours::curve);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { showTextBox(); }
};
} // namespace press::ui

class PressEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit PressEditor(PressProcessor&);
    ~PressEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
private:
    struct LabeledKnob { std::unique_ptr<press::ui::Knob> knob; std::unique_ptr<juce::Label> label; };
    void timerCallback() override;
    PressProcessor& proc;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    press::ui::KneeView knee; press::ui::HistoryView history; press::ui::ScMeter scMeter; press::ui::ScEqView scEq;
    juce::Label styleL, charL, styleDesc, osL, stereoL, scL, listenL;
    juce::TextButton scIn { "IN" }, scB { "EXT" }, eqB { "SC EQ" }, autoRelB { "AUTO RELEASE" }, autoGainB { "AUTO GAIN" }, postB { "POST" };
    peq::ui::IconButton listenB { "SC Listen", peq::ui::Icon::Headphones };
    juce::ComboBox style, character, oversampling, stereo;
    std::vector<LabeledKnob> knobs;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> cAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> bAtt;
    float inM = -90, outM = -90, grM = 0, grHold = 0; int holdAge = 0;
    juce::Rectangle<int> meterArea, knobArea, header, status, meterPanel, stylePanel, mainPanel, outPanel;
};
