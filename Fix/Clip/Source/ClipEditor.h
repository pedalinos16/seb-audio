#pragma once
#include "ClipProcessor.h"
#include "gui/ClipDisplay.h"
#include "FixUi.h"

class ClipEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit ClipEditor(ClipProcessor&);
    ~ClipEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    ClipProcessor& proc;
    int savedW, savedH; bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    fixclip::ui::ClipDisplay display;
    fix::ui::Knob threshold { true }, quality, gain;
    juce::Label thresholdL, qualityL, gainL;
    peq::ui::IconButton deltaB { "Output restored only", peq::ui::Icon::Headphones };
    juce::TextButton autoB { "AUTO" }, autoGainB { "AUTO GAIN" };
    std::vector<std::unique_ptr<SA>> sAtt;
    std::unique_ptr<BA> deltaAtt, autoAtt, autoGainAtt;
    juce::Rectangle<int> header, status, pLeft, pRight;
};
