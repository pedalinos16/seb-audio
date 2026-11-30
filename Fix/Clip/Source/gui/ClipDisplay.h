#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

class ClipProcessor;

namespace fixclip::ui {
// Level histogram of the input (how often each level occurs, -48..0 dBFS): clipping shows as a spike at the clip
// level on the right. The detected (auto) or set (manual) clip level is a vertical line; the manual one can be dragged.
class ClipDisplay : public juce::Component, private juce::Timer {
public:
    explicit ClipDisplay(ClipProcessor&);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    float xFor(float db) const; float dbFor(float x) const;
    ClipProcessor& proc;
    std::vector<float> hist;
    bool dragging = false;
};
} // namespace fixclip::ui
