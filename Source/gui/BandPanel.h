#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PeqLookAndFeel.h"

namespace peq::ui {

// Small button that draws the response shape of a filter type.
class TypeIconButton : public juce::Button {
public:
    explicit TypeIconButton(int type);
    void paintButton(juce::Graphics&, bool over, bool down) override;
    juce::Colour accent { juce::Colours::white };
private:
    int type;
};

// Band editor docked at the bottom of the graph (shown for the selected band).
class BandPanel : public juce::Component, private juce::AudioProcessorValueTreeState::Listener {
public:
    explicit BandPanel(juce::AudioProcessorValueTreeState&);
    ~BandPanel() override;
    void setBand(int band); // -1 = hide
    int getBand() const { return band; }
    void paint(juce::Graphics&) override;
    void resized() override;
    int preferredHeight() const;
    std::function<void()> onLayoutChange;
    std::function<void(int)> onSolo;     // band index or -1
    std::function<int()> getSolo;
    void refreshSolo();

private:
    void parameterChanged(const juce::String&, float) override;
    void refreshTypeButtons();
    void setParam(const char* what, float v);
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using CA = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    juce::AudioProcessorValueTreeState& state;
    int band = -1;
    ValueSlider freq, gain, q;   // double-click types a value, Alt+click resets
    juce::Label freqL, gainL, qL, title;
    juce::ComboBox slope, place;
    juce::TextButton on { "ON" }, soloB { "S" };
    juce::OwnedArray<TypeIconButton> typeButtons;
    std::unique_ptr<SA> fa, ga, qa;
    std::unique_ptr<CA> sa, pa;
    std::unique_ptr<BA> oa;
    // dynamics
    juce::TextButton dyn { "DYNAMIC" }, autoThr { "AUTO" }, sc { "SIDECHAIN" };
    ValueSlider range, thr, atk, rel, knee;
    juce::Label rangeL, thrL, atkL, relL, kneeL;
    std::unique_ptr<SA> rangeA, thrA, atkA, relA, kneeA;
    std::unique_ptr<BA> dynA, autoA, scA;
    bool dynOpen = false;
};
} // namespace peq::ui
