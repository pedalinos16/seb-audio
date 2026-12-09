#pragma once
#include "BandsProcessor.h"
#include "gui/BandsGraph.h"
#include "gui/PeqLookAndFeel.h"
#include "gui/DynAssistPanel.h"
#include <map>

namespace bands::ui {
class Knob : public juce::Slider {
public:
    Knob() : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow) {
        setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 15);
        setColour(juce::Slider::textBoxTextColourId, peq::ui::colours::curve);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { showTextBox(); }   // double-click: type a value
};
} // namespace bands::ui

class BandsEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit BandsEditor(BandsProcessor&);
    ~BandsEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
private:
    struct LabeledKnob { std::unique_ptr<bands::ui::Knob> knob; std::unique_ptr<juce::Label> label; juce::String suffix; };
    void timerCallback() override;
    void bindBand(int b);
    void layoutKnob(LabeledKnob&, juce::Rectangle<int>);
    BandsProcessor& proc;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    peq::ui::DynAssistPanel assist;
    bands::ui::BandsGraph graph;
    juce::Label bandTitle, hint, phaseL, osL, anL;
    juce::TextButton freezeB { "FREEZE" }, assistB { "ASSIST" },
        soloB { "SOLO" }, muteB { "MUTE" }, bandBypB { "BYPASS" }, trigB { "TRIGGER" }, scB { "EXT SC" }, delB { "DELETE" };
    juce::Rectangle<int> header, status;
    juce::ComboBox phase, oversampling, analyzer, mode, stereo, slope;
    std::vector<LabeledKnob> bandKnobs;   // per selected band
    LabeledKnob mixK, outK;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> bandSAtt, globalSAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> bandCAtt, globalCAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> bandBAtt, globalBAtt;
    int bound = -2;
    float inMeter = -90, outMeter = -90;
    juce::Rectangle<int> panelArea, globalArea, meterArea;
};
