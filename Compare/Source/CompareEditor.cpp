#include "CompareEditor.h"

using namespace peq::ui;
using namespace compare;
namespace cpp = compare::params;

// Seb Audio palette: original = accent (light blue), reference = colours::reference (orange)
static const juce::Colour kCyan = peq::ui::colours::accent, kBlue = peq::ui::colours::accent.darker(0.9f);

namespace compare::ui {
// ================================================================ wave transport
int WaveTransport::sel() const { return int(proc.apvts.getRawParameterValue(cpp::kSelected)->load()); }
float WaveTransport::xFor(int64_t s) const { const auto* t = proc.track(sel()); const auto p = plot(); return t && t->length() > 0 ? p.getX() + p.getWidth() * float(double(s) / double(t->length())) : p.getX(); }
int64_t WaveTransport::posFor(float x) const { const auto* t = proc.track(sel()); const auto p = plot(); return t ? int64_t(juce::jlimit(0.0, 1.0, double((x - p.getX()) / p.getWidth())) * double(t->length())) : 0; }

void WaveTransport::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat(); const auto p = plot();
    drawGraphBackground(g, r);
    const int s = sel(); const auto* t = proc.track(s);
    if (s == kSendSlot) { g.setColour(colours::gridText); g.setFont(juce::FontOptions(15.0f, juce::Font::bold)); g.drawText(proc.sendConnected.load() ? "SEND INPUT" : "SEND INPUT (route audio to the side-chain input)", p.toNearestInt(), juce::Justification::centred); return; }
    if (!t) {
        g.setColour(dragOver ? kCyan : colours::gridText);
        const auto box = p.withSizeKeepingCentre(220, 56);
        g.drawRoundedRectangle(box, 4, 1.2f); g.setFont(juce::FontOptions(17.0f, juce::Font::bold));
        g.drawText(proc.isLoading() ? "LOADING..." : "DROP FILES HERE", box.withTrimmedBottom(20).toNearestInt(), juce::Justification::centred);
        g.setFont(juce::FontOptions(11.0f)); g.drawText("or click to add", box.withTrimmedTop(32).toNearestInt(), juce::Justification::centred);
        return;
    }
    const auto& si = proc.slotInfo[size_t(s)];
    // loops (behind the waveform)
    for (int i = 0; i < int(si.loops.size()); ++i) {
        const float x0 = xFor(si.loops[size_t(i)].start), x1 = xFor(si.loops[size_t(i)].end);
        const bool act = i == si.activeLoop;
        g.setColour((act ? kCyan : kBlue).withAlpha(act ? 0.25f : 0.12f)); g.fillRect(juce::Rectangle<float>(x0, p.getY(), x1 - x0, p.getHeight()));
        g.setColour(juce::Colours::white.withAlpha(0.8f)); g.drawVerticalLine(int(x0), p.getY(), p.getBottom()); g.drawVerticalLine(int(x1), p.getY(), p.getBottom());
        g.setColour(juce::Colours::white); g.fillRect(x1 - 12, p.getY(), 12.0f, 12.0f); g.setColour(colours::bg);
        g.drawLine(x1 - 10, p.getY() + 2, x1 - 2, p.getY() + 10, 1.5f); g.drawLine(x1 - 2, p.getY() + 2, x1 - 10, p.getY() + 10, 1.5f);
    }
    // waveform overview
    const int nb = int(t->overview.size());
    for (int x = 0; x < int(p.getWidth()); ++x) {
        const int b0 = x * nb / int(p.getWidth()), b1 = std::max(b0 + 1, (x + 1) * nb / int(p.getWidth()));
        float m = 0; for (int b = b0; b < b1 && b < nb; ++b) m = std::max(m, t->overview[size_t(b)]);
        const int64_t samplePos = int64_t(double(b0) / nb * double(t->length()));
        bool inActive = si.activeLoop >= 0 && samplePos >= si.loops[size_t(si.activeLoop)].start && samplePos < si.loops[size_t(si.activeLoop)].end;
        g.setColour(inActive ? kCyan : kBlue);
        const float h = m * p.getHeight() * 0.5f;
        g.drawVerticalLine(int(p.getX()) + x, p.getCentreY() - h, p.getCentreY() + h);
    }
    if (dragOver) { g.setColour(kCyan.withAlpha(0.15f)); g.fillRect(p); }
    if (drag == Drag::NewLoop) { const float a = xFor(std::min(dragFrom, dragTo)), b = xFor(std::max(dragFrom, dragTo)); g.setColour(kCyan.withAlpha(0.3f)); g.fillRect(a, p.getY(), b - a, p.getHeight()); }
    // playhead
    const float xp = xFor(proc.engine.refPos.load());
    g.setColour(juce::Colours::white.withAlpha(0.7f)); { juce::Path d; juce::Path l; l.startNewSubPath(xp, p.getY()); l.lineTo(xp, p.getBottom()); const float dash[] = { 3, 3 }; juce::PathStrokeType(1.0f).createDashedStroke(d, l, dash, 2); g.fillPath(d); }
}

