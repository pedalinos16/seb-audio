#include "BandsGraph.h"
#include "../BandsProcessor.h"
#include "gui/PeqLookAndFeel.h"

namespace bands::ui {
using namespace peq::ui;
namespace bp = bands::params;

// ---------------------------------------------------------------- band card
BandCard::BandCard() {
    const std::pair<juce::TextButton*, const char*> tips[] = {
        { &soloB, "Solo: hear only this band" }, { &muteB, "Mute: silence this band's range" },
        { &bypB, "Bypass: the band stops processing (its range passes unchanged)" } };
    for (auto [b, t] : tips) { b->setClickingTogglesState(true); b->setTooltip(t); addAndMakeVisible(b); }
    soloB.onClick = [this] { if (onToggle && info.band >= 0) onToggle(info.band, "solo", soloB.getToggleState()); };
    muteB.onClick = [this] { if (onToggle && info.band >= 0) onToggle(info.band, "mute", muteB.getToggleState()); };
    bypB.onClick = [this] { if (onToggle && info.band >= 0) onToggle(info.band, "bypass", bypB.getToggleState()); };
    setSize(kW, kH); setVisible(false);
}

void BandCard::show(const Info& in) {
    const bool changed = in.band != info.band || in.values != info.values || in.range != info.range || in.mode != info.mode
        || std::abs(in.liveGain - info.liveGain) > 0.05f || in.bypass != info.bypass;
    info = in;
    const auto c = colours::band(in.band);
    for (auto* b : { &soloB, &muteB, &bypB }) b->setColour(juce::TextButton::buttonOnColourId, c.withAlpha(0.55f));
    soloB.setToggleState(in.solo, juce::dontSendNotification); muteB.setToggleState(in.mute, juce::dontSendNotification);
    bypB.setToggleState(in.bypass, juce::dontSendNotification);
    if (!isVisible()) setVisible(true);
    if (changed) repaint();
}

void BandCard::resized() {
    auto r = getLocalBounds().reduced(8, 6).removeFromTop(20);
    bypB.setBounds(r.removeFromRight(38)); r.removeFromRight(3); muteB.setBounds(r.removeFromRight(24)); r.removeFromRight(3); soloB.setBounds(r.removeFromRight(24));
}

void BandCard::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat().reduced(0.5f);
    const auto c = info.band >= 0 ? colours::band(info.band) : colours::grid;
    g.setColour(juce::Colours::black.withAlpha(0.35f)); g.fillRoundedRectangle(r.translated(0, 2), 8.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xf5262a33), 0, 0, juce::Colour(0xf5181b21), 0, r.getBottom(), false));
    g.fillRoundedRectangle(r, 8.0f);
    g.setGradientFill(juce::ColourGradient(c.withAlpha(0.18f), 0, 0, c.withAlpha(0.0f), 0, 26, false));
    g.fillRoundedRectangle(r.withHeight(26), 8.0f);
    g.setColour(c.withAlpha(0.7f)); g.drawRoundedRectangle(r, 8.0f, 1.0f);
    auto a = getLocalBounds().reduced(10, 6);
    auto top = a.removeFromTop(20).withTrimmedRight(98);
    g.setColour(info.bypass ? c.withSaturation(0.15f) : c); g.fillEllipse(top.removeFromLeft(10).withSizeKeepingCentre(9, 9).toFloat());
    top.removeFromLeft(6);
    const juce::String bandText = "BAND " + juce::String(info.band + 1);
    const auto bf = juce::FontOptions(12.0f, juce::Font::bold).withKerningFactor(0.06f);
    g.setFont(bf); g.drawText(bandText, top, juce::Justification::centredLeft);
    top.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(bf, bandText) + 8);
    g.setColour(colours::gridText.brighter(0.3f)); g.setFont(juce::FontOptions(11.0f));
    g.drawText(info.mode, top, juce::Justification::centredLeft, true);
    a.removeFromTop(3);
    // line 2: range | threshold, ratio, range | live gain change (red when it cuts)
    auto line = a.removeFromTop(16);
    const juce::String gr = (info.liveGain > 0.05f ? "+" : "") + juce::String(std::abs(info.liveGain) < 0.05f ? 0.0f : info.liveGain, 1) + " dB";
    const auto grW = juce::GlyphArrangement::getStringWidthInt(juce::FontOptions(12.0f, juce::Font::bold), gr) + 4;
    g.setColour(info.liveGain < -0.05f ? colours::reduction : colours::curve); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawText(gr, line.removeFromRight(grW), juce::Justification::centredRight);
    g.setColour(colours::curve); g.setFont(juce::FontOptions(11.5f));
    g.drawText(info.range, line, juce::Justification::centredLeft, true);
    g.setColour(colours::gridText.brighter(0.35f)); g.setFont(juce::FontOptions(11.0f));
    g.drawText(info.values, a, juce::Justification::centredLeft, true);
}

