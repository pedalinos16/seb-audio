#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

class CrackleProcessor;

namespace fixcrackle::ui {
// Scrolling ~6 s view: input peak level (filled) and output peak (line); repaired crackle shows as red ticks whose
// height shows how many repairs fell into that moment.
class CrackleDisplay : public juce::Component, private juce::Timer {
public:
    explicit CrackleDisplay(CrackleProcessor&);
    void paint(juce::Graphics&) override;
private:
    void timerCallback() override;
    float yFor(float db) const;
    CrackleProcessor& proc;
    struct Frame { float in = -120, out = -120; int repairs = 0; };
    static constexpr int kFrames = 180;
    std::array<Frame, kFrames> hist {};
    int head = 0, lastEvents = 0;
};
} // namespace fixcrackle::ui
