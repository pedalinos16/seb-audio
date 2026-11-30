#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "dsp/NoiseEngine.h"

class NoiseProcessor;

namespace fixnoise::ui {
// Spectrum 20 Hz - 20 kHz: input (grey), output (amber), noise estimate / learned profile (red line), and the
// reduction curve (8 points, extra reduction -12..+12 dB): drag a point down for more reduction there, Alt-click resets it.
class NoiseDisplay : public juce::Component, private juce::Timer {
public:
    explicit NoiseDisplay(NoiseProcessor&);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    float xFor(double hz) const; float yFor(float db) const; float curveY(float db) const; float curveDbFor(float y) const;
    int pointAt(juce::Point<float>) const;
    NoiseProcessor& proc;
    std::array<float, NoiseEngine::kDisplayBands> in {}, out {}, nz {};
    int drag = -1;
};
} // namespace fixnoise::ui
