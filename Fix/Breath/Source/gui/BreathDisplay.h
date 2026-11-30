#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

class BreathProcessor;

namespace fixbreath::ui {
// Scrolling ~6 s view: input level (filled), voice reference (line), noise floor (dashed); frames that look like a
// breath are shaded, the reduction applied hangs from the top, every breath gets a marker.
class BreathDisplay : public juce::Component, private juce::Timer {
public:
    explicit BreathDisplay(BreathProcessor&);
    void paint(juce::Graphics&) override;
private:
    void timerCallback() override;
    float yFor(float db) const;
    BreathProcessor& proc;
    struct Frame { float level = -120, voice = -120, floor = -120, red = 0, like = 0; bool event = false; };
    static constexpr int kFrames = 180;
    std::array<Frame, kFrames> hist {};
    int head = 0, lastEvents = 0;
};
} // namespace fixbreath::ui