// ---------------------------------------------------------------- graph
BandsGraph::BandsGraph(BandsProcessor& p) : proc(p), drain(size_t(peq::AnalyzerFifo::kSize)) {
    refs.bind(p.apvts);
    addChildComponent(card);
    card.onToggle = [this](int b, const char* id, bool on) { proc.undo.beginNewTransaction(); setParam(b, id, on ? 1.0f : 0.0f); repaint(); };
    setWantsKeyboardFocus(false);
    startTimerHz(30);
}
BandsGraph::~BandsGraph() { proc.analyzerActive = false; }

int BandsGraph::selected() const noexcept { return juce::jlimit(-1, kMaxBands - 1, int(proc.uiState.getProperty("selBand", -1))); }
void BandsGraph::select(int b) {
    if (b == selected()) return;
    proc.uiState.setProperty("selBand", b, nullptr);
    if (onSelect) onSelect(b);
    repaint();
}
int BandsGraph::analyzerMode() const { return juce::jlimit(0, 3, int(proc.uiState.getProperty("analyzer", 3))); }

void BandsGraph::resized() { plot = getLocalBounds().toFloat().reduced(1.0f).withTrimmedBottom(16.0f).withTrimmedRight(30.0f); }

float BandsGraph::xForFreq(float f) const {
    return plot.getX() + plot.getWidth() * std::log(juce::jlimit(kFMin, kFMax, f) / kFMin) / std::log(kFMax / kFMin);
}
float BandsGraph::freqForX(float x) const { return kFMin * std::pow(kFMax / kFMin, juce::jlimit(0.0f, 1.0f, (x - plot.getX()) / plot.getWidth())); }
float BandsGraph::yForLevel(float db) const { return plot.getY() + plot.getHeight() * (kLevTop - db) / (kLevTop - kLevBottom); }
float BandsGraph::levelForY(float y) const { return kLevTop - (y - plot.getY()) / plot.getHeight() * (kLevTop - kLevBottom); }
float BandsGraph::yForGain(float db) const { return plot.getY() + plot.getHeight() * (0.3f - 0.3f * db / kGainRange); }   // 0 dB at 30 % height

float BandsGraph::paramValue(int b, const char* what) const {
    auto* q = proc.apvts.getParameter(bp::bandId(b, what)); return q ? dynamic_cast<juce::RangedAudioParameter*>(q)->convertFrom0to1(q->getValue()) : 0.0f;
}
void BandsGraph::setParam(int b, const char* what, float v) {
    if (auto* q = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(bp::bandId(b, what)))) q->setValueNotifyingHost(q->convertTo0to1(v));
}
void BandsGraph::beginGesture(int b, std::initializer_list<const char*> ids) {
    proc.undo.beginNewTransaction();
    for (auto id : ids) if (auto* q = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(bp::bandId(b, id)))) { q->beginChangeGesture(); gestures.push_back(q); }
}
void BandsGraph::endGestures() { for (auto* q : gestures) q->endChangeGesture(); gestures.clear(); }

BandsGraph::Hit BandsGraph::hitTest(juce::Point<float> pt, int& band) const {
    const auto cur = refs.read();
    auto test = [&](int b) -> Hit {
        const auto& s = cur.bands[size_t(b)]; if (!s.enabled) return Hit::None;
        const float x0 = s.loHz <= 20 ? plot.getX() : xForFreq(float(s.loHz)), x1 = s.hiHz >= 20000 ? plot.getRight() : xForFreq(float(s.hiHz));
        if (pt.x < x0 - 6 || pt.x > x1 + 6) return Hit::None;
        if (s.loHz > 20 && std::abs(pt.x - x0) <= 5) return Hit::Lo;
        if (s.hiHz < 20000 && std::abs(pt.x - x1) <= 5) return Hit::Hi;
        return pt.x >= x0 && pt.x <= x1 ? Hit::Body : Hit::None;
    };
    // selected band first, then the narrowest band under the cursor (so nested/overlapping bands stay reachable)
    if (const int s = selected(); s >= 0) if (auto h = test(s); h != Hit::None) { band = s; return h; }
    int best = -1; Hit bh = Hit::None; double bw = 1e9;
    for (int b = 0; b < kMaxBands; ++b) if (auto h = test(b); h != Hit::None) {
        const double w = std::log(cur.bands[size_t(b)].hiHz / cur.bands[size_t(b)].loHz) - (h != Hit::Body ? 100.0 : 0.0);
        if (w < bw) { bw = w; best = b; bh = h; }
    }
    band = best; return bh;
}

