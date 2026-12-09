#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

class RevealProcessor;

namespace reveal::ui {
// Calibration assistant: reference noise (-20 dBFS RMS pink noise replaces the output); the user measures the level at
// the listening position with an SPL meter or a phone app and types it in.
class CalibrationPanel : public juce::Component {
public:
    explicit CalibrationPanel(RevealProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;
    void update();   // editor timer
    std::function<void()> onClose;
private:
    RevealProcessor& proc;
    juce::TextButton noiseB { "PLAY REFERENCE NOISE" }, applySplB { "APPLY" }, closeB { "CLOSE" };
    juce::TextEditor splEdit;
    juce::Label stepsL, splL, resultL;
};
} // namespace reveal::ui
