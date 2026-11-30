#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

class PlosiveProcessor;

namespace fixplosive::ui {
// Scrolling ~6 s view: low-frequency level (20-80 Hz, filled), voice level (line), LF background (dashed) and the
// reduction applied, hanging from the top; every pop that was reduced gets a marker.
class PlosiveDisplay : public juce::Component, private juce::Timer {
public:
    explicit PlosiveDisplay(PlosiveProcessor&);
    void paint(juce::Graphics&) override;
private:
    void timerCallback() override;
    float yFor(float db) const;
    PlosiveProcessor& proc;
    struct Frame { float lf = -120, voice = -120, bg = -120, red = 0; bool event = false; };
    static constexpr int kFrames = 180;   // 180 x 33 ms = 6 s
    std::array<Frame, kFrames> hist {};
    int head = 0, lastEvents = 0;
};
} // namespace fixplosive::ui
