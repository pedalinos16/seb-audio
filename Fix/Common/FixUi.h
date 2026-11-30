#pragma once
// Shared GUI pieces of the Fix suite (plug-ins only; needs JUCE and the design-2 look and feel).
#include <juce_gui_basics/juce_gui_basics.h>
#include "gui/PeqLookAndFeel.h"

namespace fix::ui {
inline const juce::Colour kSignature { 0xffffc061 };   // Fix suite: warm amber
// Rotary knob: double-click to type a value; Alt-click resets (set via setDoubleClickReturnValue).
class Knob : public juce::Slider {
public:
    explicit Knob(bool hero = false) : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow) {
        setTextBoxStyle(juce::Slider::TextBoxBelow, false, 86, hero ? 18 : 15);
        setColour(juce::Slider::textBoxTextColourId, peq::ui::colours::curve);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        getProperties().set("hero", hero);
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { showTextBox(); }
};
// atomically keep the maximum (audio thread) / take it (GUI)
inline void storeMax(std::atomic<float>& a, float v) noexcept { float p = a.load(std::memory_order_relaxed); while (v > p && !a.compare_exchange_weak(p, v)) {} }
} // namespace fix::ui
