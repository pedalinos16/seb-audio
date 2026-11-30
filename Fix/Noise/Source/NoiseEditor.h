#pragma once
#include "NoiseProcessor.h"
#include "gui/NoiseDisplay.h"
#include "FixUi.h"

class NoiseEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit NoiseEditor(NoiseProcessor&);
    ~NoiseEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    void setChoice(const juce::String& id, int v);
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    NoiseProcessor& proc;
    int savedW, savedH; bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    fixnoise::ui::NoiseDisplay display;
    fix::ui::Knob reduction { true }, tonal, threshold, artifact;
    juce::Label reductionL, tonalL, thresholdL, artifactL, modeL;
    peq::ui::IconButton deltaB { "Output noise only", peq::ui::Icon::Headphones };
    juce::TextButton adaptiveB { "ADAPTIVE" }, learnedB { "LEARNED" }, learnB { "LEARN" };
    std::vector<std::unique_ptr<SA>> sAtt;
    std::unique_ptr<BA> deltaAtt;
    juce::Rectangle<int> header, status, pLeft, pMid, pRight;
};