void WaveTransport::mouseDown(const juce::MouseEvent& e) {
    const int s = sel(); const auto* t = proc.track(s);
    if (!t) { if (s != kSendSlot && onAddClicked) onAddClicked(); return; }
    downPos = e.position; drag = Drag::None;
    const bool mirror = proc.apvts.getRawParameterValue(cpp::kMirror)->load() > 0.5f;
    auto& si = proc.slotInfo[size_t(s)]; const auto p = plot();
    for (int i = 0; i < int(si.loops.size()); ++i) {   // delete cross, edges
        const float x0 = xFor(si.loops[size_t(i)].start), x1 = xFor(si.loops[size_t(i)].end);
        if (e.position.x >= x1 - 12 && e.position.x <= x1 && e.position.y <= p.getY() + 12) { proc.removeLoop(s, i); repaint(); return; }
        if (std::abs(e.position.x - x0) < 5) { drag = Drag::LoopStart; dragLoop = i; return; }
        if (std::abs(e.position.x - x1) < 5) { drag = Drag::LoopEnd; dragLoop = i; return; }
    }
    if (mirror) return;
    dragFrom = dragTo = posFor(e.position.x);
}
void WaveTransport::mouseDrag(const juce::MouseEvent& e) {
    const int s = sel(); if (!proc.track(s)) return;
    auto& si = proc.slotInfo[size_t(s)];
    if (drag == Drag::LoopStart || drag == Drag::LoopEnd) {
        auto l = si.loops[size_t(dragLoop)]; (drag == Drag::LoopStart ? l.start : l.end) = posFor(e.position.x);
        proc.moveLoop(s, dragLoop, l.start, l.end); repaint(); return;
    }
    if (proc.apvts.getRawParameterValue(cpp::kMirror)->load() > 0.5f) return;
    if (e.position.getDistanceFrom(downPos) > 4) { drag = Drag::NewLoop; dragTo = posFor(e.position.x); repaint(); }
}
void WaveTransport::mouseUp(const juce::MouseEvent& e) {
    const int s = sel(); if (!proc.track(s)) { drag = Drag::None; return; }
    auto& si = proc.slotInfo[size_t(s)];
    if (drag == Drag::NewLoop) proc.addLoop(s, dragFrom, dragTo);
    else if (drag == Drag::None && proc.apvts.getRawParameterValue(cpp::kMirror)->load() < 0.5f) {
        const int64_t pos = posFor(e.position.x); int hitLoop = -1;
        for (int i = 0; i < int(si.loops.size()); ++i) if (pos >= si.loops[size_t(i)].start && pos < si.loops[size_t(i)].end) hitLoop = i;
        if (hitLoop >= 0) proc.activateLoop(s, hitLoop == si.activeLoop ? -1 : hitLoop);
        else proc.seek(pos);
    }
    drag = Drag::None; repaint();
}

// ================================================================ analysis
float AnalysisView::scaleDb() const {
    if (!bool(proc.uiState.getProperty("autoScale", true))) return float(int(proc.uiState.getProperty("scale", 10)));
    double m = 0; for (double v : (frozen ? frozenLine : data.line)) m = std::max(m, std::abs(v));
    for (int s : { 5, 10, 15, 20 }) if (m <= s * 0.9) return float(s);
    return 20.0f;
}
float AnalysisView::xFor(double f) const { const auto p = plot(); return float(p.getX() + p.getWidth() * std::log(f / 20.0) / std::log(1000.0)); }
double AnalysisView::fFor(float x) const { const auto p = plot(); return 20.0 * std::pow(1000.0, juce::jlimit(0.0, 1.0, double((x - p.getX()) / p.getWidth()))); }
float AnalysisView::yFor(double db) const { const auto p = plot(); return float(p.getCentreY() - db / scaleDb() * p.getHeight() * 0.5); }

void AnalysisView::update() { data = proc.analysis(int(proc.uiState.getProperty("refresh", 1))); repaint(); }