float BandsGraph::snapFreq(int self, float f, float x) const {
    const auto cur = refs.read();
    for (int b = 0; b < kMaxBands; ++b) {
        if (b == self || !cur.bands[size_t(b)].enabled) continue;
        for (double e : { cur.bands[size_t(b)].loHz, cur.bands[size_t(b)].hiHz })
            if (e > 20 && e < 20000 && std::abs(xForFreq(float(e)) - x) < 8.0f) return float(e);
    }
    return f;
}

int BandsGraph::createBand(float freq, float thrDb) {
    const auto cur = refs.read();
    int b = -1; for (int i = 0; i < kMaxBands; ++i) if (!cur.bands[size_t(i)].enabled) { b = i; break; }
    if (b < 0) return -1;
    proc.undo.beginNewTransaction();
    const float lo = juce::jlimit(10.0f, 20000.0f, freq / 1.5f), hi = juce::jlimit(20.0f, 30000.0f, freq * 1.5f);
    for (auto [id, v] : { std::pair { "lo", lo }, std::pair { "hi", hi }, std::pair { "thresh", juce::jlimit(-80.0f, 0.0f, thrDb) },
                          std::pair { "solo", 0.0f }, std::pair { "mute", 0.0f }, std::pair { "bypass", 0.0f }, std::pair { "on", 1.0f } }) setParam(b, id, v);
    select(b);
    return b;
}

void BandsGraph::mouseMove(const juce::MouseEvent& e) {
    int b; const auto h = hitTest(e.position, b);
    if (b != hovered || h != hoverHit) { hovered = b; hoverHit = h; repaint(); }
    setMouseCursor(h == Hit::Lo || h == Hit::Hi ? juce::MouseCursor::LeftRightResizeCursor : h == Hit::Body ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::CrosshairCursor);
}
void BandsGraph::mouseExit(const juce::MouseEvent&) { hovered = -1; hoverHit = Hit::None; repaint(); }

void BandsGraph::mouseDown(const juce::MouseEvent& e) {
    int b; const auto h = hitTest(e.position, b);
    if (e.mods.isPopupMenu()) { if (b >= 0) { select(b); showMenu(b); } return; }
    if (b < 0) { select(-1); return; }
    select(b);
    dragBand = b; dragHit = h; dragStart = e.position;
    dragLo = paramValue(b, "lo"); dragHi = paramValue(b, "hi"); dragThr = paramValue(b, "thresh");
    if (h == Hit::Body) beginGesture(b, { "lo", "hi", "thresh" });
    else beginGesture(b, { h == Hit::Lo ? "lo" : "hi" });
}

void BandsGraph::mouseDrag(const juce::MouseEvent& e) {
    if (dragBand < 0) return;
    const int b = dragBand;
    const float fine = e.mods.isShiftDown() ? 0.2f : 1.0f;
    const float dx = (e.position.x - dragStart.x) * fine, dy = (e.position.y - dragStart.y) * fine;
    if (dragHit == Hit::Body) {
        // horizontal: move the whole band (log domain); vertical: threshold. Alt locks to vertical only.
        if (!e.mods.isAltDown()) {
            const float k = std::pow(kFMax / kFMin, dx / plot.getWidth());
            const bool openLo = dragLo <= 20.0f, openHi = dragHi >= 20000.0f;
            float lo = openLo ? dragLo : juce::jlimit(20.5f, 19000.0f, dragLo * k), hi = openHi ? dragHi : juce::jlimit(21.0f, 19900.0f, dragHi * k);
            if (!openLo && !openHi) { const float r = dragHi / dragLo; if (lo * r > 19900.0f) lo = 19900.0f / r; hi = lo * r; }
            if (!openLo) setParam(b, "lo", lo);
            if (!openHi) setParam(b, "hi", hi);
        }
        setParam(b, "thresh", juce::jlimit(-80.0f, 0.0f, dragThr - dy / plot.getHeight() * (kLevTop - kLevBottom)));
    } else {
        const float x = dragStart.x + dx + (xForFreq(dragHit == Hit::Lo ? dragLo : dragHi) - dragStart.x);
        float f = snapFreq(b, freqForX(x), x);
        if (dragHit == Hit::Lo) setParam(b, "lo", juce::jlimit(10.0f, paramValue(b, "hi") / 1.05f, f));
        else setParam(b, "hi", juce::jlimit(paramValue(b, "lo") * 1.05f, 30000.0f, f));
    }
    repaint();
}

