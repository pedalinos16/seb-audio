#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "../BandsParameters.h"
#include "gui/SpectrumAnalyzer.h"

class BandsProcessor;

namespace bands::ui {
// Interactive multiband display: analyzer (pre/post, freeze), band regions with edges, threshold lines, live gain curves.
class BandsGraph : public juce::Component, private juce::Timer {
public:
    explicit BandsGraph(BandsProcessor&);
    ~BandsGraph() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    std::function<void(int)> onSelect;            // selected band changed (-1 = none)
    int selected() const noexcept;
    void select(int b);
    int analyzerMode() const;                      // 0 off, 1 pre, 2 post, 3 pre+post
    bool frozen = false;

    // mapping (public for tests)
    static constexpr float kFMin = 10.0f, kFMax = 30000.0f, kLevTop = 0.0f, kLevBottom = -90.0f, kGainRange = 30.0f;
    float xForFreq(float f) const; float freqForX(float x) const;
    float yForLevel(float db) const; float levelForY(float y) const;
    float yForGain(float db) const;
    enum class Hit { None, Body, Lo, Hi };
    Hit hitTest(juce::Point<float>, int& band) const;
    juce::Rectangle<float> plotArea() const { return plot; }
private:
    void timerCallback() override;
    float paramValue(int b, const char* what) const;
    void setParam(int b, const char* what, float v);
    void beginGesture(int b, std::initializer_list<const char*> ids);
    void endGestures();
    int createBand(float freq, float thrDb);
    void showMenu(int b);
    float snapFreq(int self, float f, float x) const;
    BandsProcessor& proc;
    params::Refs refs;
    juce::Rectangle<float> plot;
    peq::ui::SpectrumAnalyzer pre, post;
    std::vector<float> drain;
    int hovered = -1; Hit hoverHit = Hit::None;
    int dragBand = -1; Hit dragHit = Hit::None;
    float dragLo = 0, dragHi = 0, dragThr = 0; juce::Point<float> dragStart;
    std::vector<juce::RangedAudioParameter*> gestures;
    std::array<float, kMaxBands> liveGain{}, liveLevel{};
};
} // namespace bands::ui
