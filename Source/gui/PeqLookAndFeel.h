#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../presets/FactoryPresets.h"

namespace peq::ui {
namespace colours {
inline const juce::Colour bg { 0xff121419 }, panel { 0xff1c2029 }, grid { 0xff252a33 }, gridText { 0xff79828e },
    curve { 0xfff2f4f8 }, accent { 0xff4fc3f7 }, analyzerPre { 0x30808a99 }, analyzerPost { 0x404fa8e0 };
juce::Colour band(int index);
inline const juce::Colour reference { 0xffffb44d };   // second signal: reference track, side chain, ride ...
inline const juce::Colour reduction { 0xffff5a4f };   // gain reduction / clipping
}
// Seb Audio design system (docs/DESIGN.md): every graph / display area uses this background.
void drawGraphBackground(juce::Graphics&, juce::Rectangle<float> area, float corner = 6.0f);

// ---------------------------------------------------------------- design 2 building blocks
// Window background: graphite with a soft top light, vignette and a fine grain.
void drawPluginBackground(juce::Graphics&, juce::Rectangle<int> area);
// Header strip: "SEB AUDIO" logo + product name in the plugin's signature colour.
void drawHeader(juce::Graphics&, juce::Rectangle<int> area, const juce::String& product, juce::Colour signature);
// Raised glass panel for control groups.
void drawPanel(juce::Graphics&, juce::Rectangle<float> area, float corner = 8.0f);
// Path with a soft glow (several wide, transparent strokes under a crisp one).
void strokeGlow(juce::Graphics&, const juce::Path&, juce::Colour, float width);
// Vertical LED meter: segmented, dim unlit segments, peak-hold tick; fromTop = gain-reduction style.
void drawLedMeter(juce::Graphics&, juce::Rectangle<float> area, float db, float peakDb, float minDb, bool fromTop = false, juce::Colour lit = colours::accent);
// Small icons (drawn): undo / redo arrows, power, headphones.
enum class Icon { Undo, Redo, Power, Headphones, Gear, Help };
void drawIcon(juce::Graphics&, Icon, juce::Rectangle<float>, juce::Colour);

// Icon button in the design-2 style.
class IconButton : public juce::Button {
public:
    IconButton(const juce::String& name, Icon i) : juce::Button(name), icon(i) {}
    void paintButton(juce::Graphics&, bool over, bool down) override;
    juce::Colour onColour { colours::accent };
private:
    Icon icon;
};

// Bottom status bar background.
void drawStatusBar(juce::Graphics&, juce::Rectangle<int> area);
// Caption label (small spaced caps) used above knobs / groups.
void styleCaption(juce::Label&, const juce::String& text, float size = 11.0f);
// Segmented group: joins the buttons visually (connected edges) and gives them the signature on-colour.
void makeSegmented(std::initializer_list<juce::TextButton*>, juce::Colour on);

// ---------------------------------------------------------------- hover help (all Seb Audio plug-ins)
// Help texts are the components' tooltips. They appear after the mouse rests ~1.5 s on a control, as a small
// bubble beside the pointer (never over the control itself). One switch for all plug-ins, stored in the user's
// settings file ("Seb Audio/Settings"), toggled with the "?" button in the header.
namespace help {
bool enabled();
void setEnabled(bool);
}
class HelpTooltipWindow : public juce::TooltipWindow {
public:
    static constexpr int kDelayMs = 1500;
    explicit HelpTooltipWindow(juce::Component* parent) : juce::TooltipWindow(parent, kDelayMs) {}
    juce::String getTipFor(juce::Component&) override;   // knob tips get the shared "double-click / Shift" line
};

// ---------------------------------------------------------------- uniform knob behaviour (all plug-ins)
// The house rules (docs/DESIGN.md): double-click = type a value, Alt+click = default; added here:
// Shift+drag = fine adjustment, mouse wheel on. Use attachKnob() instead of a plain SliderAttachment;
// polishKnob() for sliders attached another way (defaultValue is used when there is no parameter).
// Alt+click = default works through the slider's reset value; a slider with a value box must then type on double-click
// itself (the plug-ins' Knob classes and ValueSlider do). A plain juce::Slider with a value box keeps the reset off
// (double-click types a value there via a mouse listener), so Alt+click cannot work on it: use ValueSlider.
void polishKnob(juce::Slider&, const juce::RangedAudioParameter*, double defaultValue = 0.0);
class ValueSlider : public juce::Slider {   // a plain slider for value-box controls: double-click types, Alt+click resets
public:
    using juce::Slider::Slider;
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (getTextBoxPosition() != NoTextBox && isTextBoxEditable()) showTextBox(); else juce::Slider::mouseDoubleClick(e);
    }
};
std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachKnob(juce::AudioProcessorValueTreeState&, const juce::String& paramId, juce::Slider&);

// Right-hand header controls shared by all plugins: Help · Undo · Redo · A · B · COPY · Bypass (last).
// They also own the editor's hover-help window (created when the controls are added to the editor).
// A/B keeps two parameter snapshots; the active slot is stored in uiState "abSlot".
class HeaderControls : public juce::Component, private juce::Timer, private juce::KeyListener {
public:
    HeaderControls(juce::AudioProcessorValueTreeState&, juce::UndoManager&, juce::ValueTree uiState, const juce::String& bypassId, juce::Colour signature, bool withAB = true);
    ~HeaderControls() override;
    void resized() override;
    int preferredWidth() const { return (withAB ? 252 : 116) + 36 + (bank ? 186 : 0); }
    // factory preset menu left of Undo (categories "Vocal: ..." become sub-menus)
    void setPresets(sa::PresetBank& b, juce::AudioProcessor& p);
    std::function<void()> onStateReplaced;   // called after an A/B switch
private:
    void timerCallback() override;
    void parentHierarchyChanged() override;
    bool keyPressed(const juce::KeyPress&, juce::Component*) override;   // Cmd+Z / Cmd+Shift+Z in every editor
    juce::Component::SafePointer<juce::Component> keyHost;
    void switchAB(int to);
    juce::AudioProcessorValueTreeState& st; juce::UndoManager& um; juce::ValueTree ui; bool withAB;
    IconButton undoB { "Undo", Icon::Undo }, redoB { "Redo", Icon::Redo }, bypassB { "Bypass", Icon::Power }, helpB { "Help", Icon::Help };
    std::unique_ptr<HelpTooltipWindow> tips;
    juce::TextButton aB { "A" }, bB { "B" }, copyB { "COPY" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAtt;
    juce::ValueTree slots[2]; int active = 0;
    sa::PresetBank* bank = nullptr; juce::AudioProcessor* owner = nullptr;
    juce::ComboBox presetBox;
    void refreshPresetBox();
};

class PeqLookAndFeel : public juce::LookAndFeel_V4 {
public:
    PeqLookAndFeel();
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawComboBox(juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getTextButtonFont(juce::TextButton&, int h) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    juce::Font getLabelFont(juce::Label&) override;
    juce::Rectangle<int> getTooltipBounds(const juce::String&, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
    void drawTooltip(juce::Graphics&, const juce::String&, int w, int h) override;
    // hero knobs: slider.getProperties().set("hero", true); optional "minText" / "maxText" end labels
    juce::Colour signature { colours::accent };
};
} // namespace peq::ui