void AnalysisView::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat(); const auto p = plot();
    drawGraphBackground(g, r);
    const float S = scaleDb();
    g.setFont(juce::FontOptions(9.5f));
    for (int d = -int(S); d <= int(S); ++d) { g.setColour(colours::grid.withAlpha(d == 0 ? 1.0f : 0.25f)); g.drawHorizontalLine(int(yFor(d)), p.getX(), p.getRight()); }
    g.setColour(colours::gridText);
    g.drawText("+" + juce::String(int(S)), juce::Rectangle<float>(r.getX() + 2, p.getY() - 2, 30, 14), juce::Justification::centred);
    g.drawText("0 dB", juce::Rectangle<float>(r.getX() + 2, p.getCentreY() - 7, 30, 14), juce::Justification::centred);
    g.drawText("-" + juce::String(int(S)), juce::Rectangle<float>(r.getX() + 2, p.getBottom() - 12, 30, 14), juce::Justification::centred);
    for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
        g.drawText(f >= 1000 ? juce::String(int(f / 1000)) + "k" : juce::String(int(f)), juce::Rectangle<float>(xFor(f) - 15, p.getBottom() + 1, 30, 13), juce::Justification::centred);
    const bool listenRef = proc.apvts.getRawParameterValue(cpp::kListen)->load() > 0.5f;
    // stereo width (of what is heard), symmetric shape
    if (bool(proc.uiState.getProperty("showWidth", true))) {
        const auto& w = listenRef && data.haveRef ? data.widthRef : data.widthOrig;
        juce::Path up, sh; bool st = false;
        for (int b = 0; b < kLineBands; ++b) { const float x = xFor(lineBandFreq(b)), y = yFor(std::min(1.0, w[size_t(b)] * 2.0) * S * 0.9);
            if (!st) { sh.startNewSubPath(x, y); st = true; } else sh.lineTo(x, y); }
        for (int b = kLineBands - 1; b >= 0; --b) sh.lineTo(xFor(lineBandFreq(b)), yFor(-std::min(1.0, w[size_t(b)] * 2.0) * S * 0.9));
        sh.closeSubPath(); g.setColour(kBlue.withAlpha(0.35f)); g.fillPath(sh);
    }
    // punch dots
    if (bool(proc.uiState.getProperty("showPunch", true)) && data.haveRef)
        for (int b = 0; b < kPunchBands; ++b) {
            if (!data.punchValid[size_t(b)]) continue;
            const double d = data.punch[size_t(b)], base = S * 0.4, off = juce::jlimit(0.05 * S, 0.95 * S, base + d * S / 10.0);
            const float x = xFor(std::min(punchBandFreq(b), 18000.0)), a = float(juce::jlimit(0.15, 1.0, std::abs(d) / 3.0));
            g.setColour(kCyan.withAlpha(a));
            for (double sgn : { 1.0, -1.0 }) g.fillEllipse(x - 4, yFor(sgn * off) - 4, 8, 8);
        }
    // level line
    if (bool(proc.uiState.getProperty("showLine", true)) && (data.haveRef || frozen)) {
        const bool diff = bool(proc.uiState.getProperty("eqDifference", false));
        auto drawLine = [&](const std::array<double, kLineBands>& l, juce::Colour c, float w) {
            juce::Path path; for (int b = 0; b < kLineBands; ++b) { const double v = (diff ? -1 : 1) * l[size_t(b)]; const float x = xFor(lineBandFreq(b)), y = yFor(juce::jlimit(-double(S), double(S), v));
                if (b == 0) path.startNewSubPath(x, y); else path.lineTo(x, y); }
            if (w >= 2.0f) strokeGlow(g, path, juce::Colour(0xff9aa8ff), w); g.setColour(c); g.strokePath(path, juce::PathStrokeType(w * 0.75f, juce::PathStrokeType::curved));
        };
        if (frozen) drawLine(frozenLine, juce::Colour(0xffffb44d).withAlpha(0.8f), 1.5f);
        if (data.haveRef) drawLine(data.line, juce::Colours::white, 2.0f);
    }
    if (!data.haveRef) { g.setColour(colours::gridText); g.setFont(juce::FontOptions(12.0f)); g.drawText("load a reference and play the original to compare", p.toNearestInt(), juce::Justification::centred); }
    // solo band
    if (proc.apvts.getRawParameterValue(cpp::kSoloOn)->load() > 0.5f || bool(proc.uiState.getProperty("soloBand", false))) {
        const float x0 = xFor(proc.apvts.getRawParameterValue(cpp::kSoloLo)->load()), x1 = xFor(proc.apvts.getRawParameterValue(cpp::kSoloHi)->load());
        const bool on = proc.apvts.getRawParameterValue(cpp::kSoloOn)->load() > 0.5f;
        g.setColour(juce::Colour(0xffff6f91).withAlpha(on ? 0.15f : 0.06f)); g.fillRect(x0, p.getY(), x1 - x0, p.getHeight());
        g.setColour(juce::Colours::white.withAlpha(0.8f)); g.drawVerticalLine(int(x0), p.getY(), p.getBottom()); g.drawVerticalLine(int(x1), p.getY(), p.getBottom());
        g.fillRect(x1 - 12, p.getY(), 12.0f, 12.0f); g.setColour(colours::bg); g.drawLine(x1 - 10, p.getY() + 2, x1 - 2, p.getY() + 10, 1.5f); g.drawLine(x1 - 2, p.getY() + 2, x1 - 10, p.getY() + 10, 1.5f);
        g.setColour(juce::Colours::white); g.setFont(juce::FontOptions(10.5f, juce::Font::bold)); g.drawText(on ? "SOLO" : "solo off", juce::Rectangle<float>(x0 + 4, p.getY() + 2, 60, 12), juce::Justification::centredLeft);
    }
    // hover readout
    if (p.contains(hover) && data.haveRef) {
        const double f = fFor(hover.x); int b = int(std::lround(6.0 * std::log2(f / 20.0))); b = juce::jlimit(0, kLineBands - 1, b);
        const double v = (bool(proc.uiState.getProperty("eqDifference", false)) ? -1 : 1) * data.line[size_t(b)];
        g.setColour(kCyan); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.fillRoundedRectangle(juce::Rectangle<float>(p.getX() - 32, yFor(v) - 7, 30, 14), 3);
        g.fillRoundedRectangle(juce::Rectangle<float>(hover.x - 22, p.getBottom() + 1, 44, 13), 3);
        g.setColour(colours::bg); g.drawText(juce::String(v, 1), juce::Rectangle<float>(p.getX() - 32, yFor(v) - 7, 30, 14), juce::Justification::centred);
        g.drawText(juce::String(int(f)), juce::Rectangle<float>(hover.x - 22, p.getBottom() + 1, 44, 13), juce::Justification::centred);
    }
}

