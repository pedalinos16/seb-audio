#include "PressViews.h"
#include "../PressProcessor.h"
#include "gui/PeqLookAndFeel.h"
#include "dsp/AnalogPrototype.h"

namespace press::ui {
using namespace peq::ui;
namespace pp = press::params;

// ------------------------------------------------------------------ knee
KneeView::KneeView(PressProcessor& p) : proc(p) { refs.bind(p.apvts); }
void KneeView::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawGraphBackground(g, r, 8);
    const auto plot = r.reduced(26, 12).withTrimmedBottom(8);
    auto X = [&](double db) { return float(plot.getX() + plot.getWidth() * (db + 60.0) / 60.0); };
    auto Y = [&](double db) { return float(plot.getBottom() - plot.getHeight() * (db + 60.0) / 60.0); };
    g.setFont(juce::FontOptions(9.5f));
    for (int d = -60; d <= 0; d += 12) {
        g.setColour(colours::grid); g.drawVerticalLine(int(X(d)), plot.getY(), plot.getBottom()); g.drawHorizontalLine(int(Y(d)), plot.getX(), plot.getRight());
        g.setColour(colours::gridText);
        g.drawText(juce::String(d), juce::Rectangle<float>(X(d) - 12, plot.getBottom() + 1, 24, 10), juce::Justification::centred);
        g.drawText(juce::String(d), juce::Rectangle<float>(plot.getX() - 22, Y(d) - 5, 20, 10), juce::Justification::centredRight);
    }
    g.setColour(colours::grid.brighter(0.2f)); g.drawLine(X(-60), Y(-60), X(0), Y(0), 1.0f);
    const auto p = refs.read();
    juce::Path c; bool st = false;
    for (double L = -60; L <= 0.001; L += 0.25) {
        const double out = L + staticGain(p, L) + p.makeupDb;
        const float x = X(L), y = juce::jlimit(plot.getY(), plot.getBottom(), Y(out));
        if (!st) { c.startNewSubPath(x, y); st = true; } else c.lineTo(x, y);
    }
    { auto under = c; under.lineTo(plot.getRight(), plot.getBottom()); under.lineTo(plot.getX(), plot.getBottom()); under.closeSubPath();
      g.setGradientFill(juce::ColourGradient(juce::Colour(0xff8be37a).withAlpha(0.16f), 0, plot.getY(), juce::Colour(0xff8be37a).withAlpha(0.0f), 0, plot.getBottom(), false)); g.fillPath(under); }
    strokeGlow(g, c, juce::Colour(0xff8be37a), 2.0f);
    // threshold marker
    g.setColour(juce::Colour(0xff8be37a).withAlpha(0.45f)); g.drawVerticalLine(int(X(p.thresholdDb)), plot.getY(), plot.getBottom());
    // live dot
    const double L = proc.engine.dotLevelDb.load(), gn = proc.engine.dotGainDb.load();
    if (L > -60) {
        const float x = X(std::min(0.0, L)), y = juce::jlimit(plot.getY(), plot.getBottom(), Y(L + gn + p.makeupDb));
        g.setColour(juce::Colour(0xffffb44d).withAlpha(0.3f)); g.fillEllipse(x - 9, y - 9, 18, 18);
        g.setColour(juce::Colour(0xffffb44d)); g.fillEllipse(x - 5, y - 5, 10, 10);
        g.setColour(juce::Colours::white.withAlpha(0.8f)); g.drawEllipse(x - 5, y - 5, 10, 10, 1.0f);
    }
}

