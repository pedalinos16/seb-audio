#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "RevealAxis.h"
#include "maskcore/AnalysisWorker.h"

class RevealProcessor;

namespace reveal::ui {
// Main view: excitation patterns of target and masker on an ERB / Bark / log-Hz axis, the target's masked threshold,
// masked regions and the per-band loudness loss (own lane and scale).
class RevealGraph : public juce::Component {
public:
    explicit RevealGraph(RevealProcessor&);
    // GUI thread; dt = frame spacing (s); targetActive: the target plays (the loss average only moves while it does)
    void setFrame(const maskcore::DisplayFrame&, double dt = 0.0025, bool targetActive = true);
    void decay();                                    // no new data: let the curves fall
    void paint(juce::Graphics&) override;
    void resized() override;
    Axis axis() const;
    juce::String targetName, maskerName;
    bool hasData = false;
    // session view: excitation patterns of all other tracks as thin lines in their colours
    void setOverlay(const maskcore::MultiFrame& m, int target, const std::vector<juce::Colour>& cols);
    void clearOverlay() { nOver = 0; }
private:
    float xFor(double f) const;
    RevealProcessor& proc;
    juce::Rectangle<float> exc, loss;
    std::array<float, maskcore::kFrameChannels> tDb{}, mDb{}, thDb{}, mgDb{}, lDb{}, avgL{}, peakL{};
    int nch = 0;
    int nOver = 0; std::array<std::array<float, maskcore::kFrameChannels>, maskcore::kMaxTracks + 1> over{};
    std::array<juce::Colour, maskcore::kMaxTracks + 1> overCol{};
    static constexpr float kMinDb = -10.0f, kMaxDb = 100.0f, kLossMax = 30.0f;
    static constexpr double kAvgSec = 2.0, kPeakFallDbPerSec = 4.0;
};

// Masking heatmap: time x frequency, colour = loudness loss of the target (dB), with its own colour scale.
class RevealHeatmap : public juce::Component {
public:
    explicit RevealHeatmap(RevealProcessor&);
    void addColumn(const maskcore::DisplayFrame&);
    void setDecimation(int every) { if (every != decim) { decim = every; img.clear(img.getBounds()); } }   // frames per column
    void paint(juce::Graphics&) override;
    void resized() override;
    static constexpr int kCols = 1200;              // columns: one per 2 frames of 2.5 ms (6 s) or per 10-ms frame (12 s)
    double seconds() const { return decim == 2 ? 6.0 : 12.0; }
private:
    RevealProcessor& proc;
    juce::Image img { juce::Image::ARGB, kCols, maskcore::kFrameChannels, true };
    int writeCol = 0, nch = 0, sub = 0, decim = 2;
    juce::Rectangle<float> map, bar;
};
} // namespace reveal::ui

namespace reveal::ui {
// Live gain change of the unmasking processor per ERB channel, on its own labelled dB scale.
class GainView : public juce::Component {
public:
    explicit GainView(RevealProcessor&);
    void update();   // GUI timer: read the processor meters
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    RevealProcessor& proc;
    std::array<float, maskcore::kFrameChannels> g{};
    juce::Rectangle<float> plot;
    static constexpr float kMin = -24.0f, kMax = 12.0f;
};
} // namespace reveal::ui
