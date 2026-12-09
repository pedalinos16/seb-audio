#pragma once
#include "PressProcessor.h"
#include "gui/PressViews.h"
#include "gui/PeqLookAndFeel.h"
#include "gui/DynAssistPanel.h"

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
    // tests: Ratio and Knee are locked by styles with a fixed ratio (e.g. Vocal)
    bool ratioKneeGreyedForTest() const { return ratioKneeLocked && !knobs[1].knob->isEnabled() && !knobs[2].knob->isEnabled(); }
    bool ratioKneeEnabledForTest() const { return !ratioKneeLocked && knobs[1].knob->isEnabled() && knobs[2].knob->isEnabled(); }
private:
    void applyStyleLocks(int styleIndex);
    struct LabeledKnob { std::unique_ptr<press::ui::Knob> knob; std::unique_ptr<juce::Label> label; };
    void timerCallback() override;
    PressProcessor& proc;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    peq::ui::DynAssistPanel assist;
    press::ui::KneeView knee; press::ui::HistoryView history; press::ui::ScMeter scMeter; press::ui::ScEqView scEq;
    juce::Label styleL, charL, styleDesc, osL, stereoL, scL, listenL;
    juce::TextButton scIn { "IN" }, scB { "EXT" }, eqB { "SC EQ" }, autoRelB { "AUTO RELEASE" }, autoGainB { "AUTO GAIN" }, postB { "POST" }, assistB { "ASSIST" };
    peq::ui::IconButton listenB { "SC Listen", peq::ui::Icon::Headphones };
    juce::ComboBox style, character, oversampling, stereo;
    std::vector<LabeledKnob> knobs;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> cAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> bAtt;
    float inM = -90, outM = -90, grM = 0, grHold = 0; int holdAge = 0;
    bool lockKnown = false, ratioKneeLocked = false; int lockedStyle = -1;   // state of the Ratio / Knee lock (see applyStyleLocks)
    juce::String ratioTip, kneeTip;                                           // the normal help texts, restored when unlocked
    juce::Rectangle<int> meterArea, knobArea, header, status, meterPanel, stylePanel, mainPanel, outPanel;
};