// ------------------------------------------------------------------ history
void HistoryView::pull() {
    auto& e = proc.engine;
    const int w = e.histWrite.load(std::memory_order_acquire);
    if (w - lastRead > press::PressEngine::kHist) lastRead = w - press::PressEngine::kHist;
    for (; lastRead < w; ++lastRead) { const auto& h = e.hist[size_t(lastRead % press::PressEngine::kHist)]; pts[size_t(head)] = { h.in, h.out, h.gr }; head = (head + 1) % int(pts.size()); }
}
void HistoryView::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawGraphBackground(g, r, 8);
    const auto plot = r.reduced(6).withTrimmedRight(28);
    const float range = 60.0f;
    auto Y = [&](float db) { return plot.getY() + plot.getHeight() * juce::jlimit(0.0f, 1.0f, -db / range); };
    g.setFont(juce::FontOptions(9.5f));
    for (int d = 0; d >= -int(range); d -= 10) { g.setColour(colours::grid); g.drawHorizontalLine(int(Y(float(d))), plot.getX(), plot.getRight());
        g.setColour(colours::gridText); g.drawText(juce::String(d), juce::Rectangle<float>(plot.getRight() + 2, Y(float(d)) - 6, 26, 12), juce::Justification::centredLeft); }
    const int N = int(pts.size()); const float dx = plot.getWidth() / float(N);
    auto at = [&](int k) -> const P& { return pts[size_t((head + k) % N)]; };
    juce::Path in, out, gr; in.startNewSubPath(plot.getX(), plot.getBottom()); gr.startNewSubPath(plot.getX(), plot.getY());
    for (int k = 0; k < N; ++k) { const float x = plot.getX() + k * dx; in.lineTo(x, Y(at(k).in)); gr.lineTo(x, Y(at(k).gr)); if (k == 0) out.startNewSubPath(x, Y(at(k).out)); else out.lineTo(x, Y(at(k).out)); }
    in.lineTo(plot.getRight(), plot.getBottom()); in.closeSubPath(); gr.lineTo(plot.getRight(), plot.getY()); gr.closeSubPath();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4a525f), 0, plot.getY(), juce::Colour(0xff2c323c), 0, plot.getBottom(), false)); g.fillPath(in);
    g.setColour(juce::Colours::white.withAlpha(0.85f)); g.strokePath(out, juce::PathStrokeType(1.1f));
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff8be37a).withAlpha(0.75f), 0, plot.getY(), juce::Colour(0xff8be37a).withAlpha(0.25f), 0, plot.getY() + plot.getHeight() * 0.4f, false)); g.fillPath(gr);
    strokeGlow(g, gr, juce::Colour(0xff8be37a), 1.0f);
}

