#pragma once
#include "CeilingProcessor.h"
#include "gui/CeilingDisplay.h"
#include "gui/PeqLookAndFeel.h"
#include "gui/DynAssistPanel.h"

namespace ceiling::ui {
class Knob : public juce::Slider {
public:
    Knob() : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow) {
        setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 16);
        setColour(juce::Slider::textBoxTextColourId, peq::ui::colours::curve);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { showTextBox(); }   // type a value
};
} // namespace ceiling::ui

class CeilingEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit CeilingEditor(CeilingProcessor&);
    ~CeilingEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
private:
    struct LabeledKnob { std::unique_ptr<ceiling::ui::Knob> knob; std::unique_ptr<juce::Label> label; };
    void timerCallback() override;
    void setCompact(bool c);
    CeilingProcessor& proc;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    peq::ui::DynAssistPanel assist;
    ceiling::ui::LevelDisplay display;
    juce::Label styleL, styleDesc, advL, osL, ditherL, dispL;
    juce::TextButton tpB { "TRUE PEAK" }, unityB { "UNITY GAIN" }, dcB { "DC" }, compactB { "COMPACT" }, resetB { "RESET" }, assistB { "ASSIST" };
    peq::ui::IconButton auditionB { "Audition", peq::ui::Icon::Headphones };
    juce::ComboBox style, oversampling, dither, shaping, dispMode, scale, loudMode;
    std::vector<LabeledKnob> knobs;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> cAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> bAtt;
    bool compact = false;
    float outL = -90, outR = -90, gr = 0, grHold = 0; int grHoldAge = 0;
    juce::Rectangle<int> meterArea, loudArea, knobArea, header, status, rightPanel, stylePanel, advPanel;
};