void AnalysisView::mouseDown(const juce::MouseEvent& e) {
    const auto p = plot();
    if (e.mods.isCtrlDown() || e.mods.isCommandDown()) { frozen = !frozen; frozenLine = data.line; repaint(); return; }
    if (!p.contains(e.position)) {   // scale buttons at the left
        if (e.position.x < p.getX()) { proc.uiState.setProperty("autoScale", false, nullptr); int s = int(proc.uiState.getProperty("scale", 10)); s = s >= 20 ? 5 : s + 5; proc.uiState.setProperty("scale", s, nullptr); repaint(); }
        return;
    }
    auto* on = proc.apvts.getParameter(cpp::kSoloOn); auto* lo = proc.apvts.getParameter(cpp::kSoloLo); auto* hi = proc.apvts.getParameter(cpp::kSoloHi);
    const bool exists = bool(proc.uiState.getProperty("soloBand", false));
    if (exists) {
        const float x0 = xFor(proc.apvts.getRawParameterValue(cpp::kSoloLo)->load()), x1 = xFor(proc.apvts.getRawParameterValue(cpp::kSoloHi)->load());
        if (e.position.x >= x1 - 12 && e.position.x <= x1 && e.position.y <= p.getY() + 12) { proc.uiState.setProperty("soloBand", false, nullptr); on->setValueNotifyingHost(0.0f); repaint(); return; }
        if (std::abs(e.position.x - x0) < 5) { dragEdge = -1; return; }
        if (std::abs(e.position.x - x1) < 5) { dragEdge = 1; return; }
        if (e.position.x > x0 && e.position.x < x1) { on->setValueNotifyingHost(on->getValue() > 0.5f ? 0.0f : 1.0f); repaint(); return; }
    }
    const double f = fFor(e.position.x);   // new solo band: one octave around the click
    lo->setValueNotifyingHost(lo->convertTo0to1(float(std::max(20.0, f / std::sqrt(2.0))))); hi->setValueNotifyingHost(hi->convertTo0to1(float(std::min(20000.0, f * std::sqrt(2.0)))));
    on->setValueNotifyingHost(1.0f); proc.uiState.setProperty("soloBand", true, nullptr); repaint();
}
void AnalysisView::mouseDrag(const juce::MouseEvent& e) {
    if (dragEdge == 0) return;
    auto* prm = proc.apvts.getParameter(dragEdge < 0 ? cpp::kSoloLo : cpp::kSoloHi);
    prm->setValueNotifyingHost(prm->convertTo0to1(float(fFor(e.position.x)))); repaint();
}
} // namespace compare::ui

// ================================================================ editor
static const juce::Colour kSignature { 0xff9aa8ff };   // Compare signature colour (design 2)