void BandsGraph::mouseUp(const juce::MouseEvent&) { endGestures(); dragBand = -1; dragHit = Hit::None; }

void BandsGraph::mouseDoubleClick(const juce::MouseEvent& e) {
    int b; const auto h = hitTest(e.position, b);
    if (b < 0) { createBand(freqForX(e.position.x), levelForY(e.position.y)); return; }
    if (h == Hit::Body) { proc.undo.beginNewTransaction(); setParam(b, "bypass", paramValue(b, "bypass") > 0.5f ? 0.0f : 1.0f); }
}

void BandsGraph::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    int b; hitTest(e.position, b); if (b < 0) return;
    const float d = (w.deltaY > 0 ? 1.0f : -1.0f) * (e.mods.isShiftDown() ? 0.25f : 1.0f);
    proc.undo.beginNewTransaction();
    if (e.mods.isCommandDown() || e.mods.isCtrlDown()) setParam(b, "ratio", juce::jlimit(1.0f, 100.0f, paramValue(b, "ratio") * std::pow(1.15f, d)));
    else setParam(b, "range", juce::jlimit(0.0f, 30.0f, paramValue(b, "range") + d));
}

void BandsGraph::showMenu(int b) {
    juce::PopupMenu m, modes, st;
    const int mode = int(paramValue(b, "mode")), stereo = int(paramValue(b, "stereo"));
    for (int i = 0; i < bp::kModes.size(); ++i) modes.addItem(100 + i, bp::kModes[i], true, i == mode);
    for (int i = 0; i < bp::kStereo.size(); ++i) st.addItem(200 + i, bp::kStereo[i], true, i == stereo);
    m.addSectionHeader("Band " + juce::String(b + 1));
    m.addSubMenu("Mode", modes); m.addSubMenu("Stereo", st); m.addSeparator();
    m.addItem(1, "Solo", true, paramValue(b, "solo") > 0.5f); m.addItem(2, "Mute", true, paramValue(b, "mute") > 0.5f);
    m.addItem(3, "Bypass", true, paramValue(b, "bypass") > 0.5f); m.addItem(4, "Separate trigger range", true, paramValue(b, "trig") > 0.5f);
    m.addItem(5, "External side chain", true, paramValue(b, "sc") > 0.5f); m.addSeparator(); m.addItem(9, "Delete band");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [this, b](int r) {
        if (r == 0) return;
        proc.undo.beginNewTransaction();
        auto toggle = [&](const char* id) { setParam(b, id, paramValue(b, id) > 0.5f ? 0.0f : 1.0f); };
        if (r >= 200) setParam(b, "stereo", float(r - 200));
        else if (r >= 100) setParam(b, "mode", float(r - 100));
        else if (r == 1) toggle("solo"); else if (r == 2) toggle("mute"); else if (r == 3) toggle("bypass");
        else if (r == 4) { if (paramValue(b, "trig") < 0.5f) { setParam(b, "tlo", std::max(20.0f, paramValue(b, "lo"))); setParam(b, "thi", std::min(20000.0f, paramValue(b, "hi"))); } toggle("trig"); }
        else if (r == 5) toggle("sc");
        else if (r == 9) { setParam(b, "on", 0.0f); select(-1); }
        repaint();
    });
}

