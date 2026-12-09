#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "maskcore/SessionAnalysis.h"
#include <functional>

class RevealProcessor;

namespace reveal::ui {
juce::Colour trackColour(const maskcore::SessionFrame&, int i);

// Pairwise masking matrix: row = masker, column = masked track; value = % of the column track's loudness that comes
// back when the row track is removed from the mix (long-term, while the column track plays). Click a cell to select.
class MatrixView : public juce::Component {
public:
    // refreshed at most once a second: long-term values, a calm picture
    void setFrame(const maskcore::SessionFrame& f) {
        const auto now = juce::Time::getMillisecondCounter();
        if (have && now - lastMs < 1000 && f.nTracks == frame.nTracks) return;
        frame = f; have = true; lastMs = now; repaint();
    }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    std::function<void(int masker, int target)> onSelect;
private:
    juce::Rectangle<float> grid(int n) const;
    maskcore::SessionFrame frame; bool have = false; juce::uint32 lastMs = 0;
};

// Top masking conflicts with a verdict, a rule-based suggestion, the side-chain status of the masker's Reveal and a
// one-click button that sets the matching side-chain unmasking on the masker's Reveal instance.
class ConflictList : public juce::Component {
public:
    void setFrame(const maskcore::SessionFrame& f) {   // refreshed at most once a second (stable order and values)
        const auto now = juce::Time::getMillisecondCounter();
        if (have && now - lastMs < 1000 && f.nTracks == frame.nTracks) return;
        frame = f; have = true; lastMs = now; repaint();
    }
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    std::function<void(const maskcore::Conflict&, const maskcore::SessionFrame&)> onApply, onUndo;
    // live state of a track's Unmask processor (slot, owner) - shown in the row, decides LOWER / UNDO LOWER
    std::function<bool(int, uint64_t, maskcore::bus::UnmaskState&)> stateOf;
    static juce::String stateText(const maskcore::bus::UnmaskState&, const juce::String& masker);
    juce::String status;   // feedback after APPLY
    static juce::String suggestion(const maskcore::Conflict&, const maskcore::SessionFrame&);
    static juce::String sideChainStatus(const maskcore::Conflict&, const maskcore::SessionFrame&, int& state);   // 0 ok, 1 warn, 2 unknown
    static juce::String buttonText(const maskcore::Conflict&, const maskcore::SessionFrame&);
    static constexpr int kRowH = 110;
private:
    juce::Rectangle<int> applyRect(int row) const;
    maskcore::SessionFrame frame; bool have = false; juce::uint32 lastMs = 0;
};
} // namespace reveal::ui