CompareEditor::CompareEditor(CompareProcessor& p) : AudioProcessorEditor(p), proc(p), headerCtl(p.apvts, p.undo, p.uiState, cpp::kBypass, kSignature, false), wave(p), analysis(p) {
    lnf.signature = kSignature;
    setLookAndFeel(&lnf);
    addAndMakeVisible(headerCtl); addAndMakeVisible(wave); addAndMakeVisible(analysis);
    wave.onAddClicked = [this] { addFiles(); };
    makeSegmented({ &mirrorB, &freeB }, kSignature); makeSegmented({ &peakModeB }, kSignature); makeSegmented({ &loudModeB }, kSignature);
    settingsB.setTooltip("Settings: what the analysis display shows, its refresh and scale, meter modes, and Mirror as default");
    for (auto* b : { &mirrorB, &freeB }) { b->setRadioGroupId(5); b->setClickingTogglesState(true); addAndMakeVisible(b); }
    mirrorB.onClick = [this] { setP(cpp::kMirror, 1); }; freeB.onClick = [this] { setP(cpp::kMirror, 0); };
    mirrorB.setTooltip("Reference follows the DAW position (other versions of the same song)"); freeB.setTooltip("Click the waveform to navigate; drag to create loops");
    alignB.setTooltip("Find where your original sits inside a reference that is another version of the same song (automatic or by hand)");
    matchB.setTooltip("Match loudness so you compare tone, not level: to the original, to the quietest track, or all to -14 LUFS");
    addB.setTooltip("Load reference files (up to 12; WAV, AIFF, FLAC, MP3, M4A). You can also drop files onto the waveform");
    origB.setTooltip("Hear your original mix (left arrow key toggles)");
    refB.setTooltip("Hear the selected reference track (left arrow key toggles)");
    resetB.setTooltip("Clear the meters, peak holds and the analysis so they start measuring again");
    compactB.setTooltip("Compact view: hide the waveform and analysis display, keep tabs, meters and switching");
    mixB.setTooltip("Play original and reference together, to check a manual alignment by ear");
    peakModeB.setTooltip("Peak meter (left): click to switch between sample peak and true peak (dBTP)");
    loudModeB.setTooltip("Loudness meter (right): click to switch between integrated and short-term LUFS");
    gain.setTooltip("Gain of what you hear (original or selected reference), -48 to +24 dB. Moving it by hand turns level match off");
    manualAlign.setTooltip("Shift the reference against the original by hand, in samples");
    alignB.onClick = [this] { showAlignMenu(); }; matchB.onClick = [this] { showLevelMatchMenu(); };
    addB.onClick = [this] { addFiles(); };
    for (auto* b : { &origB, &refB }) { b->setRadioGroupId(6); b->setClickingTogglesState(true); addAndMakeVisible(b); }
    origB.onClick = [this] { setP(cpp::kListen, 0); }; refB.onClick = [this] { setP(cpp::kListen, 1); };
    resetB.onClick = [this] { proc.engine.resetMeters = true; proc.resetAnalysis(); origPeakHold = refPeakHold = -120; };
    settingsB.onClick = [this] { showSettings(); };
    compactB.setClickingTogglesState(true); compactB.onClick = [this] { setCompact(compactB.getToggleState()); };
    compactB.setColour(juce::TextButton::buttonOnColourId, kSignature);
    peakModeB.onClick = [this] { proc.uiState.setProperty("truePeak", !bool(proc.uiState.getProperty("truePeak", false)), nullptr); };
    loudModeB.onClick = [this] { proc.uiState.setProperty("integrated", !bool(proc.uiState.getProperty("integrated", true)), nullptr); };
    mixB.setClickingTogglesState(true); mixB.onClick = [this] { setP(cpp::kMix, mixB.getToggleState() ? 1.0f : 0.0f); };
    origB.setColour(juce::TextButton::buttonOnColourId, kCyan); refB.setColour(juce::TextButton::buttonOnColourId, colours::reference);
    for (juce::Component* b : { (juce::Component*) &alignB, (juce::Component*) &matchB, (juce::Component*) &addB, (juce::Component*) &resetB, (juce::Component*) &settingsB,
                                (juce::Component*) &compactB, (juce::Component*) &peakModeB, (juce::Component*) &loudModeB }) addAndMakeVisible(b);
    addChildComponent(mixB);
    gain.setRange(-48.0, 24.0, 0.1); gain.setTextValueSuffix(" dB"); gain.setTextBoxStyle(juce::Slider::TextBoxRight, false, 62, 18);
    peq::ui::polishKnob(gain, nullptr, 0.0);
    gain.onDragStart = [] {};
    gain.onValueChange = [this] {
        const bool ref = getP(cpp::kListen) > 0.5f; const int s = int(getP(cpp::kSelected));
        if (ref) { if (std::abs(proc.slotInfo[size_t(s)].gainDb - float(gain.getValue())) > 0.05f) proc.setSlotGain(s, float(gain.getValue()), true); }
        else if (std::abs(getP(cpp::kOrigGain) - float(gain.getValue())) > 0.05f) proc.setOrigGain(float(gain.getValue()), true);
    };
    addAndMakeVisible(gain);
    manualAlign.setRange(-480000.0, 480000.0, 1.0); manualAlign.setTextValueSuffix(" samples"); manualAlign.setTextBoxStyle(juce::Slider::TextBoxRight, false, 110, 18);
    manualAlign.onValueChange = [this] { const int s = int(getP(cpp::kSelected)); if (s < kMaxTracks) proc.setManualAlign(s, int64_t(manualAlign.getValue())); };
    addChildComponent(manualAlign);
    proc.changes.addChangeListener(this);
    compact = bool(proc.uiState.getProperty("compact", false)); compactB.setToggleState(compact, juce::dontSendNotification);
    rebuildTabs();
    setWantsKeyboardFocus(true); setResizable(true, true); setResizeLimits(820, 300, 2400, 1600);
    setSize(std::max(820, int(p.uiState.getProperty("width", 960))), compact ? 330 : int(p.uiState.getProperty("height", 680)));
    setCompact(compact);
    startTimerHz(20);
}
CompareEditor::~CompareEditor() { proc.changes.removeChangeListener(this); setLookAndFeel(nullptr); }

void CompareEditor::setP(const juce::String& id, float v) { auto* q = proc.apvts.getParameter(id); proc.undo.beginNewTransaction(); q->beginChangeGesture(); q->setValueNotifyingHost(q->convertTo0to1(v)); q->endChangeGesture(); }
float CompareEditor::getP(const juce::String& id) const { return proc.apvts.getRawParameterValue(id)->load(); }

void CompareEditor::setCompact(bool c) {
    compact = c; proc.uiState.setProperty("compact", c, nullptr);
    wave.setVisible(!c); analysis.setVisible(!c);
    setSize(getWidth(), c ? 330 : std::max(560, int(proc.uiState.getProperty("height", 680))));
    resized();
}