void BandsGraph::timerCallback() {
    const int am = analyzerMode();
    proc.analyzerActive = am != 0;
    const double fs = proc.currentRate.load();
    if (frozen || am == 0) { proc.preFifo.pull(drain.data(), int(drain.size())); proc.postFifo.pull(drain.data(), int(drain.size())); }
    else { pre.update(proc.preFifo, fs); post.update(proc.postFifo, fs); }
    for (int b = 0; b < kMaxBands; ++b) {
        liveGain[size_t(b)] = proc.engine.bandGainDb[size_t(b)].load(std::memory_order_relaxed);
        liveLevel[size_t(b)] = proc.engine.bandLevelDb[size_t(b)].load(std::memory_order_relaxed);
    }
    updateCard();
    repaint();
}

void BandsGraph::updateCard() {
    // the band under the mouse or being dragged; kept briefly so the mouse can reach the card's buttons
    const auto cur = refs.read();
    int b = dragBand >= 0 ? dragBand : hovered;
    auto alive = [&](int k) { return k >= 0 && k < kMaxBands && cur.bands[size_t(k)].enabled; };
    if (!alive(b)) b = -1;
    if (b < 0 && card.isVisible()) {
        if (card.isMouseOverOrDragging(true) && alive(card.getBand())) { b = card.getBand(); cardGrace = 30; }
        else if (cardGrace > 0) { --cardGrace; b = alive(card.getBand()) ? card.getBand() : -1; }
    } else if (b >= 0) cardGrace = 30;
    if (b < 0) { if (card.isVisible()) card.setVisible(false); return; }
    const auto& s = cur.bands[size_t(b)];
    auto hz = [](double f) { return f >= 1000 ? juce::String(f / 1000, 2) + " kHz" : juce::String(int(f)) + " Hz"; };
    BandCard::Info in;
    in.band = b; in.mode = bp::kModes[int(s.mode)] + (s.stereo != StereoMode::Stereo ? "  " + bp::kStereo[int(s.stereo)] : juce::String());
    in.range = (s.loHz <= 20 ? juce::String("open") : hz(s.loHz)) + " - " + (s.hiHz >= 20000 ? juce::String("open") : hz(s.hiHz));
    in.values = "thr " + juce::String(s.thresholdDb, 1) + " dB   " + (s.mode == DynMode::Limit ? juce::String("inf") : juce::String(s.ratio, 1)) + ":1   range "
              + juce::String(s.rangeDb, 1) + " dB";
    in.liveGain = s.bypass ? 0.0f : liveGain[size_t(b)];
    in.solo = s.solo; in.mute = s.mute; in.bypass = s.bypass;
    card.show(in);
    // next to the threshold handle (never on it), flipped at the edges
    const float x0 = s.loHz <= 20 ? plot.getX() : xForFreq(float(s.loHz)), x1 = s.hiHz >= 20000 ? plot.getRight() : xForFreq(float(s.hiHz));
    const juce::Point<float> h { 0.5f * (x0 + x1), yForLevel(float(s.thresholdDb)) };
    juce::Rectangle<int> box(int(h.x) + 14, int(h.y) - BandCard::kH - 10, BandCard::kW, BandCard::kH);
    if (box.getRight() > int(plot.getRight())) box.setX(int(h.x) - 14 - BandCard::kW);
    if (box.getY() < int(plot.getY())) box.setY(int(h.y) + 12);
    box = box.constrainedWithin(getLocalBounds().reduced(2));
    if (card.getBounds() != box) card.setBounds(box);
}

juce::String BandsGraph::getTooltip() {
    int b; const auto h = hitTest(getMouseXYRelative().toFloat(), b);
    if (h == Hit::Lo || h == Hit::Hi) return "Drag to move this band edge (it snaps to neighbouring bands; Shift: fine)";
    if (h == Hit::Body)
        return "Drag left/right: move the band  -  up/down: threshold (Alt: threshold only, Shift: fine)\n"
               "Mouse wheel: range (Cmd/Ctrl: ratio)\nDouble-click: bypass  -  Right-click: mode, stereo, solo, mute, delete";
    if (plot.contains(getMouseXYRelative().toFloat())) return "Double-click: create a band here (the height sets its threshold)";
    return {};
}

