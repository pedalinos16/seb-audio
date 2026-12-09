#pragma once
// Main display: guide and dub waveforms overlaid (dB scale), warp lane (shift of the dub in ms, own scale), time ruler (s).
// Before / after: the dub as recorded or as aligned. Click = move the playhead, wheel = zoom, shift+wheel / drag = scroll.
#include "../AlignProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace align::ui {
// everything the view draws (standalone: from the session; ARA: from the selected playback region)
struct ViewData {
    std::shared_ptr<const Peaks> guidePeaks, dubPeaks, alignedPeaks;
    std::shared_ptr<const AlignResult> result;
    std::shared_ptr<const Features> guideFeatures;
    std::shared_ptr<const PitchTrack> guidePitch;
    juce::String guideName, dubName, emptyText;
    bool hasDub = false;
    double length = 0, position = 0;      // seconds on the view's timeline
    std::vector<Anchor> anchors;          // manual sync points of the shown dub
    double maxShiftMs = 250;
    bool canEditAnchors = false;
    int changeCount = 0;
    std::vector<std::pair<double, double>> unrecorded;   // Transfer: passages not played yet (seconds)
};

class AlignView : public juce::Component, private juce::Timer {
public:
    explicit AlignView(AlignProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override {}
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void zoomToFit();
    std::function<ViewData()> source;          // default: the standalone session
    std::function<void(double)> onSeek;        // default: the standalone player
    std::function<void(std::vector<Anchor>)> onAnchorsChanged;   // user edited the sync points (re-align)
    bool showAfter = true;
    juce::Colour signature { 0xffe86bd8 };
    juce::Colour playedColour { 0xff4cc9f0 };   // shift lane: offset actually played
    static constexpr int kScaleW = 70, kRulerH = 20;
private:
    void timerCallback() override;
    double xToTime(float x) const;
    float timeToX(double t) const;
    juce::Rectangle<float> waveArea() const, warpArea() const, pitchArea() const;
    bool pitchLane() const;
    void drawPitchLane(juce::Graphics&, juce::Rectangle<float>);
    ViewData vd;
    void drawWave(juce::Graphics&, juce::Rectangle<float>, const Peaks&, juce::Colour fill, juce::Colour line);
    AlignProcessor& proc;
    double viewStart = 0, viewLen = 10;
    double dragStartView = 0; float dragStartX = 0; bool dragging = false;
    double lastLen = -1; int lastChange = -1; double lastPos = -1;
    // anchor editing
    double warpRange = 50;
    int dragAnchor = -1;
    std::vector<Anchor> editAnchors;
    int anchorAt(juce::Point<float>) const;
    float offsetToY(double ms) const;
    double yToOffset(float y) const;
};
}
