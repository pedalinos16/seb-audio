#include "SessionViews.h"
#include "RevealAxis.h"
#include "gui/PeqLookAndFeel.h"
#include "maskcore/RevealFormat.h"

namespace reveal::ui {
using namespace peq::ui;
static const juce::Colour kSignature { 0xffff8ad8 };

juce::Colour trackColour(const maskcore::SessionFrame& f, int i) {
    const uint32_t c = f.colours[i];
    if (c != 0 && (c & 0x00ffffffu) != 0) return juce::Colour(c).withAlpha(1.0f);
    return colours::band(i);
}

// ---- matrix --------------------------------------------------------------------------------------------------------------
juce::Rectangle<float> MatrixView::grid(int n) const {
    auto r = getLocalBounds().toFloat().reduced(6);
    r.removeFromTop(16); r.removeFromBottom(20); r.removeFromLeft(70); r.removeFromRight(10);
    const float cell = std::max(4.0f, std::min(r.getWidth(), r.getHeight()) / float(std::max(1, n)));
    return { r.getX(), r.getY(), cell * n, cell * n };
}

void MatrixView::paint(juce::Graphics& g) {
    drawGraphBackground(g, getLocalBounds().toFloat(), 8.0f);
    g.setFont(juce::FontOptions(10.0f)); g.setColour(colours::gridText);
    g.drawText("who masks whom: loudness taken (%)", getLocalBounds().reduced(8, 4).removeFromTop(12), juce::Justification::centredLeft, true);
    if (!have || frame.nTracks < 2) {
        g.drawText("needs 2+ instances in this group", getLocalBounds(), juce::Justification::centred);
        return;
    }
    const int n = frame.nTracks; const auto gr = grid(n); const float cell = gr.getWidth() / n;
    constexpr int N = maskcore::SessionFrame::kN;
    for (int a = 0; a < n; ++a)
        for (int b = 0; b < n; ++b) {
            auto c = juce::Rectangle<float>(gr.getX() + b * cell, gr.getY() + a * cell, cell, cell).reduced(1.0f);
            if (a == b) { g.setColour(colours::grid); g.fillRect(c); continue; }
            const float v = frame.matrix[a * N + b];
            g.setColour(lossColour(24.0f * v / 40.0f, 0.25f + 0.75f * juce::jlimit(0.0f, 1.0f, v / 20.0f))); g.fillRect(c);
            const bool sel = b == frame.target && (frame.masker == a || frame.masker < 0);
            if (sel) { g.setColour(colours::curve.withAlpha(0.8f)); g.drawRect(c, 1.0f); }
            if (cell >= 22) { g.setColour(colours::curve.withAlpha(0.85f)); g.drawText(juce::String(int(std::lround(v))), c, juce::Justification::centred); }
        }
    // labels: rows = maskers (left), columns = masked tracks (numbers on top; names listed left)
    for (int i = 0; i < n; ++i) {
        g.setColour(trackColour(frame, i));
        g.drawText(juce::String(i + 1) + " " + juce::String(frame.names[i]), int(gr.getX()) - 70, int(gr.getY() + i * cell), 66, int(cell), juce::Justification::centredRight, true);
        g.drawText(juce::String(i + 1), int(gr.getX() + i * cell), int(gr.getBottom()) + 2, int(cell), 12, juce::Justification::centred);
    }
    g.setColour(colours::gridText);
    g.drawText("row takes from column", int(gr.getX()) - 70, int(gr.getBottom()) + 14, 220, 10, juce::Justification::centredLeft);
}

void MatrixView::mouseDown(const juce::MouseEvent& e) {
    if (!have || frame.nTracks < 2 || !onSelect) return;
    const auto gr = grid(frame.nTracks); const float cell = gr.getWidth() / frame.nTracks;
    if (!gr.contains(e.position)) return;
    const int b = int((e.position.x - gr.getX()) / cell), a = int((e.position.y - gr.getY()) / cell);
    if (a != b) onSelect(a, b);
}

// ---- conflict list ---------------------------------------------------------------------------------------------------------
juce::String ConflictList::suggestion(const maskcore::Conflict& c, const maskcore::SessionFrame& f) {
    const juce::String mutual = c.mutual ? "They mask each other (" + juce::String(f.names[c.target]) + " also takes "
                                           + juce::String(fmt::percent(c.mutualContribution)) + " of " + juce::String(f.names[c.masker])
                                           + "); lowering one of them is enough. " : juce::String();
    return mutual + "Suggestion: lower " + juce::String(f.names[c.masker]) + " at " + juce::String(fmt::hz(c.f1)) + " - " + juce::String(fmt::hz(c.f2))
         + " by about " + juce::String(fmt::db(c.cutDb, 0)) + (c.cutAtLimit ? " or more" : "") + ", only while " + juce::String(f.names[c.target])
         + " is masked: " + juce::String(f.names[c.target]) + " gets about " + juce::String(fmt::percent(c.recoverPercent)) + " louder in the mix";
}

juce::String ConflictList::sideChainStatus(const maskcore::Conflict& c, const maskcore::SessionFrame& f, int& state) {
    const juce::String m(f.names[c.masker]), t(f.names[c.target]);
    const int sc = f.scOf[c.masker];
    if (sc == c.target) { state = 0; return "Side chain OK: the Reveal on " + m + " hears " + t + "."; }
    if (sc == maskcore::kScNone) { state = 1; return "Route " + t + " into the side chain of the Reveal on " + m + "."; }
    if (sc == maskcore::kScSilent) { state = 1; return "Side chain of the Reveal on " + m + " is silent: route " + t + " into it."; }
    if (sc >= 0 && sc < f.nTracks) { state = 1; return "The Reveal on " + m + " hears " + juce::String(f.names[sc]) + ", not " + t + ": fix the side chain."; }
    state = 2; return "Side chain of the Reveal on " + m + ": not identified yet (keep playing).";
}

juce::String ConflictList::buttonText(const maskcore::Conflict& c, const maskcore::SessionFrame& f) {
    auto n = juce::String(f.names[c.masker]).toUpperCase();
    if (n.length() > 9) n = n.substring(0, 8) + ".";
    return "LOWER " + n;
}

juce::String ConflictList::stateText(const maskcore::bus::UnmaskState& u, const juce::String& m) {
    using F = maskcore::bus::UnmaskState;
    juce::String now;
    if (u.flags & F::kBypassed) now = "bypassed";
    else if (u.flags & F::kNoSideChain) now = "no side chain, changes nothing";
    else if (!(u.flags & F::kActive)) now = "changes nothing right now";
    else now = std::abs(u.nowDb) < 0.1f ? "0 dB right now" : juce::String(fmt::db(u.nowDb, 1)) + " right now";
    const juce::String origin = (u.flags & F::kBySuggestion) ? ((u.flags & F::kChangedByHand) ? " (set by LOWER, adjusted by hand)" : " (set by LOWER)")
                                                             : juce::String();
    return "Reveal on " + m + origin + ": " + now + "  |  " + (int(u.mode) == 1 ? "lift " : "cut ") + juce::String(fmt::hz(u.freqLo)) + " - "
         + juce::String(fmt::hz(u.freqHi)) + ", max " + juce::String(fmt::db(u.maxCut, 0)) + ", amount " + juce::String(fmt::percent(u.amount));
}

juce::Rectangle<int> ConflictList::applyRect(int row) const {
    return { getWidth() - 116, 24 + row * kRowH + 8, 106, 22 };
}

void ConflictList::paint(juce::Graphics& g) {
    drawGraphBackground(g, getLocalBounds().toFloat(), 8.0f);
    g.setFont(juce::FontOptions(10.0f)); g.setColour(colours::gridText);
    g.drawText("conflicts (long-term) - LOWER sets the Reveal on the masking track (shown in each row, UNDO LOWER takes it back)",
               getLocalBounds().reduced(8, 4).removeFromTop(12), juce::Justification::centredLeft, true);
    if (!have || frame.nConflicts == 0) {
        g.drawText(have ? "no conflicts: no track takes much loudness from a track that is at least as important" : "waiting for data (play the song)",
                   getLocalBounds(), juce::Justification::centred);
        return;
    }
    const int statusH = status.isEmpty() ? 0 : 30;
    for (int k = 0; k < frame.nConflicts && 24 + (k + 1) * kRowH <= getHeight() - statusH; ++k) {
        const auto& c = frame.conflicts[k];
        auto row = juce::Rectangle<int>(8, 24 + k * kRowH, getWidth() - 16, kRowH - 4);
        const juce::Colour vc = c.verdict == maskcore::Verdict::Strong ? juce::Colour(0xffff6b6b)
                              : c.verdict == maskcore::Verdict::Audible ? juce::Colour(0xffffb347) : colours::gridText;
        g.setColour(vc); g.fillRect(row.removeFromLeft(4).reduced(0, 3));
        row.removeFromLeft(6); row.removeFromRight(120);
        // line 1: verdict, who masks whom; line 2: numbers
        auto l1 = row.removeFromTop(16);
        g.setFont(juce::FontOptions(11.5f));
        const juce::String verdict = c.verdict == maskcore::Verdict::Strong ? "STRONG" : c.verdict == maskcore::Verdict::Audible ? "AUDIBLE" : "SLIGHT";
        g.setColour(vc); g.drawText(verdict, l1.removeFromLeft(62), juce::Justification::centredLeft);
        g.setColour(colours::curve.withAlpha(0.92f));
        g.drawText(juce::String(frame.names[c.masker]) + " masks " + juce::String(frame.names[c.target]), l1, juce::Justification::centredLeft, true);
        g.setColour(colours::gridText.brighter(0.3f)); g.setFont(juce::FontOptions(10.5f));
        g.drawText(juce::String(frame.names[c.masker]) + " takes " + juce::String(fmt::percent(c.contribution)) + " of " + juce::String(frame.names[c.target])
                   + "'s loudness, " + juce::String(fmt::percent(100.0 * c.timeShare)) + " of the time (whole mix: " + juce::String(fmt::percent(c.lossPercent))
                   + " lost)", row.removeFromTop(14), juce::Justification::centredLeft, true);
        // line 2: suggestion (only worth trying when audible or strong - always check by ear)
        g.setColour(c.recommended ? juce::Colour(0xffffe066) : colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.0f));
        g.drawFittedText(c.recommended ? suggestion(c, frame) : juce::String("Slight: usually nothing to do."), row.removeFromTop(44), juce::Justification::topLeft, 3, 1.0f);
        // line 3: side chain of the masker's Reveal
        int st = 2; const auto sct = sideChainStatus(c, frame, st);
        g.setColour(st == 0 ? juce::Colour(0xff8be37a) : st == 1 ? juce::Colour(0xffffb347) : colours::gridText);
        g.setFont(juce::FontOptions(10.5f));
        g.drawText(sct, row.removeFromTop(14), juce::Justification::centredLeft, true);
        // line 4: what the masker's Reveal does right now (live), and whether LOWER set it
        maskcore::bus::UnmaskState u; const bool haveState = stateOf && stateOf(frame.slots[c.masker], frame.owners[c.masker], u);
        const bool bySuggestion = haveState && (u.flags & maskcore::bus::UnmaskState::kBySuggestion);
        g.setColour(bySuggestion ? kSignature.brighter(0.3f) : colours::gridText.brighter(0.15f)); g.setFont(juce::FontOptions(10.5f));
        g.drawText(haveState ? stateText(u, juce::String(frame.names[c.masker])) : juce::String("Reveal on ") + juce::String(frame.names[c.masker]) + ": state not known yet",
                   row.removeFromTop(14), juce::Justification::centredLeft, true);
        // button: LOWER, or UNDO LOWER once LOWER has set that Reveal
        const auto ar = applyRect(k);
        g.setColour(bySuggestion ? juce::Colour(0xffff6b6b).withAlpha(0.35f) : c.recommended ? kSignature.withAlpha(0.35f) : colours::panel.brighter(0.2f));
        g.fillRoundedRectangle(ar.toFloat(), 4);
        g.setColour(colours::curve); g.setFont(juce::FontOptions(10.5f));
        g.drawText(bySuggestion ? juce::String("UNDO LOWER") : buttonText(c, frame), ar, juce::Justification::centred);
        if (bySuggestion) { g.setColour(colours::gridText.brighter(0.3f)); g.setFont(juce::FontOptions(9.5f)); g.drawText("back to before", ar.translated(0, 22), juce::Justification::centred); }
        else if (c.recommended) { g.setColour(kSignature); g.setFont(juce::FontOptions(9.5f)); g.drawText("recommended", ar.translated(0, 22), juce::Justification::centred); }
    }
    if (status.isNotEmpty()) {
        g.setColour(juce::Colour(0xff8be37a)); g.setFont(juce::FontOptions(11.0f));
        g.drawFittedText(status, getLocalBounds().reduced(8, 2).removeFromBottom(28), juce::Justification::centredLeft, 2, 1.0f);
    }
}

void ConflictList::mouseDown(const juce::MouseEvent& e) {
    if (!have || !onApply) return;
    for (int k = 0; k < frame.nConflicts; ++k)
        if (applyRect(k).contains(e.getPosition())) {
            const auto& c = frame.conflicts[k];
            maskcore::bus::UnmaskState u;
            const bool undo = stateOf && stateOf(frame.slots[c.masker], frame.owners[c.masker], u) && (u.flags & maskcore::bus::UnmaskState::kBySuggestion);
            if (undo) { if (onUndo) onUndo(c, frame); } else onApply(c, frame);
            return;
        }
}
} // namespace reveal::ui
