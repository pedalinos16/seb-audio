#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

class ClickProcessor;

namespace fixclick::ui {
// Scrolling ~6 s view: input peak level (filled) and output peak (line); every repaired click is a red tick whose
// height shows how many repairs fell into that moment.
class ClickDisplay : public juce::Component, private juce::Timer {
public:
    explicit ClickDisplay(ClickProcessor&);
    void paint(juce::Graphics&) override;
private:
    void timerCallback() override;
    float yFor(float db) const;
    ClickProcessor& proc;
    struct Frame { float in = -120, out = -120; int repairs = 0; };
    static constexpr int kFrames = 180;
    std::array<Frame, kFrames> hist {};
    int head = 0, lastEvents = 0;
};
} // namespace fixclick::ui
