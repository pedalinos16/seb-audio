#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "BandPanel.h"
#include "SpectrumAnalyzer.h"
#include "../dsp/AnalogPrototype.h"
#include "../Parameters.h"

class PeqProcessor;

namespace peq::ui {
// Floating card next to a band dot (hovered / dragged band): band, type, values, Solo and On buttons.
class NodeCard : public juce::Component {
public:
    NodeCard();
    void show(int band, const BandParams&, float dynOffDb, bool soloed);
    int getBand() const { return band; }
    void paint(juce::Graphics&) override;
    void resized() override;
    std::function<void(int band, bool solo)> onSolo;
    std::function<void(int band, bool on)> onEnable;
    static constexpr int kW = 214, kH = 54;
private:
    int band = -1; BandParams p; float dyn = 0;
    juce::TextButton soloB { "S" }, onB { "ON" };
};

class EqCurveView : public juce::Component, public juce::TooltipClient, private juce::Timer {
public:
    explicit EqCurveView(PeqProcessor&);
    ~EqCurveView() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void setDbRange(float r) { dbRange = r; repaint(); }
    void selectBand(int b) { selected = b; placePanel(); repaint(); }   // also used by tests
    void hoverBand(int b) { hovered = b; updateCard(); repaint(); }     // tests: show the floating card
    // Mixing Assist: proposed bands drawn as dashed "ghosts" (numbered 1..n); highlight = index or -1
    struct Ghost { BandParams p; int label = 1; };
    void setGhosts(std::vector<Ghost> g) { ghosts = std::move(g); ghostCurves.clear(); repaint(); }
    void setGhostHighlight(int i) { if (i != ghostHi) { ghostHi = i; repaint(); } }
    // adds a band with these settings on the first free slot; returns the band index or -1 (all 24 used)
    int addBand(const BandParams&);
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getTooltip() override;   // context help: node / curve / empty area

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
    void updateCard();
    void rebuildCurves();
    int createBand(juce::Point<float> at);
    int hitCurve(juce::Point<float>) const;

    PeqProcessor& proc;
    juce::AudioProcessorValueTreeState& state;
    SpectrumAnalyzer pre, post;
    BandPanel panel;
    NodeCard card;
    int cardGrace = 0;             // timer ticks the card stays after the mouse left its band (to reach the buttons)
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
    std::vector<Ghost> ghosts; std::vector<std::vector<float>> ghostCurves; int ghostHi = -1;
};
} // namespace peq::ui
