#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/CalmParams.h"
#include "../CalmParameters.h"

class CalmProcessor;

namespace calm::ui {
// Frequency graph: input spectrum, live reduction, sensitivity ("depth") curve with draggable nodes.
class CalmGraph : public juce::Component, private juce::Timer {
public:
    explicit CalmGraph(CalmProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
private:
    void timerCallback() override;
    float xForFreq(float f) const; float freqForX(float x) const;
    float yForSens(float db) const; float sensForY(float y) const;
    juce::Point<float> nodePos(int b) const;
    int hitNode(juce::Point<float>) const;
    void setParam(int b, const char* what, float v);
    void showMenu(int b);
    CalmProcessor& proc;
    params::Refs refs;
    juce::Rectangle<float> plot;
    std::array<float, kDisplayPoints> inDb{}, redDb{};
    int hovered = -1, dragging = -1;
    juce::Point<float> dragStart; float f0 = 0, s0 = 0;
    static constexpr float kSensRange = 24.0f;
};
} // namespace calm::ui
