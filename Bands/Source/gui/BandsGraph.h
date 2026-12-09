#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "../BandsParameters.h"
#include "gui/SpectrumAnalyzer.h"

class BandsProcessor;

namespace bands::ui {
// Floating card at the hovered / dragged band (next to its threshold handle): band, mode, range, threshold, ratio,
// range, live gain change, and Solo / Mute / Bypass buttons. Same look and behaviour as PEQ's band card.
class BandCard : public juce::Component {
public:
    BandCard();
    struct Info { int band = -1; juce::String mode, range, values; float liveGain = 0; bool solo = false, mute = false, bypass = false; };
    void show(const Info&);
    int getBand() const { return info.band; }
    void paint(juce::Graphics&) override;
    void resized() override;
    std::function<void(int band, const char* param, bool on)> onToggle;
    static constexpr int kW = 250, kH = 56;
private:
    Info info;
    juce::TextButton soloB { "S" }, muteB { "M" }, bypB { "BYP" };
};

// Interactive multiband display: analyzer (pre/post, freeze), band regions with edges, threshold lines, live gain curves.
class BandsGraph : public juce::Component, public juce::TooltipClient, private juce::Timer {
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
    juce::String getTooltip() override;            // context help: band body / edge / empty area
    void hoverBand(int b) { hovered = b; hoverHit = Hit::Body; updateCard(); }   // tests: show the card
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
    void updateCard();
    BandCard card;
    int cardGrace = 0;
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
