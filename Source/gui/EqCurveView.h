#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "BandPanel.h"
#include "SpectrumAnalyzer.h"
#include "../dsp/AnalogPrototype.h"
#include "../Parameters.h"

class PeqProcessor;

namespace peq::ui {
class EqCurveView : public juce::Component, private juce::Timer {
public:
    explicit EqCurveView(PeqProcessor&);
    ~EqCurveView() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void setDbRange(float r) { dbRange = r; repaint(); }
    void selectBand(int b) { selected = b; placePanel(); repaint(); }   // also used by tests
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
    float yForDb(float db) const; float dbForY(float y) const;
    BandParams bandParams(int b) const;
    bool isVisibleBand(int b) const;
    bool isUsed(int b) const; void setUsed(int b, bool u);
    juce::Point<float> nodePos(int b) const;
    int hitNode(juce::Point<float>) const;
    void setParam(int b, const char* what, float value);
    void beginGesture(int b); void endGesture(int b);
    void showMenu(int b);
    void placePanel();
    void rebuildCurves();
    int createBand(juce::Point<float> at);
    int hitCurve(juce::Point<float>) const;

    PeqProcessor& proc;
    juce::AudioProcessorValueTreeState& state;
    SpectrumAnalyzer pre, post;
    BandPanel panel;
    std::array<params::BandRefs, 24> refs;
    int curveHover = -1;           // band whose curve is under the mouse
    bool pendingCreate = false;    // mouse down on empty area; a drag creates a band
    bool tempSolo = false;         // Alt+Shift held on a node: solo until mouse up
    juce::Point<float> downPos;
    float dbRange = 12.0f;
    int selected = -1, hovered = -1, dragging = -1;
    juce::Point<float> dragStart; float dragF0 = 0, dragG0 = 0;
    std::array<std::vector<float>, 24> bandDb, dynCurve; std::vector<float> totalDb;
    std::array<float, 24> dynOff{};
    SpectrumAnalyzer scSpec;
    std::array<BandParams, 24> lastParams{}; std::array<bool, 24> lastVis{};
    bool curvesDirty = true;
    juce::Rectangle<float> plot;
};
} // namespace peq::ui