// ------------------------------------------------------------------ side-chain meter
void ScMeter::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat().reduced(4); const float s = std::min(r.getWidth(), r.getHeight());
    const auto c = r.withSizeKeepingCentre(s, s);
    const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
    juce::Path bg; bg.addCentredArc(c.getCentreX(), c.getCentreY(), s * 0.42f, s * 0.42f, 0, a0, a1, true);
    g.setColour(juce::Colours::black.withAlpha(0.5f)); g.strokePath(bg, juce::PathStrokeType(6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const float t = juce::jlimit(0.0f, 1.0f, (level + 60.0f) / 60.0f);
    juce::Path v; v.addCentredArc(c.getCentreX(), c.getCentreY(), s * 0.42f, s * 0.42f, 0, a0, a0 + t * (a1 - a0), true);
    g.setColour(level > -3 ? juce::Colour(0xffff5a4f) : juce::Colour(0xff7ee081));
    g.strokePath(v, juce::PathStrokeType(6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.0f));
    g.drawText("SC", c.withTrimmedBottom(s * 0.3f), juce::Justification::centred);
    g.setColour(colours::curve); g.drawText(level < -89 ? juce::String("-inf") : juce::String(level, 1), c.withTrimmedTop(s * 0.3f), juce::Justification::centred);
    (void)proc;
}

// ------------------------------------------------------------------ side-chain EQ
ScEqView::ScEqView(PressProcessor& p) : proc(p) { refs.bind(p.apvts); }
float ScEqView::xFor(double f) const { const auto r = getLocalBounds().toFloat().reduced(8); return float(r.getX() + r.getWidth() * std::log(f / 20.0) / std::log(1000.0)); }
double ScEqView::fFor(float x) const { const auto r = getLocalBounds().toFloat().reduced(8); return 20.0 * std::pow(1000.0, juce::jlimit(0.0, 1.0, double((x - r.getX()) / r.getWidth()))); }
float ScEqView::yFor(double db) const { const auto r = getLocalBounds().toFloat().reduced(8); return float(r.getCentreY() - db / 30.0 * r.getHeight() * 0.5); }
double ScEqView::dbFor(float y) const { const auto r = getLocalBounds().toFloat().reduced(8); return (r.getCentreY() - y) / (r.getHeight() * 0.5) * 30.0; }

double ScEqView::responseDb(const ScBand& b, double f) {
    if (!b.enabled || b.type == ScType::AllPass) return 0.0;
    peq::BandParams p; p.freq = b.freq; p.gainDb = b.gainDb; p.q = b.q; p.slopeDbPerOct = b.slope;
    double mul = 1.0;
    if (b.type == ScType::BrickLow || b.type == ScType::BrickHigh) { p.type = b.type == ScType::BrickLow ? peq::BandType::LowCut : peq::BandType::HighCut; p.slopeDbPerOct = 96; p.q = 0.7071; mul = 2.0; }
    else p.type = peq::BandType(int(b.type));
    return mul * 20.0 * std::log10(std::abs(peq::evalBandAnalog(p, f)) + 1e-12);
}
juce::Point<float> ScEqView::nodePos(const ScBand& b) const {
    const bool gainType = b.type == ScType::Bell || b.type == ScType::LowShelf || b.type == ScType::HighShelf || b.type == ScType::TiltShelf;
    return { xFor(b.freq), yFor(gainType ? b.gainDb : 0.0) };
}
int ScEqView::hit(juce::Point<float> pt) const {
    const auto p = refs.read();
    for (int b = 0; b < kScBands; ++b) if (p.sc[size_t(b)].enabled && nodePos(p.sc[size_t(b)]).getDistanceFrom(pt) < 9) return b;
    return -1;
}
float ScEqView::getP(int b, const char* what) const { auto* q = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(pp::scId(b, what))); return q->convertFrom0to1(q->getValue()); }
void ScEqView::setP(int b, const char* what, float v) { auto* q = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(pp::scId(b, what))); q->setValueNotifyingHost(q->convertTo0to1(v)); }

void ScEqView::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat().reduced(8);
    drawGraphBackground(g, getLocalBounds().toFloat(), 8);
    g.setFont(juce::FontOptions(9.5f));
    for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 }) {
        g.setColour(colours::grid); g.drawVerticalLine(int(xFor(f)), r.getY(), r.getBottom());
        g.setColour(colours::gridText); g.drawText(f >= 1000 ? juce::String(int(f / 1000)) + "k" : juce::String(int(f)), juce::Rectangle<float>(xFor(f) - 15, r.getBottom() - 12, 30, 12), juce::Justification::centred);
    }
    for (int d = -24; d <= 24; d += 12) { g.setColour(colours::grid.withAlpha(d == 0 ? 1.0f : 0.5f)); g.drawHorizontalLine(int(yFor(d)), r.getX(), r.getRight()); }
    const auto p = refs.read();
    juce::Path c; bool started = false;
    for (float x = r.getX(); x <= r.getRight(); x += 2) {
        double db = 0; const double f = fFor(x);
        for (const auto& b : p.sc) db += responseDb(b, f);
        const float y = juce::jlimit(r.getY(), r.getBottom(), yFor(db));
        if (!started) { c.startNewSubPath(x, y); started = true; } else c.lineTo(x, y);
    }
    g.setColour(juce::Colour(0xff7ee081)); g.strokePath(c, juce::PathStrokeType(2.0f));
    for (int b = 0; b < kScBands; ++b) {
        const auto& s = p.sc[size_t(b)]; if (!s.enabled) continue;
        const auto pt = nodePos(s); const auto col = colours::band(b);
        g.setColour(col); g.fillEllipse(pt.x - 6, pt.y - 6, 12, 12);
        g.setColour(colours::bg); g.drawText(juce::String(b + 1), juce::Rectangle<float>(pt.x - 6, pt.y - 6, 12, 12), juce::Justification::centred);
        if (s.placement != peq::StereoPlacement::Stereo) { g.setColour(col); g.drawText(s.placement == peq::StereoPlacement::Mid ? "M" : "S", juce::Rectangle<float>(pt.x + 7, pt.y - 14, 12, 12), juce::Justification::centredLeft); }
    }
    g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.5f));
    g.drawText("SIDE-CHAIN EQ  -  double-click: add, drag: freq/gain, wheel: Q, right-click: type", r.reduced(4).toNearestInt(), juce::Justification::topLeft);
}