void CompareEditor::addFiles() {
    chooser = std::make_unique<juce::FileChooser>("Add reference tracks", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.m4a;*.ogg");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                         [this](const juce::FileChooser& fc) { juce::StringArray paths; for (const auto& f : fc.getResults()) paths.add(f.getFullPathName()); if (!paths.isEmpty()) proc.addFiles(paths); });
}

void CompareEditor::rebuildTabs() {
    for (auto& t : tabs) { removeChildComponent(t.b.get()); removeChildComponent(t.x.get()); }
    tabs.clear();
    const int sel = int(getP(cpp::kSelected));
    for (int s = 0; s < kSlots; ++s) {
        const auto& si = proc.slotInfo[size_t(s)];
        const bool show = s == kSendSlot ? proc.sendConnected.load() : (si.path.isNotEmpty() || si.loading);
        if (!show) continue;
        Tab t; t.slot = s;
        t.b = std::make_unique<juce::TextButton>(s == kSendSlot ? juce::String("REFERENCE SEND") : (si.loading ? si.name + " (loading)" : si.name));
        t.b->setClickingTogglesState(false); t.b->setToggleState(s == sel, juce::dontSendNotification);
        t.b->setTooltip(s == kSendSlot ? juce::String("Compare against the signal from CompareSend (before vs. after the plug-ins in between)") : juce::String("Select this reference track"));
        t.b->setColour(juce::TextButton::buttonOnColourId, kBlue);
        t.b->onClick = [this, s] {
            if (juce::ModifierKeys::currentModifiers.isAnyModifierKeyDown()) return;
            setP(cpp::kSelected, float(s)); rebuildTabs(); repaint();
        };
        if (s != kSendSlot) {
            t.b->addMouseListener(this, false);
            t.x = std::make_unique<juce::TextButton>("x"); t.x->setTooltip("Remove this reference track"); t.x->onClick = [this, s] { proc.removeSlot(s); };
            addAndMakeVisible(*t.x);
        }
        addAndMakeVisible(*t.b);
        tabs.push_back(std::move(t));
    }
    resized();
}

void CompareEditor::showLevelMatchMenu() {
    juce::PopupMenu m; const int mode = int(getP(cpp::kMatchMode)); const bool on = getP(cpp::kMatchOn) > 0.5f, all = getP(cpp::kMatchAll) > 0.5f;
    m.addSectionHeader("LEVEL MATCH"); m.addItem(1, "Level match on", true, on); m.addSeparator();
    m.addItem(10, "Match to Original", true, mode == 0); m.addItem(11, "Match to Quietest", true, mode == 1); m.addItem(12, "All to -14 LUFS", true, mode == 2);
    m.addSeparator(); m.addItem(20, "Single track", true, !all); m.addItem(21, "All tracks", true, all);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&matchB), [this](int r) {
        if (r == 1) setP(cpp::kMatchOn, getP(cpp::kMatchOn) > 0.5f ? 0.0f : 1.0f);
        if (r >= 10 && r <= 12) { setP(cpp::kMatchMode, float(r - 10)); setP(cpp::kMatchOn, 1); }
        if (r == 20 || r == 21) setP(cpp::kMatchAll, r == 21 ? 1.0f : 0.0f);
    });
}
void CompareEditor::showAlignMenu() {
    juce::PopupMenu m; m.addSectionHeader("TRACK ALIGN");
    m.addItem(1, "Automatically align (selected track)"); m.addItem(2, "Automatically align (all tracks)"); m.addItem(3, "Reset alignment");
    m.addItem(4, "Manual align...", true, showManual);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&alignB), [this](int r) {
        const int s = int(getP(cpp::kSelected));
        if (r == 1 || r == 2) proc.requestAlign(r == 2);
        if (r == 3 && s < kMaxTracks) { proc.setManualAlign(s, 0); manualAlign.setValue(0, juce::dontSendNotification); }
        if (r == 4) {
            showManual = !showManual; manualAlign.setVisible(showManual); mixB.setVisible(showManual);
            if (s < kMaxTracks) manualAlign.setValue(double(proc.slotInfo[size_t(s)].align), juce::dontSendNotification);
            resized();
        }
    });
}
void CompareEditor::showSettings() {
    auto& u = proc.uiState; juce::PopupMenu m, refresh, scale;
    const int rf = int(u.getProperty("refresh", 1));
    refresh.addItem(30, "Short (3 s)", true, rf == 0); refresh.addItem(31, "Medium (10 s)", true, rf == 1); refresh.addItem(32, "Integrated", true, rf == 2);
    const bool autoS = bool(u.getProperty("autoScale", true)); const int sc = int(u.getProperty("scale", 10));
    scale.addItem(40, "Auto", true, autoS); for (int s : { 5, 10, 15, 20 }) scale.addItem(40 + s, "+-" + juce::String(s) + " dB", true, !autoS && sc == s);
    m.addSectionHeader("ANALYSIS DISPLAY");
    m.addItem(1, "Level line", true, bool(u.getProperty("showLine", true))); m.addItem(2, "Punch dots", true, bool(u.getProperty("showPunch", true)));
    m.addItem(3, "Stereo width", true, bool(u.getProperty("showWidth", true)));
    m.addItem(4, "Level line shows EQ difference (instead of EQ match)", true, bool(u.getProperty("eqDifference", false)));
    m.addSubMenu("Level line refresh", refresh); m.addSubMenu("Scale", scale);
    m.addSectionHeader("METERS"); m.addItem(5, "True peak (instead of sample peak)", true, bool(u.getProperty("truePeak", false)));
    m.addItem(6, "Integrated LUFS (instead of short-term)", true, bool(u.getProperty("integrated", true)));
    m.addSectionHeader("WAVE TRANSPORT"); m.addItem(7, "Mirror by default", true, bool(u.getProperty("mirrorDefault", false)));
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&settingsB), [this](int r) {
        auto& v = proc.uiState; auto flip = [&](const char* k, bool def) { v.setProperty(k, !bool(v.getProperty(k, def)), nullptr); };
        switch (r) {
        case 1: flip("showLine", true); break; case 2: flip("showPunch", true); break; case 3: flip("showWidth", true); break;
        case 4: flip("eqDifference", false); break; case 5: flip("truePeak", false); break; case 6: flip("integrated", true); break;
        case 7: flip("mirrorDefault", false); break; default: break;
        }
        if (r >= 30 && r <= 32) { v.setProperty("refresh", r - 30, nullptr); proc.resetAnalysis(); }
        if (r == 40) v.setProperty("autoScale", true, nullptr);
        if (r > 40 && r <= 60) { v.setProperty("autoScale", false, nullptr); v.setProperty("scale", r - 40, nullptr); }
        analysis.repaint();
    });
}

