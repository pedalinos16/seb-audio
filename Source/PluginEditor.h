#pragma once
#include "PluginProcessor.h"
#include "gui/EqCurveView.h"
#include "gui/AssistPanel.h"
#include "gui/PeqLookAndFeel.h"

class PeqEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit PeqEditor(PeqProcessor&);
    ~PeqEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    static inline const juce::Colour kSignature { 0xff4fc3f7 };
private:
    void timerCallback() override;
    PeqProcessor& proc;
    int savedW, savedH;
    bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    peq::ui::EqCurveView curve;
    juce::ComboBox range, phase, res;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> phaseAtt, resAtt;
    juce::TextButton analyzer { "ANALYZER" }, pre { "PRE" }, post { "POST" }, scBtn { "SC" }, assistBtn { "ASSIST" };
    peq::ui::AssistPanel assist;
    juce::Slider out { juce::Slider::LinearBar, juce::Slider::NoTextBox };
    juce::Label outL, rangeL, phaseL;
    juce::AudioProcessorValueTreeState::SliderAttachment outAtt;
    juce::Rectangle<int> header, status, graphFrame, meterArea;
    float inMeter = -100, outMeter = -100, inHold = -100, outHold = -100;
    int statusTick = 0;
    int inHoldAge = 0, outHoldAge = 0;
};