void BandsGraph::paint(juce::Graphics& g) {
    drawGraphBackground(g, getLocalBounds().toFloat(), 8);
    const auto cur = refs.read();
    // grid
    g.setFont(juce::FontOptions(10.0f));
    for (float f : { 20.f, 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f, 20000.f }) {
        const float x = xForFreq(f);
        g.setColour(colours::grid); g.drawVerticalLine(int(x), plot.getY(), plot.getBottom());
        g.setColour(colours::gridText);
        g.drawText(f >= 1000 ? juce::String(int(f / 1000)) + "k" : juce::String(int(f)), juce::Rectangle<float>(x - 20, plot.getBottom() + 1, 40, 14), juce::Justification::centred);
    }
    for (int idb = 0; idb >= int(kLevBottom); idb -= 10) {
        const float db = float(idb), y = yForLevel(db);
        g.setColour(colours::grid.withAlpha(idb == 0 ? 1.0f : 0.6f)); g.drawHorizontalLine(int(y), plot.getX(), plot.getRight());
        g.setColour(colours::gridText); g.drawText(juce::String(int(db)), juce::Rectangle<float>(plot.getRight() + 2, y - 7, 28, 14), juce::Justification::centredLeft);
    }
    // analyzer
    const int am = analyzerMode();
    auto spectrum = [&](const peq::ui::SpectrumAnalyzer& a) {
        juce::Path p; bool started = false;
        for (float x = plot.getX(); x <= plot.getRight(); x += 2.0f) {
            const float f0 = freqForX(x), f1 = freqForX(x + 2.0f);
            const float y = juce::jlimit(plot.getY(), plot.getBottom(), yForLevel(a.levelAt(f0, f1)));
            if (!started) { p.startNewSubPath(x, y); started = true; } else p.lineTo(x, y);
        }
        return p;
    };
    if (am & 1) { auto p = spectrum(pre); auto fill = p; fill.lineTo(plot.getRight(), plot.getBottom()); fill.lineTo(plot.getX(), plot.getBottom()); fill.closeSubPath();
                  g.setColour(colours::analyzerPre); g.fillPath(fill); }
    if (am & 2) { g.setColour(juce::Colour(0xffb8c4d4).withAlpha(0.55f)); g.strokePath(spectrum(post), juce::PathStrokeType(1.2f)); }
    if (frozen && am != 0) { g.setColour(colours::accent); g.drawText("FROZEN", plot.reduced(6).toNearestInt(), juce::Justification::topLeft); }

    // bands
    const int sel = selected();
    const float y0 = yForGain(0);
    g.setColour(colours::curve.withAlpha(0.18f)); g.drawHorizontalLine(int(y0), plot.getX(), plot.getRight());
    juce::Path total; std::vector<float> sum(size_t(plot.getWidth() / 2 + 2), 0.0f);
    for (int b = 0; b < kMaxBands; ++b) {
        const auto& s = cur.bands[size_t(b)]; if (!s.enabled) continue;
        const auto col = colours::band(b);
        const float x0 = s.loHz <= 20 ? plot.getX() : xForFreq(float(s.loHz)), x1 = s.hiHz >= 20000 ? plot.getRight() : xForFreq(float(s.hiHz));
        const bool isSel = b == sel, isHov = b == hovered;
        const float dim = s.bypass ? 0.4f : 1.0f;
        g.setColour(col.withAlpha((isSel ? 0.16f : isHov ? 0.11f : 0.07f) * dim)); g.fillRect(juce::Rectangle<float>(x0, plot.getY(), x1 - x0, plot.getHeight()));
        g.setColour(col.withAlpha(0.55f * dim));
        if (s.loHz > 20) g.fillRect(x0 - (isHov && hoverHit == Hit::Lo ? 1.5f : 0.5f), plot.getY(), isHov && hoverHit == Hit::Lo ? 3.0f : 1.0f, plot.getHeight());
        if (s.hiHz < 20000) g.fillRect(x1 - (isHov && hoverHit == Hit::Hi ? 1.5f : 0.5f), plot.getY(), isHov && hoverHit == Hit::Hi ? 3.0f : 1.0f, plot.getHeight());
        // threshold line + detection level marker
        const float yt = yForLevel(float(s.thresholdDb));
        { juce::Path tl; tl.startNewSubPath(x0, yt); tl.lineTo(x1, yt); strokeGlow(g, tl, col.withAlpha(dim), isSel ? 1.6f : 1.0f); }
        const float xc = 0.5f * (x0 + x1);
        g.setColour(col.withAlpha(0.25f * dim)); g.fillEllipse(xc - 8, yt - 8, 16, 16);
        g.setGradientFill(juce::ColourGradient(col.brighter(0.45f), xc, yt - 5, col.darker(0.15f), xc, yt + 5, false)); g.fillEllipse(xc - 5, yt - 5, 10, 10);
        const float lv = liveLevel[size_t(b)];
        if (lv > kLevBottom) { const float yl = yForLevel(lv); g.setColour(col.brighter(0.4f).withAlpha(0.9f * dim)); g.fillRect(xc - 10, yl - 1, 20.0f, 2.0f); }
        // live gain curve (band response at the current gain, including band output gain)
        const double gl = s.mute ? (cur.phase == PhaseMode::Dynamic ? -30.0 : -60.0) : (s.bypass ? 0.0 : liveGain[size_t(b)]) + s.gainDb;
        juce::Path pr; pr.startNewSubPath(plot.getX(), y0);
        int i = 0;
        for (float x = plot.getX(); x <= plot.getRight(); x += 2.0f, ++i) {
            const float db = float(bandResponseDb(s, juce::jlimit(-60.0, 30.0, gl), freqForX(x), cur.phase));
            if (size_t(i) < sum.size()) sum[size_t(i)] += db;
            pr.lineTo(x, yForGain(db));
        }
        pr.lineTo(plot.getRight(), y0); pr.closeSubPath();
        g.setGradientFill(juce::ColourGradient(col.withAlpha(0.5f * dim), 0, y0, col.withAlpha(0.12f * dim), 0, plot.getBottom(), false)); g.fillPath(pr);
        g.setColour(col.withAlpha(0.8f * dim)); g.strokePath(pr, juce::PathStrokeType(1.0f));
        // label
        juce::String lab = juce::String(b + 1) + " " + bp::kModes[int(s.mode)];
        if (s.solo) lab << " S";
        if (s.mute) lab << " M";
        if (s.bypass) lab << " (byp)";
        if (s.stereo != StereoMode::Stereo) lab << " " << bp::kStereo[int(s.stereo)];
        g.setColour(col.withAlpha(dim)); g.setFont(juce::FontOptions(11.0f, isSel ? juce::Font::bold : juce::Font::plain));
        g.drawText(lab, juce::Rectangle<float>(x0 + 3, plot.getY() + 3, std::max(30.0f, x1 - x0 - 6), 14), juce::Justification::centredLeft, true);
        g.setFont(juce::FontOptions(10.0f));
        g.drawText(juce::String(std::abs(liveGain[size_t(b)]) < 0.05f ? 0.0f : liveGain[size_t(b)], 1) + " dB", juce::Rectangle<float>(x0 + 3, plot.getY() + 17, std::max(30.0f, x1 - x0 - 6), 12), juce::Justification::centredLeft, true);
        // separate trigger range bracket
        if (s.triggerSeparate) {
            const float t0 = xForFreq(float(s.trigLoHz)), t1 = xForFreq(float(s.trigHiHz)), yb = plot.getBottom() - 6;
            g.setColour(col.withAlpha(0.9f)); juce::Path tb; tb.startNewSubPath(t0, yb - 5); tb.lineTo(t0, yb); tb.lineTo(t1, yb); tb.lineTo(t1, yb - 5);
            const float dash[] = { 4, 3 }; juce::PathStrokeType(1.2f).createDashedStroke(tb, tb, dash, 2); g.fillPath(tb);
            g.drawText("trigger", juce::Rectangle<float>(t0, yb - 17, std::max(40.0f, t1 - t0), 12), juce::Justification::centred, true);
        }
    }
    // total gain curve
    {
        int i = 0; total.startNewSubPath(plot.getX(), yForGain(sum[0]));
        for (float x = plot.getX(); x <= plot.getRight(); x += 2.0f, ++i) total.lineTo(x, yForGain(sum[size_t(std::min<size_t>(size_t(i), sum.size() - 1))]));
        strokeGlow(g, total, colours::curve.withAlpha(0.8f), 1.6f);
    }
    if (cur.bands[0].enabled + cur.bands[1].enabled + cur.bands[2].enabled + cur.bands[3].enabled + cur.bands[4].enabled + cur.bands[5].enabled == 0) {
        g.setColour(colours::gridText); g.setFont(juce::FontOptions(14.0f));
        g.drawText("Double-click to create a band - drag edges to resize, drag up/down for threshold", plot.toNearestInt(), juce::Justification::centred);
    }
}
} // namespace bands::ui