bool CompareEditor::keyPressed(const juce::KeyPress& k) {
    if (k.getKeyCode() == juce::KeyPress::leftKey) { setP(cpp::kListen, getP(cpp::kListen) > 0.5f ? 0.0f : 1.0f); return true; }
    return false;
}

void CompareEditor::timerCallback() {
    analysis.update(); wave.repaint();
    const bool ref = getP(cpp::kListen) > 0.5f;
    (ref ? refB : origB).setToggleState(true, juce::dontSendNotification);
    (getP(cpp::kMirror) > 0.5f ? mirrorB : freeB).setToggleState(true, juce::dontSendNotification);
    matchB.setToggleState(getP(cpp::kMatchOn) > 0.5f, juce::dontSendNotification); matchB.setColour(juce::TextButton::buttonOnColourId, kBlue);
    const int s = int(getP(cpp::kSelected));
    const float g = ref ? proc.slotInfo[size_t(s)].gainDb : getP(cpp::kOrigGain);
    if (!gain.isMouseButtonDown()) gain.setValue(g, juce::dontSendNotification);
    peakModeB.setButtonText(bool(proc.uiState.getProperty("truePeak", false)) ? "dBTP" : "PEAK");
    loudModeB.setButtonText(bool(proc.uiState.getProperty("integrated", true)) ? "INTEGRATED LUFS" : "SHORT-TERM LUFS");
    origPeakHold = std::max(origPeakHold, proc.engine.origPeakDb.load() + getP(cpp::kOrigGain)); refPeakHold = std::max(refPeakHold, proc.engine.refPeakDb.load());
    static bool lastSend = false; if (proc.sendConnected.load() != lastSend) { lastSend = proc.sendConnected.load(); rebuildTabs(); }
    repaint(centre);
}

void CompareEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Compare", kSignature);
    drawPanel(g, centre.toFloat());
    if (wave.isVisible()) for (juce::Component* c : { (juce::Component*) &wave, (juce::Component*) &analysis })
        juce::DropShadow(juce::Colours::black.withAlpha(0.5f), 12, { 0, 3 }).drawForRectangle(g, c->getBounds());
    auto& e = proc.engine; const bool tp = bool(proc.uiState.getProperty("truePeak", false)), integ = bool(proc.uiState.getProperty("integrated", true));
    const float og = getP(cpp::kOrigGain);
    const float oPk = tp ? float(e.origMeter.truePeakDb.load()) + og : origPeakHold, rPk = tp ? float(e.refMeter.truePeakDb.load()) : refPeakHold;
    const float oL = float((integ ? e.origMeter.integrated.load() : e.origMeter.shortTerm.load())) + og, rL = float(integ ? e.refMeter.integrated.load() : e.refMeter.shortTerm.load());
    auto bars = [&](juce::Rectangle<int> r, float a, float b, float lo, float hi, bool reversed) {
        auto draw = [&](juce::Rectangle<int> rr, float v, juce::Colour c) {
            const auto fr = rr.toFloat();
            g.setColour(juce::Colours::black.withAlpha(0.5f)); g.fillRoundedRectangle(fr, 4);
            const float t = juce::jlimit(0.0f, 1.0f, (v - lo) / (hi - lo));
            const auto bar = (reversed ? fr.withLeft(fr.getRight() - fr.getWidth() * t) : fr.withWidth(fr.getWidth() * t)).reduced(2);
            if (bar.getWidth() > 0) {
                g.setColour(c.withAlpha(0.25f)); g.fillRoundedRectangle(bar.expanded(2), 4);
                g.setGradientFill(juce::ColourGradient(c.brighter(0.35f), 0, bar.getY(), c.darker(0.3f), 0, bar.getBottom(), false)); g.fillRoundedRectangle(bar, 3);
            }
            g.setColour(juce::Colours::white.withAlpha(0.06f)); g.drawRoundedRectangle(fr, 4, 1.0f);
        };
        const int h = (r.getHeight() - 6) / 2; draw(r.removeFromTop(h), a, kCyan); r.removeFromTop(6); draw(r.removeFromTop(h), b, colours::reference);
    };
    bars(meterL.reduced(0, 14), oPk, rPk, -48, 0, true); bars(meterR.reduced(0, 14), oL, rL, -36, 0, false);
    g.setFont(juce::FontOptions(16.0f, juce::Font::bold));
    auto num = [&](float v) { return v < -99 ? juce::String("-inf") : juce::String(v, 1); };
    g.setColour(kCyan); g.drawText(num(oPk), meterL.withWidth(56).translated(-62, 0).withHeight(meterL.getHeight() / 2), juce::Justification::centredRight);
    g.setColour(colours::reference); g.drawText(num(rPk), meterL.withWidth(56).translated(-62, meterL.getHeight() / 2).withHeight(meterL.getHeight() / 2), juce::Justification::centredRight);
    g.setColour(kCyan); g.drawText(num(oL), meterR.withWidth(56).translated(meterR.getWidth() + 6, 0).withHeight(meterR.getHeight() / 2), juce::Justification::centredLeft);
    g.setColour(colours::reference); g.drawText(num(rL), meterR.withWidth(56).translated(meterR.getWidth() + 6, meterR.getHeight() / 2).withHeight(meterR.getHeight() / 2), juce::Justification::centredLeft);
    if (proc.lastAlignScore > 0) { g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.0f)); g.drawText("last align score " + juce::String(proc.lastAlignScore, 2), tabArea.translated(0, -14).withHeight(12), juce::Justification::centredRight); }
}

