#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "../PressParameters.h"
#include <vector>

class PressProcessor;

namespace press::ui {
// Transfer curve (input dB -> output dB, -60..0) with the live detector dot.
class KneeView : public juce::Component {
public:
    explicit KneeView(PressProcessor& p);
    void paint(juce::Graphics&) override;
private:
    PressProcessor& proc; params::Refs refs;
};

// Scrolling input (filled), output (line) and gain change (from the 0 dB line) display.
class HistoryView : public juce::Component {
public:
    explicit HistoryView(PressProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
    void pull();
private:
    struct P { float in, out, gr; };
    PressProcessor& proc;
    std::vector<P> pts = std::vector<P>(1000, P { -120, -120, 0 });
    int head = 0, lastRead = 0;
};

// Circular side-chain input meter.
class ScMeter : public juce::Component {
public:
    explicit ScMeter(PressProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
    float level = -90;
private:
    PressProcessor& proc;
};

// Side-chain EQ editor (PEQ interaction model): double-click = add band, drag = freq / gain, wheel = Q,
// double-click a node = off, right-click = type / slope / placement / delete, Shift = fine.
class ScEqView : public juce::Component {
public:
    explicit ScEqView(PressProcessor& p);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    static double responseDb(const ScBand& b, double f);
private:
    float xFor(double f) const; double fFor(float x) const; float yFor(double db) const; double dbFor(float y) const;
    juce::Point<float> nodePos(const ScBand& b) const;
    int hit(juce::Point<float>) const;
    void setP(int b, const char* what, float v);
    float getP(int b, const char* what) const;
    void menu(int b);
    PressProcessor& proc; params::Refs refs;
    int drag = -1; juce::Point<float> start; float f0 = 0, g0 = 0;
    std::vector<juce::RangedAudioParameter*> gestures;
};
} // namespace press::ui
