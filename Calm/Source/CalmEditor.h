#pragma once
#include "CalmProcessor.h"
#include "gui/CalmGraph.h"
#include "gui/PeqLookAndFeel.h"
#include "gui/DynAssistPanel.h"
#include <map>

namespace calm::ui {
class Knob : public juce::Slider {
public:
    explicit Knob(bool small = false) : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow) {
        setTextBoxStyle(juce::Slider::TextBoxBelow, false, small ? 56 : 70, small ? 14 : 16);
        setColour(juce::Slider::textBoxTextColourId, peq::ui::colours::curve);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { showTextBox(); }
};
} // namespace calm::ui

class CalmEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit CalmEditor(CalmProcessor&);
    ~CalmEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    struct LabeledKnob { std::unique_ptr<calm::ui::Knob> knob; std::unique_ptr<juce::Label> label; };
    LabeledKnob& addKnob(const juce::String& id, const juce::String& name, juce::uint32 colour, bool small);
    void timerCallback() override;
    void applyFreeze();
    void setParam(const juce::String& id, float v);
    void layoutKnob(LabeledKnob& k, juce::Rectangle<int> r, int labelH = 14);
    CalmProcessor& proc;
    int savedW, savedH; bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    calm::ui::CalmGraph graph;
    peq::ui::DynAssistPanel assist;   // Mixing Assist: side panel left of the controls (docs/MIX_ASSIST.md)
    std::map<juce::String, LabeledKnob> knobs;
    juce::Label stereoTitle, tiltTitle, scaleTitle, lowL, highL, detL, atkL, relL;
    juce::TextButton soft { "SOFT" }, hard { "HARD" }, scIn { "IN" }, scExt { "EXT" }, lowLat { "LOW LATENCY" }, autoGain { "AUTO GAIN" },
        assistB { "ASSIST" }, freezeB { "FREEZE" }, clearB { "CLEAR" };
    peq::ui::IconButton delta { "Delta", peq::ui::Icon::Headphones };
    juce::Label modeL, scL, deltaL, resL, qualL, phaseL;
    juce::Rectangle<int> header, status, sidePanel, knobPanel;
    juce::ComboBox resolution, stereoMode, quality, phase;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> cAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> bAtt;
};
