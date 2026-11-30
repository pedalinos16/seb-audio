#include "EqCurveView.h"
#include "PeqLookAndFeel.h"
#include "../PluginProcessor.h"

namespace peq::ui {
namespace {
bool differs(double a, double b) { return a < b || a > b; }
constexpr float kFMin = 20.0f, kFMax = 20000.0f, kNodeR = 7.0f;
}

EqCurveView::EqCurveView(PeqProcessor& p) : proc(p), state(p.apvts), panel(p.apvts) {
    for (int b = 0; b < 24; ++b) refs[size_t(b)].bind(p.apvts, b);
    addChildComponent(panel);
    panel.onLayoutChange = [this] { panel.setSize(panel.getWidth(), panel.preferredHeight()); placePanel(); };
    panel.onSolo = [this](int b) { proc.soloBand = b; repaint(); };
    panel.getSolo = [this] { return proc.soloBand.load(); };
    startTimerHz(60);
}
EqCurveView::~EqCurveView() { stopTimer(); }

float EqCurveView::xForFreq(float f) const { return plot.getX() + plot.getWidth() * std::log(f / kFMin) / std::log(kFMax / kFMin); }
float EqCurveView::freqForX(float x) const { return kFMin * std::pow(kFMax / kFMin, (x - plot.getX()) / plot.getWidth()); }
float EqCurveView::yForDb(float db) const { return plot.getCentreY() - db / dbRange * plot.getHeight() * 0.5f; }
float EqCurveView::dbForY(float y) const { return (plot.getCentreY() - y) / (plot.getHeight() * 0.5f) * dbRange; }

BandParams EqCurveView::bandParams(int b) const {
    return refs[size_t(b)].read();
}
bool EqCurveView::isUsed(int b) const { return proc.uiState.getProperty("used" + juce::String(b), false); }
void EqCurveView::setUsed(int b, bool u) { proc.uiState.setProperty("used" + juce::String(b), u, nullptr); }
bool EqCurveView::isVisibleBand(int b) const { return isUsed(b) || bandParams(b).enabled; }

juce::Point<float> EqCurveView::nodePos(int b) const {
    const auto p = bandParams(b);
    const float db = hasGain(p.type) ? float(p.type == BandType::TiltShelf ? p.gainDb * 0.5 : p.gainDb) : 0.0f;
    return { xForFreq(juce::jlimit(kFMin, kFMax, float(p.freq))), yForDb(juce::jlimit(-dbRange, dbRange, db)) };
}

int EqCurveView::hitNode(juce::Point<float> pt) const {
    int best = -1; float bd = kNodeR + 4.0f;
    for (int b = 0; b < 24; ++b)
        if (isVisibleBand(b)) { const float d = nodePos(b).getDistanceFrom(pt); if (d < bd) { bd = d; best = b; } }
    return best;
}

void EqCurveView::setParam(int b, const char* what, float value) {
    if (auto* prm = state.getParameter(params::id(b, what))) prm->setValueNotifyingHost(prm->convertTo0to1(value));
}
void EqCurveView::beginGesture(int b) { for (auto w : { "freq", "gain" }) state.getParameter(params::id(b, w))->beginChangeGesture(); }
void EqCurveView::endGesture(int b) { for (auto w : { "freq", "gain" }) state.getParameter(params::id(b, w))->endChangeGesture(); }

void EqCurveView::resized() {
    plot = getLocalBounds().toFloat().withTrimmedLeft(14).withTrimmedRight(34).withTrimmedTop(6).withTrimmedBottom(18);
    curvesDirty = true; placePanel();
}

void EqCurveView::timerCallback() {
    const bool on = proc.uiState.getProperty("analyzer", true);
    proc.analyzerActive = on;
    if (on) {
        pre.update(proc.preFifo, proc.currentRate); post.update(proc.postFifo, proc.currentRate);
        scSpec.update(proc.scFifo, proc.currentRate);
    }
    for (size_t b = 0; b < 24; ++b) {
        const float o = proc.dynamicOffsetDb(int(b));
        if (std::abs(o - dynOff[b]) > 0.02f) { dynOff[b] = o; curvesDirty = true; }
    }
    for (int b = 0; b < 24; ++b) {
        const auto p = bandParams(b); const bool v = isVisibleBand(b);
        const auto& l = lastParams[size_t(b)];
        if (v != lastVis[size_t(b)] || p.enabled != l.enabled || p.type != l.type || differs(p.freq, l.freq) || differs(p.gainDb, l.gainDb) || differs(p.q, l.q)
            || p.slopeDbPerOct != l.slopeDbPerOct || p.placement != l.placement) { curvesDirty = true; lastParams[size_t(b)] = p; lastVis[size_t(b)] = v; }
    }
    if (curvesDirty) { rebuildCurves(); placePanel(); }
    panel.refreshSolo();
    repaint();
}

void EqCurveView::rebuildCurves() {
    curvesDirty = false;
    const int n = juce::jmax(2, int(plot.getWidth() / 2));
    totalDb.assign(size_t(n), 0.0f);
    for (int b = 0; b < 24; ++b) {
        bandDb[size_t(b)].clear(); dynCurve[size_t(b)].clear();
        if (!isVisibleBand(b)) continue;
        auto p = bandParams(b);
        const bool en = p.enabled; p.enabled = true;
        const float off = dynOff[size_t(b)];
        const bool dynLive = en && p.dyn.enabled && hasGain(p.type) && std::abs(off) > 0.02f;
        auto pd = p; pd.gainDb = juce::jlimit(-30.0, 30.0, p.gainDb + double(off));
        bandDb[size_t(b)].resize(size_t(n));
        if (dynLive) dynCurve[size_t(b)].resize(size_t(n));
        for (int i = 0; i < n; ++i) {
            const float f = freqForX(plot.getX() + plot.getWidth() * float(i) / float(n - 1));
            bandDb[size_t(b)][size_t(i)] = float(20.0 * std::log10(std::max(1e-9, std::abs(evalBandAnalog(p, f)))));
            float eff = bandDb[size_t(b)][size_t(i)];
            if (dynLive) eff = dynCurve[size_t(b)][size_t(i)] = float(20.0 * std::log10(std::max(1e-9, std::abs(evalBandAnalog(pd, f)))));
            if (en) totalDb[size_t(i)] += eff;
        }
    }
}

void EqCurveView::paint(juce::Graphics& g) {
    drawGraphBackground(g, getLocalBounds().toFloat(), 8.0f);
    g.saveState();
    { juce::Path clip; clip.addRoundedRectangle(getLocalBounds().toFloat().reduced(1), 8.0f); g.reduceClipRegion(clip); }
    g.setFont(juce::FontOptions(10.5f));
    // grid
    for (float f : { 20.f, 30.f, 40.f, 50.f, 60.f, 80.f, 100.f, 200.f, 300.f, 400.f, 500.f, 600.f, 800.f, 1000.f, 2000.f, 3000.f,
                     4000.f, 5000.f, 6000.f, 8000.f, 10000.f, 20000.f }) {
        const float x = xForFreq(f);
        const int fi = int(f);
        const bool major = fi == 100 || fi == 1000 || fi == 10000;
        g.setColour(major ? colours::grid.brighter(0.25f) : colours::grid);
        g.drawVerticalLine(int(x), plot.getY(), plot.getBottom());
        if (major || fi == 50 || fi == 500 || fi == 5000 || fi == 20 || fi == 200 || fi == 2000 || fi == 20000) {
            g.setColour(colours::gridText);
            g.drawText(f >= 1000 ? juce::String(int(f / 1000)) + "k" : juce::String(int(f)), int(x) - 20, int(plot.getBottom()) + 2, 40, 14,
                       juce::Justification::centred);
        }
    }
    const float step = dbRange <= 3 ? 1.0f : dbRange <= 6 ? 2.0f : dbRange <= 12 ? 3.0f : 6.0f;
    for (float d = -dbRange; d <= dbRange + 0.01f; d += step) {
        g.setColour(std::abs(d) < 0.01f ? colours::grid.brighter(0.4f) : colours::grid);
        g.drawHorizontalLine(int(yForDb(d)), plot.getX(), plot.getRight());
        g.setColour(colours::gridText);
        g.drawText((d > 0 ? "+" : "") + juce::String(int(d)), int(plot.getRight()) + 2, int(yForDb(d)) - 7, 30, 14, juce::Justification::centredLeft);
    }
    // analyzer (mapped: 0 dB spectrum at top, 90 dB span over the plot height)
    if (bool(proc.uiState.getProperty("analyzer", true))) {
        auto drawSpec = [&](SpectrumAnalyzer& a, juce::Colour c) {
            const int n = int(plot.getWidth() / 3);
            std::vector<juce::Point<float>> pts; pts.reserve(size_t(n + 1));
            for (int i = 0; i <= n; ++i) {
                const float x0 = plot.getX() + plot.getWidth() * float(i) / float(n);
                const float lv = a.levelAt(freqForX(x0), freqForX(x0 + plot.getWidth() / float(n)));
                pts.push_back({ x0, plot.getY() + juce::jlimit(0.0f, 1.0f, -lv / 90.0f) * plot.getHeight() });
            }
            juce::Path line; line.startNewSubPath(pts[0]);
            for (size_t i = 1; i + 1 < pts.size(); ++i)   // smooth with quadratic segments through midpoints
                line.quadraticTo(pts[i], (pts[i] + pts[i + 1]) * 0.5f);
            line.lineTo(pts.back());
            juce::Path fill = line; fill.lineTo(plot.getRight(), plot.getBottom()); fill.lineTo(plot.getX(), plot.getBottom()); fill.closeSubPath();
            g.setGradientFill(juce::ColourGradient(c.withMultipliedAlpha(1.6f), 0, plot.getY(), c.withAlpha(0.0f), 0, plot.getBottom(), false));
            g.fillPath(fill);
            g.setColour(c.withAlpha(juce::jmin(1.0f, c.getFloatAlpha() * 2.2f))); g.strokePath(line, juce::PathStrokeType(1.0f));
        };
        drawSpec(pre, colours::analyzerPre);
        if (bool(proc.uiState.getProperty("analyzerPost", true))) drawSpec(post, colours::analyzerPost);
        if (bool(proc.uiState.getProperty("analyzerSc", false))) drawSpec(scSpec, juce::Colour(0x40ffa040));
    }
    // band curves
    auto pathFor = [&](const std::vector<float>& v) {
        juce::Path p; const int n = int(v.size());
        for (int i = 0; i < n; ++i) {
            const float x = plot.getX() + plot.getWidth() * float(i) / float(n - 1);
            const float y = juce::jlimit(plot.getY() - 2, plot.getBottom() + 2, yForDb(v[size_t(i)]));
            if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
        }
        return p;
    };
    const int focus = dragging >= 0 ? dragging : (hovered >= 0 ? hovered : curveHover);
    for (int b = 0; b < 24; ++b) {
        if (bandDb[size_t(b)].empty()) continue;
        const bool en = bandParams(b).enabled;
        const bool hi = b == selected || b == focus;
        auto p = pathFor(bandDb[size_t(b)]);
        auto fill = p; fill.lineTo(plot.getRight(), yForDb(0)); fill.lineTo(plot.getX(), yForDb(0)); fill.closeSubPath();
        const auto c = colours::band(b);
        const float a = en ? (hi ? 0.38f : 0.18f) : 0.05f;
        juce::ColourGradient grad(c.withAlpha(a), 0, plot.getY(), c.withAlpha(a), 0, plot.getBottom(), false);
        grad.addColour(double((yForDb(0) - plot.getY()) / plot.getHeight()), c.withAlpha(0.0f));
        g.setGradientFill(grad); g.fillPath(fill);
        g.setColour(c.withAlpha(en ? (hi ? 0.95f : 0.5f) : 0.2f)); g.strokePath(p, juce::PathStrokeType(hi ? 1.6f : 1.1f));
    }
    for (size_t b = 0; b < 24; ++b) {
        if (dynCurve[b].empty()) continue;
        auto p = pathFor(dynCurve[b]);
        juce::Path dashed; const float dl[] = { 4.0f, 3.0f };
        juce::PathStrokeType(1.6f).createDashedStroke(dashed, p, dl, 2);
        g.setColour(colours::band(int(b)).withAlpha(0.9f)); g.fillPath(dashed);
    }
    if (!totalDb.empty()) {
        const auto tp = pathFor(totalDb);
        auto under = tp; under.lineTo(plot.getRight(), yForDb(0)); under.lineTo(plot.getX(), yForDb(0)); under.closeSubPath();
        g.setColour(colours::accent.withAlpha(0.06f)); g.fillPath(under);
        strokeGlow(g, tp, colours::accent, 2.0f);
        g.setColour(colours::curve.withAlpha(0.9f)); g.strokePath(tp, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // dynamic range indicators: bar from static gain to gain+range, dot at the live gain
    for (int b = 0; b < 24; ++b) {
        if (!isVisibleBand(b)) continue;
        const auto p = bandParams(b);
        if (!p.dyn.enabled || !hasGain(p.type) || std::abs(p.dyn.rangeDb) < 0.01) continue;
        const auto pos = nodePos(b);
        const float scale = p.type == BandType::TiltShelf ? 0.5f : 1.0f;
        const float y1 = yForDb(juce::jlimit(-dbRange, dbRange, float(p.gainDb + p.dyn.rangeDb) * scale));
        g.setColour(colours::band(b).withAlpha(0.6f));
        g.drawLine(pos.x, pos.y, pos.x, y1, 3.0f);
        const float yl = yForDb(juce::jlimit(-dbRange, dbRange, float(p.gainDb + double(dynOff[size_t(b)])) * scale));
        g.setColour(juce::Colours::white); g.fillEllipse(pos.x - 3.0f, yl - 3.0f, 6.0f, 6.0f);
    }
    // band solo: shade the audible range
    if (const int sb = proc.soloBand.load(); sb >= 0 && sb < 24) {
        const auto p = bandParams(sb);
        double lo = 10, hi = 30000;
        if (p.type == BandType::Bell || p.type == BandType::Notch || p.type == BandType::BandPass) {
            const double bw = std::asinh(1.0 / (2.0 * std::max(0.1, p.q))) * 2.0 / std::log(2.0);   // octaves
            lo = p.freq * std::pow(2.0, -bw / 2); hi = p.freq * std::pow(2.0, bw / 2);
        } else if (p.type == BandType::LowShelf || p.type == BandType::LowCut) hi = p.freq;
        else if (p.type == BandType::HighShelf || p.type == BandType::HighCut) lo = p.freq;
        const float x0 = xForFreq(float(lo)), x1 = xForFreq(float(hi));
        g.setColour(colours::band(sb).withAlpha(0.10f)); g.fillRect(juce::Rectangle<float>(x0, plot.getY(), x1 - x0, plot.getHeight()));
        g.setColour(colours::band(sb).withAlpha(0.85f)); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        g.drawText("SOLO " + juce::String(sb + 1), juce::Rectangle<float>(x0 + 4, plot.getY() + 4, std::max(70.0f, x1 - x0 - 8), 16), juce::Justification::centredLeft, false);
    }
    // nodes
    for (int b = 0; b < 24; ++b) {
        if (!isVisibleBand(b)) continue;
        const auto pos = nodePos(b); const bool en = bandParams(b).enabled;
        const auto c = colours::band(b);
        const bool hi = b == hovered || b == selected || b == dragging;
        const float r = kNodeR + (hi ? 2.0f : 0.0f);
        if (hi) { // halo whose size follows the bandwidth (1/Q)
            const float halo = r + 6.0f + 10.0f / std::sqrt(float(bandParams(b).q));
            g.setColour(c.withAlpha(0.14f)); g.fillEllipse(pos.x - halo, pos.y - halo, 2 * halo, 2 * halo);
            g.setColour(c.withAlpha(0.45f)); g.drawEllipse(pos.x - halo, pos.y - halo, 2 * halo, 2 * halo, 1.0f);
        }
        g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillEllipse(pos.x - r + 1, pos.y - r + 2, 2 * r, 2 * r);
        if (en) { g.setColour(c.withAlpha(0.22f)); g.fillEllipse(pos.x - r - 4, pos.y - r - 4, 2 * r + 8, 2 * r + 8); }
        const auto fc = en ? c : c.withSaturation(0.1f).withAlpha(0.6f);
        g.setGradientFill(juce::ColourGradient(fc.brighter(0.45f), pos.x, pos.y - r, fc.darker(0.15f), pos.x, pos.y + r, false));
        g.fillEllipse(pos.x - r, pos.y - r, 2 * r, 2 * r);
        g.setColour(b == selected ? juce::Colours::white : c.brighter(0.5f).withAlpha(0.8f));
        g.drawEllipse(pos.x - r, pos.y - r, 2 * r, 2 * r, b == selected ? 2.0f : 1.0f);
        g.setColour(colours::bg); g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        g.drawText(juce::String(b + 1), juce::Rectangle<float>(pos.x - r, pos.y - r, 2 * r, 2 * r), juce::Justification::centred);
    }
    // hover label
    const int lb = dragging >= 0 ? dragging : hovered;
    if (lb >= 0) {
        const auto p = bandParams(lb);
        juce::String t = params::freqToText(float(p.freq));
        if (hasGain(p.type)) t << "  " << params::gainToText(float(p.gainDb));
        if (p.dyn.enabled && hasGain(p.type)) t << "  dyn " << params::gainToText(dynOff[size_t(lb)]);
        t << "  Q " << params::qToText(float(p.q));
        const auto pos = nodePos(lb);
        juce::Rectangle<float> box(pos.x + 16, pos.y - 30, 14.0f + 6.4f * float(t.length()), 22);
        if (box.getRight() > plot.getRight()) box.setX(pos.x - 12 - box.getWidth());
        if (box.getY() < plot.getY()) box.setY(pos.y + 10);
        g.setColour(colours::panel.withAlpha(0.95f)); g.fillRoundedRectangle(box, 5);
        g.setColour(colours::band(lb).withAlpha(0.6f)); g.drawRoundedRectangle(box, 5, 1.0f);
        g.setColour(colours::curve); g.setFont(juce::FontOptions(11.5f));
        g.drawText(t, box, juce::Justification::centred);
    }
    g.restoreState();
}

void EqCurveView::placePanel() {
    panel.setBand(selected);
    if (selected < 0) return;
    // docked at the bottom centre; flips to the top when the selected node would be covered
    const auto pos = nodePos(selected);
    const int pw = juce::jmin(600, getWidth() - 16), ph = panel.preferredHeight();
    panel.setSize(pw, ph);
    const int x = (getWidth() - pw) / 2;
    int y = int(plot.getBottom()) - ph - 8;
    if (juce::Rectangle<int>(x, y, pw, ph).expanded(14).contains(pos.toInt())) y = int(plot.getY()) + 8;
    panel.setTopLeftPosition(x, y);
}

int EqCurveView::hitCurve(juce::Point<float> pt) const {
    if (!plot.contains(pt)) return -1;
    const int n = int(totalDb.size()); if (n < 2) return -1;
    const int i = juce::jlimit(0, n - 1, int((pt.x - plot.getX()) / plot.getWidth() * float(n - 1) + 0.5f));
    int best = -1; float bd = 6.0f;
    for (int b = 0; b < 24; ++b) {
        const auto& v = bandDb[size_t(b)];
        if (v.empty() || std::abs(v[size_t(i)]) < 0.05f) continue;   // ignore flat parts
        const float d = std::abs(yForDb(v[size_t(i)]) - pt.y);
        if (d < bd) { bd = d; best = b; }
    }
    return best;
}

void EqCurveView::mouseMove(const juce::MouseEvent& e) {
    const int h = hitNode(e.position);
    const int c = h < 0 ? hitCurve(e.position) : -1;
    if (h != hovered || c != curveHover) { hovered = h; curveHover = c; repaint(); }
    setMouseCursor(h >= 0 ? juce::MouseCursor::DraggingHandCursor : (c >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::CrosshairCursor));
}
void EqCurveView::mouseExit(const juce::MouseEvent&) { hovered = -1; curveHover = -1; repaint(); }

int EqCurveView::createBand(juce::Point<float> at) {
    for (int b = 0; b < 24; ++b) {
        if (isVisibleBand(b)) continue;
        setUsed(b, true);
        for (auto w : { "type", "q", "slope", "place", "freq", "gain", "on", "dyn" }) state.getParameter(params::id(b, w))->beginChangeGesture();
        setParam(b, "type", 0.0f); setParam(b, "q", 1.0f); setParam(b, "slope", 1.0f); setParam(b, "place", 0.0f); setParam(b, "dyn", 0.0f);
        setParam(b, "freq", juce::jlimit(10.0f, 30000.0f, freqForX(at.x)));
        setParam(b, "gain", juce::jlimit(-30.0f, 30.0f, dbForY(at.y)));
        setParam(b, "on", 1.0f);
        for (auto w : { "type", "q", "slope", "place", "freq", "gain", "on", "dyn" }) state.getParameter(params::id(b, w))->endChangeGesture();
        selected = b; curvesDirty = true; placePanel();
        return b;
    }
    return -1;
}

void EqCurveView::mouseDown(const juce::MouseEvent& e) {
    int h = hitNode(e.position);
    if (h < 0 && curveHover >= 0 && !e.mods.isPopupMenu()) h = curveHover;   // clicking a band's curve selects it
    if (h < 0) {
        selected = -1; placePanel(); repaint();
        pendingCreate = plot.contains(e.position) && !e.mods.isPopupMenu(); downPos = e.position;
        return;
    }
    if (e.mods.isAltDown() && e.mods.isShiftDown()) {   // temporary solo while the mouse is held (drag moves it)
        selected = h; placePanel(); tempSolo = true; proc.soloBand = h; panel.refreshSolo();
        dragging = h; dragStart = e.position;
        const auto p = bandParams(h); dragF0 = float(p.freq); dragG0 = float(p.gainDb);
        beginGesture(h); repaint(); return;
    }
    if (e.mods.isAltDown()) { // delete band
        if (proc.soloBand.load() == h) proc.soloBand = -1;
        setParam(h, "on", 0.0f); setUsed(h, false);
        if (selected == h) selected = -1;
        curvesDirty = true; placePanel(); return;
    }
    selected = h; placePanel();
    if (e.mods.isPopupMenu()) { showMenu(h); return; }
    dragging = h; dragStart = e.position;
    const auto p = bandParams(h); dragF0 = float(p.freq); dragG0 = float(p.gainDb);
    beginGesture(h);
}

void EqCurveView::mouseDrag(const juce::MouseEvent& e) {
    if (pendingCreate && e.position.getDistanceFrom(downPos) > 4.0f) {   // click + drag on empty area creates a band
        pendingCreate = false;
        const int b = createBand(downPos);
        if (b >= 0) { dragging = b; dragStart = downPos; const auto p = bandParams(b); dragF0 = float(p.freq); dragG0 = float(p.gainDb); beginGesture(b); }
    }
    if (dragging < 0) return;
    const float fine = e.mods.isShiftDown() ? 0.1f : 1.0f;
    const auto d = (e.position - dragStart) * fine;
    const float f = juce::jlimit(10.0f, 30000.0f, freqForX(xForFreq(dragF0) + d.x));
    setParam(dragging, "freq", f);
    const auto p = bandParams(dragging);
    if (hasGain(p.type)) {
        const float scale = p.type == BandType::TiltShelf ? 2.0f : 1.0f;
        const float g = juce::jlimit(-30.0f, 30.0f, dragG0 - d.y / (plot.getHeight() * 0.5f) * dbRange * scale);
        setParam(dragging, "gain", g);
    }
}

void EqCurveView::mouseUp(const juce::MouseEvent&) {
    pendingCreate = false;
    if (tempSolo) { tempSolo = false; proc.soloBand = -1; panel.refreshSolo(); repaint(); }
    if (dragging >= 0) endGesture(dragging);
    dragging = -1;
}

void EqCurveView::mouseDoubleClick(const juce::MouseEvent& e) {
    const int h = hitNode(e.position);
    if (h >= 0) { setParam(h, "on", bandParams(h).enabled ? 0.0f : 1.0f); setUsed(h, true); return; }
    if (!plot.contains(e.position)) return;
    createBand(e.position);
}

void EqCurveView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const int h = hitNode(e.position);
    if (h < 0) return;
    auto* prm = state.getParameter(params::id(h, "q"));
    const float q = float(bandParams(h).q);
    const float factor = std::exp((w.isReversed ? -w.deltaY : w.deltaY) * (e.mods.isShiftDown() ? 0.3f : 1.5f));
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(juce::jlimit(0.025f, 40.0f, q * factor)));
    prm->endChangeGesture();
}

void EqCurveView::showMenu(int b) {
    juce::PopupMenu m, types, slopes, places;
    const auto p = bandParams(b);
    for (int i = 0; i < params::kTypeNames.size(); ++i) types.addItem(100 + i, params::kTypeNames[i], true, int(p.type) == i);
    int si = 0; for (int i = 0; i < 8; ++i) if (params::kSlopes[i] == p.slopeDbPerOct) si = i;
    for (int i = 0; i < params::kSlopeNames.size(); ++i) slopes.addItem(200 + i, params::kSlopeNames[i], true, si == i);
    for (int i = 0; i < params::kPlaceNames.size(); ++i) places.addItem(300 + i, params::kPlaceNames[i], true, int(p.placement) == i);
    m.addSectionHeader("Band " + juce::String(b + 1));
    m.addSubMenu("Type", types); m.addSubMenu("Slope", slopes); m.addSubMenu("Stereo", places);
    m.addItem(1, p.enabled ? "Disable" : "Enable"); m.addItem(2, "Delete");
    juce::Component::SafePointer<EqCurveView> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [safe, b](int r) {
        if (!safe || r == 0) return;
        auto& v = *safe;
        if (r == 1) v.setParam(b, "on", v.bandParams(b).enabled ? 0.0f : 1.0f);
        else if (r == 2) { v.setParam(b, "on", 0.0f); v.setUsed(b, false); v.selected = -1; v.placePanel(); }
        else if (r >= 300) v.setParam(b, "place", float(r - 300));
        else if (r >= 200) v.setParam(b, "slope", float(r - 200));
        else if (r >= 100) v.setParam(b, "type", float(r - 100));
        v.curvesDirty = true;
    });
}
} // namespace peq::ui
