#pragma once
#include "EssProcessor.h"
#include "gui/EssDisplay.h"
#include "gui/PeqLookAndFeel.h"

namespace ess::ui {
inline const juce::Colour kSignature { 0xffc58bff };   // Ess signature colour (design 2)
// Rotary knob: double-click opens a text field for typing the value; Alt-click resets to default.
class Knob : public juce::Slider {
public:
    explicit Knob(bool hero = false) : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow) {
        setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, hero ? 18 : 15);
        setColour(juce::Slider::textBoxTextColourId, peq::ui::colours::curve);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        getProperties().set("hero", hero);
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { showTextBox(); }
    std::function<float()> meter;   // optional ring meter (dB, -60..0)
    void paint(juce::Graphics& g) override;
};
} // namespace ess::ui

class EssEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit EssEditor(EssProcessor&);
    ~EssEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    void applyLearn();
    void setChoice(const juce::String& id, int v);
    int lastLearn = 0;
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    EssProcessor& proc;
    int savedW, savedH; bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    ess::ui::ScrollingDisplay display;
    ess::ui::BandController band;
    ess::ui::Knob thr { true }, range { true }, lookahead, link, sAmt, shAmt;
    juce::Slider input { juce::Slider::LinearBar, juce::Slider::TextBoxLeft }, output { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Label thrL, rangeL, laL, linkL, sL, shL, modeL, procL, scL, osL, inL, outL;
    peq::ui::IconButton deltaB { "Delta", peq::ui::Icon::Headphones }, laPower { "Lookahead", peq::ui::Icon::Power };
    juce::TextButton autoThr { "AUTO" }, learnB { "LEARN" }, statsB { "STATS" }, auditionB { "AUDITION" },
        vocalB { "SINGLE VOCAL" }, allroundB { "ALLROUND" }, wideB { "WIDE BAND" }, splitB { "SPLIT BAND" }, specB { "SPECTRAL" }, scInB { "IN" }, scExtB { "EXT" };
    juce::ComboBox oversampling, stereoMode;
    std::vector<std::unique_ptr<SA>> sAtt;
    std::vector<std::unique_ptr<CA>> cAtt;
    std::unique_ptr<BA> laOnAtt, autoThrAtt;
    juce::Rectangle<int> header, status, meters, pLeft, pMid, pRight;
    float inHold = -90, outHold = -90, grHold = 0;
};