void CompareEditor::resized() {
    proc.uiState.setProperty("width", getWidth(), nullptr); if (!compact) proc.uiState.setProperty("height", getHeight(), nullptr);
    auto r = getLocalBounds();
    header = r.removeFromTop(48);
    {
        auto h = header.reduced(12, 9);
        headerCtl.setBounds(h.removeFromRight(headerCtl.preferredWidth())); h.removeFromRight(14);
        settingsB.setBounds(h.removeFromRight(30)); h.removeFromRight(10); compactB.setBounds(h.removeFromRight(86));
    }
    r.reduce(10, 8);
    if (!compact) {
        auto w = r.removeFromTop(int(r.getHeight() * 0.30f));
        wave.setBounds(w);
        auto wb = w.reduced(8, 6).removeFromBottom(24);
        mirrorB.setBounds(wb.removeFromLeft(70)); freeB.setBounds(wb.removeFromLeft(56));
        matchB.setBounds(wb.removeFromRight(104)); wb.removeFromRight(4); alignB.setBounds(wb.removeFromRight(100));
        if (showManual) { wb.removeFromRight(8); mixB.setBounds(wb.removeFromRight(44)); wb.removeFromRight(4); manualAlign.setBounds(wb.removeFromRight(std::min(320, wb.getWidth() - 140))); }
        for (auto* b : { &mirrorB, &freeB, &matchB, &alignB }) b->toFront(false);
        if (showManual) { manualAlign.toFront(false); mixB.toFront(false); }
        r.removeFromTop(8);
    }
    const int rows = std::max(1, (int(tabs.size()) + 3) / 4);
    tabArea = r.removeFromTop(rows * 24);
    const int tw = tabArea.getWidth() / 4;
    for (size_t i = 0; i < tabs.size(); ++i) {
        auto c = juce::Rectangle<int>(tabArea.getX() + int(i % 4) * tw, tabArea.getY() + int(i / 4) * 24, tw, 24).reduced(1);
        if (tabs[i].x) tabs[i].x->setBounds(c.removeFromRight(22));
        tabs[i].b->setBounds(c);
    }
    r.removeFromTop(8);
    centre = r.removeFromTop(compact ? r.getHeight() : 160);
    auto c = centre.reduced(10, 8);
    auto mid = c.withSizeKeepingCentre(220, c.getHeight());
    addB.setBounds(mid.removeFromTop(22)); mid.removeFromTop(4);
    origB.setBounds(mid.removeFromTop((mid.getHeight() - 30) / 2)); mid.removeFromTop(2); refB.setBounds(mid.removeFromTop(mid.getHeight() - 28)); mid.removeFromTop(4);
    resetB.setBounds(mid.withWidth(70));
    auto left = c.withRight(mid.getX() - 12), right = c.withLeft(mid.getRight() + 12);
    peakModeB.setBounds(left.removeFromTop(20).removeFromRight(70)); loudModeB.setBounds(right.removeFromTop(20).removeFromLeft(130));
    gain.setBounds(left.removeFromBottom(22).withTrimmedLeft(60));
    meterL = left.withTrimmedLeft(62).withTrimmedBottom(4); meterR = right.withTrimmedRight(62).withTrimmedBottom(4);
    if (!compact) { r.removeFromTop(10); analysis.setBounds(r); }
}
