#pragma once
#include "HumProcessor.h"
#include "gui/HumDisplay.h"
#include "gui/PeqLookAndFeel.h"

#include "FixUi.h"
namespace fixhum::ui { using fix::ui::Knob; using fix::ui::kSignature; }

class HumEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit HumEditor(HumProcessor&);
    ~HumEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    void setChoice(const juce::String& id, int v);
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    HumProcessor& proc;
    int savedW, savedH; bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    fixhum::ui::HumDisplay display;
    fixhum::ui::Knob fund { true }, harmDb { true }, slope, q, lines;
    peq::ui::ValueSlider manual { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Label fundL, harmL, slopeL, qL, linesL, baseL, optL;
    peq::ui::IconButton deltaB { "Output removed only", peq::ui::Icon::Headphones };
    juce::TextButton autoB { "AUTO" }, b50 { "50 Hz" }, b60 { "60 Hz" }, manB { "MANUAL" }, protectB { "PROTECT MUSIC" }, linearB { "LINEAR PHASE" };
    std::vector<std::unique_ptr<SA>> sAtt;
    std::unique_ptr<BA> deltaAtt, protectAtt, linearAtt;
    juce::Rectangle<int> header, status, pLeft, pMid, pRight;
};
