#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "gui/SpectrumAnalyzer.h"
#include "dsp/EssParams.h"

class EssProcessor;

namespace ess::ui {

// Scrolling ~4 s display: input level (filled), output level, gain reduction from the top,
// sibilant regions highlighted, draggable threshold line.
class ScrollingDisplay : public juce::Component, private juce::Timer {
public:
    explicit ScrollingDisplay(EssProcessor&);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    float yForDb(float db) const;
    float dbForY(float y) const;
    EssProcessor& proc;
    static constexpr int kFrames = 800; // 800 x 5 ms = 4 s
    std::array<DisplayFrame, kFrames> hist{};
    int head = 0;
    bool dragThr = false, hoverThr = false;
};

// Band controller: live input spectrum with draggable HP / LP handles (detection band).
class BandController : public juce::Component, private juce::Timer {
public:
    explicit BandController(EssProcessor&);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
private:
    void timerCallback() override;
    float xForFreq(float f) const; float freqForX(float x) const;
    int hit(float x) const;
    EssProcessor& proc;
    peq::ui::SpectrumAnalyzer spec;
    int dragging = -1, hover = -1;
};
} // namespace ess::ui
