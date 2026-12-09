#pragma once
#include "RiderProcessor.h"
#include "gui/PeqLookAndFeel.h"
#include <vector>

namespace rider::ui {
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

// Big rider fader: shows the ride, range min/max shaded; dragging = touch (manual override, riding resumes on release).
class RiderFader : public juce::Component, public juce::SettableTooltipClient {
public:
    explicit RiderFader(RiderProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
private:
    float yFor(float db) const; float dbFor(float y) const;
    RiderProcessor& proc; float grabOffset = 0;
};

class RideDisplay : public juce::Component {
public:
    explicit RideDisplay(RiderProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
    void pull();
private:
    RiderProcessor& proc;
    std::vector<rider::RiderEngine::HistPoint> pts = std::vector<rider::RiderEngine::HistPoint>(1200, rider::RiderEngine::HistPoint { -120, -120, -21, 0, false });
    int head = 0, lastRead = 0;
};
} // namespace rider::ui

class RiderEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit RiderEditor(RiderProcessor&);
    ~RiderEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
private:
    struct LabeledKnob { std::unique_ptr<rider::ui::Knob> knob; std::unique_ptr<juce::Label> label; };
    void timerCallback() override;
    void setChoice(const juce::String& id, int v);
    RiderProcessor& proc;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    rider::ui::RiderFader fader; rider::ui::RideDisplay display;
    juce::Label modeL, speedL, faderL;
    juce::TextButton offB { "OFF" }, writeB { "WRITE" }, readB { "READ" }, slowB { "SLOW" }, fastB { "FAST" }, musicB { "MUSIC SIDE CHAIN" };
    std::vector<LabeledKnob> knobs;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> bAtt;
    float inM = -90, outM = -90;
    juce::Rectangle<int> meterArea, ledArea, knobArea, header, status, faderPanel;
};