void ScEqView::mouseDown(const juce::MouseEvent& e) {
    drag = hit(e.position);
    if (drag < 0) return;
    if (e.mods.isPopupMenu()) { menu(drag); drag = -1; return; }
    start = e.position; f0 = getP(drag, "freq"); g0 = getP(drag, "gain");
    proc.undo.beginNewTransaction();
    for (auto id : { "freq", "gain" }) if (auto* q = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(pp::scId(drag, id)))) { q->beginChangeGesture(); gestures.push_back(q); }
}
void ScEqView::mouseDrag(const juce::MouseEvent& e) {
    if (drag < 0) return;
    const float fine = e.mods.isShiftDown() ? 0.2f : 1.0f;
    const double x = xFor(f0) + (e.position.x - start.x) * fine, y = yFor(g0) + (e.position.y - start.y) * fine;
    setP(drag, "freq", float(juce::jlimit(10.0, 30000.0, fFor(float(x))))); setP(drag, "gain", float(juce::jlimit(-30.0, 30.0, dbFor(float(y)))));
    repaint();
}
void ScEqView::mouseUp(const juce::MouseEvent&) { for (auto* q : gestures) q->endChangeGesture(); gestures.clear(); drag = -1; }
void ScEqView::mouseDoubleClick(const juce::MouseEvent& e) {
    const int b = hit(e.position);
    proc.undo.beginNewTransaction();
    if (b >= 0) { setP(b, "on", 0.0f); repaint(); return; }
    const auto p = refs.read();
    for (int k = 0; k < kScBands; ++k) if (!p.sc[size_t(k)].enabled) {
        const double f = fFor(e.position.x);
        setP(k, "type", f < 60 ? 3.0f : f > 12000 ? 4.0f : 0.0f); setP(k, "freq", float(f)); setP(k, "gain", float(juce::jlimit(-30.0, 30.0, dbFor(e.position.y))));
        setP(k, "q", 1.0f); setP(k, "on", 1.0f); break;
    }
    repaint();
}
void ScEqView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const int b = hit(e.position); if (b < 0) return;
    proc.undo.beginNewTransaction();
    setP(b, "q", juce::jlimit(0.1f, 30.0f, getP(b, "q") * std::pow(1.15f, w.deltaY > 0 ? 1.0f : -1.0f))); repaint();
}
void ScEqView::menu(int b) {
    juce::PopupMenu m, types, slopes, place;
    const int ty = int(getP(b, "type")), sl = int(getP(b, "slope")), pl = int(getP(b, "place"));
    for (int i = 0; i < pp::kScTypeNames.size(); ++i) types.addItem(100 + i, pp::kScTypeNames[i], true, i == ty);
    for (int i = 0; i < 8; ++i) slopes.addItem(200 + i, juce::String(pp::kScSlopes[i]) + " dB/oct", true, i == sl);
    for (int i = 0; i < 3; ++i) place.addItem(300 + i, pp::kScPlaceNames[i], true, i == pl);
    m.addSectionHeader("SC EQ band " + juce::String(b + 1)); m.addSubMenu("Type", types); m.addSubMenu("Slope", slopes); m.addSubMenu("Placement", place);
    m.addSeparator(); m.addItem(1, "Delete");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [this, b](int r) {
        if (r == 0) return;
        proc.undo.beginNewTransaction();
        if (r >= 300) setP(b, "place", float(r - 300)); else if (r >= 200) setP(b, "slope", float(r - 200)); else if (r >= 100) setP(b, "type", float(r - 100));
        else if (r == 1) setP(b, "on", 0.0f);
        repaint();
    });
}
} // namespace press::ui
