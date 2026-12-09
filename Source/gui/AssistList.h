#pragma once
// Scrollable proposal list of the Mixing Assist panels (AssistPanel: Equal; DynAssistPanel: Press, Ceiling, Bands).
// Reasons get up to three lines while every proposal fits; otherwise one line each and a vertical scroll bar
// (mouse wheel or drag). No proposal is ever hidden; the full reason is also in each row's help bubble.
#include <juce_gui_basics/juce_gui_basics.h>

namespace peq::ui {

class AssistList : public juce::Viewport {
public:
    static constexpr int kGap = 4, kScrollBar = 8;
    AssistList() {
        setViewedComponent(&content, false);
        setScrollBarsShown(true, false);           // vertical bar only when the rows do not fit
        setScrollBarThickness(kScrollBar);
        getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, juce::Colour(0xffe8e2a0).withAlpha(0.45f));
    }
    void addRow(juce::Component& row) { content.addAndMakeVisible(row); }

    // heightOf(row) returns the row's height for its current number of reason lines (set via row.setReasonLines).
    template <class Row, class HeightFn>
    void layout(juce::OwnedArray<Row>& rows, HeightFn heightOf) {
        const int viewH = getHeight();
        int total = 0;
        for (int lines : { 3, 2, 1 }) {
            total = 0;
            for (auto* r : rows) { r->setReasonLines(lines); total += heightOf(*r) + kGap; }
            if (total - kGap <= viewH) break;
        }
        const bool scrolls = total - kGap > viewH;
        const int w = juce::jmax(0, getWidth() - (scrolls ? kScrollBar + 2 : 0));
        int y = 0;
        for (auto* r : rows) {
            const int h = heightOf(*r);
            r->setBounds(0, y, w, h); r->setVisible(true);
            y += h + kGap;
        }
        content.setSize(w, juce::jmax(0, y - kGap));
    }
    bool scrolls() const { return content.getHeight() > getHeight(); }

private:
    juce::Component content;
};
} // namespace peq::ui
