#include "CalmGraph.h"
#include "gui/PeqLookAndFeel.h"
#include "../CalmProcessor.h"
using calm::CalmEngine;

namespace calm::ui {
using namespace peq::ui;
namespace { const juce::Colour kRed { 0xff6fe3c1 }, kIn { 0xff8a93a3 }; constexpr float kNodeR = 7.0f; }

CalmGraph::CalmGraph(CalmProcessor& p) : proc(p) { refs.bind(p.apvts); inDb.fill(-120); startTimerHz(60); }

float CalmGraph::xForFreq(float f) const { return plot.getX() + plot.getWidth() * std::log(f / 20.0f) / std::log(1000.0f); }
float CalmGraph::freqForX(float x) const { return 20.0f * std::pow(1000.0f, (x - plot.getX()) / plot.getWidth()); }
float CalmGraph::yForSens(float db) const { return plot.getCentreY() - db / kSensRange * plot.getHeight() * 0.5f; }
float CalmGraph::sensForY(float y) const { return (plot.getCentreY() - y) / (plot.getHeight() * 0.5f) * kSensRange; }

void CalmGraph::resized() { plot = getLocalBounds().toFloat().reduced(4).withTrimmedBottom(14).withTrimmedRight(26); }

void CalmGraph::timerCallback() {
    SpectrumFrame f; bool any = false;
    while (proc.engine.display.pop(f)) any = true, std::copy(std::begin(f.reductionDb), std::end(f.reductionDb), redDb.begin()),
        std::transform(std::begin(f.inputDb), std::end(f.inputDb), inDb.begin(), inDb.begin(), [](float n, float o) { return n > o ? n : o - 1.0f; });
    if (!any) for (auto& v : inDb) v -= 0.5f;
    repaint();
}

juce::Point<float> CalmGraph::nodePos(int b) const {
    const auto& r = refs.bands[b];
    const int type = int(r.type->load());
    const bool gainType = type == 0 || type == 1 || type == 2 || type == 7;
    return { xForFreq(juce::jlimit(20.0f, 20000.0f, r.freq->load())), yForSens(gainType ? juce::jlimit(-kSensRange, kSensRange, r.sens->load()) : 0.0f) };
}

int CalmGraph::hitNode(juce::Point<float> pt) const {
    int best = -1; float bd = kNodeR + 5;
    for (int b = 0; b < kNumWeightBands; ++b) { const float d = nodePos(b).getDistanceFrom(pt); if (d < bd) { bd = d; best = b; } }
    return best;
}

void CalmGraph::setParam(int b, const char* what, float v) {
    if (auto* p = proc.apvts.getParameter(params::bandId(b, what))) p->setValueNotifyingHost(p->convertTo0to1(v));
}

void CalmGraph::paint(juce::Graphics& g) {
    drawGraphBackground(g, getLocalBounds().toFloat(), 8.0f);
    g.setFont(juce::FontOptions(10.0f));
    for (float f : { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f }) {
        g.setColour(colours::grid); g.drawVerticalLine(int(xForFreq(f)), plot.getY(), plot.getBottom());
        g.setColour(colours::gridText);
        g.drawText(f >= 1000 ? juce::String(int(f / 1000)) + "k" : juce::String(int(f)), int(xForFreq(f)) - 15, int(plot.getBottom()) + 1, 30, 12, juce::Justification::centred);
    }
    g.setColour(colours::grid.brighter(0.3f)); g.drawHorizontalLine(int(plot.getCentreY()), plot.getX(), plot.getRight());
    // input spectrum
    const params::Refs& r = refs; juce::ignoreUnused(r);
    auto xAt = [&](int p) { return plot.getX() + plot.getWidth() * (float(p) + 0.5f) / kDisplayPoints; };
    juce::Path spec; spec.startNewSubPath(plot.getX(), plot.getBottom());
    for (int p = 0; p < kDisplayPoints; ++p) spec.lineTo(xAt(p), plot.getY() + juce::jlimit(0.0f, 1.0f, (-inDb[size_t(p)] + 4.5f * std::log2((20.0f * std::pow(1000.0f, (p + 0.5f) / kDisplayPoints)) / 1000.0f)) / 90.0f) * plot.getHeight());
    spec.lineTo(plot.getRight(), plot.getBottom()); spec.closeSubPath();
    g.setGradientFill(juce::ColourGradient(kIn.withAlpha(0.35f), 0, plot.getY(), kIn.withAlpha(0.03f), 0, plot.getBottom(), false));
    g.fillPath(spec);
    // frozen notches (static), grey, hanging from the centre line
    {
        const auto PF = refs.read(); bool any = false; for (const auto& z : PF.freeze) any |= z.enabled;
        if (any) {
            juce::Path fz; fz.startNewSubPath(plot.getX(), plot.getCentreY());
            const int nn = int(plot.getWidth() / 2);
            for (int i = 0; i <= nn; ++i) {
                const float x = plot.getX() + plot.getWidth() * float(i) / float(nn), f = freqForX(x);
                double a = 0; for (const auto& z : PF.freeze) if (z.enabled) a -= 20 * std::log10(std::max(1e-6, std::abs(peq::evalBandAnalog(z, f))));
                fz.lineTo(x, plot.getCentreY() + juce::jlimit(0.0f, 1.0f, float(a) / 24.0f) * plot.getHeight() * 0.5f);
            }
            fz.lineTo(plot.getRight(), plot.getCentreY()); fz.closeSubPath();
            g.setColour(juce::Colours::lightgrey.withAlpha(0.35f)); g.fillPath(fz);
            g.setColour(juce::Colours::lightgrey.withAlpha(0.8f)); g.strokePath(fz, juce::PathStrokeType(1.0f));
        }
    }
    // live reduction, hanging from the centre line (scaled: 24 dB = half height)
    juce::Path red; red.startNewSubPath(plot.getX(), plot.getCentreY());
    for (int p = 0; p < kDisplayPoints; ++p) red.lineTo(xAt(p), plot.getCentreY() + juce::jlimit(0.0f, 1.0f, redDb[size_t(p)] / 24.0f) * plot.getHeight() * 0.5f);
    red.lineTo(plot.getRight(), plot.getCentreY()); red.closeSubPath();
    g.setGradientFill(juce::ColourGradient(kRed.withAlpha(0.65f), 0, plot.getCentreY(), kRed.withAlpha(0.15f), 0, plot.getBottom(), false)); g.fillPath(red);
    strokeGlow(g, red, kRed, 1.0f);
    // assistant: harshness / reduction read-out + one concrete suggestion
    {
        auto& e = proc.engine;
        const float harsh = e.meterHarshDb.load(), avg = e.meterAvgRedDb.load(), maxHz = e.meterMaxRedHz.load(), low = e.meterLowRedDb.load(),
                    voiced = e.meterVoiced.load(), maxRed = e.meterMaxReductionDb.load();
        const auto P2 = refs.read();
        juce::String tip;
        if (maxRed >= float(P2.maxCutDb) - 0.5f && maxRed > 1.0f) tip = "Max Cut reached - raise Max Cut or lower Depth";
        else if (avg > 4.0f) tip = "Heavy processing - lower Depth or blend with Mix";
        else if (voiced > 0.6f && P2.harmonicProtect < 0.2 && avg > 0.5f) tip = "Pitched source - try Harmonic Protect";
        else if (low > 2.0f && P2.detail > 6.0) tip = "Strong low-end cuts - try a negative low Detail tilt";
        else if (harsh > 1.5f && avg < 0.3f) tip = "Harshness 2-8 kHz untreated - raise Depth or boost the curve there";
        else if (avg < 0.1f && harsh <= 1.5f) tip = "Clean signal - little to do";
        else tip = "Balanced";
        juce::String line1 = "Harshness " + juce::String(harsh, 1) + " dB   Avg cut " + juce::String(avg, 1) + " dB";
        if (maxHz > 0) line1 << "   Max at " << (maxHz >= 1000 ? juce::String(maxHz / 1000, 1) + " kHz" : juce::String(int(maxHz)) + " Hz");
        juce::Rectangle<float> box(plot.getX() + 6, plot.getY() + 6, 330, 36);
        g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRoundedRectangle(box, 6);
        g.setColour(juce::Colours::white.withAlpha(0.07f)); g.drawRoundedRectangle(box, 6, 1.0f);
        g.setColour(colours::curve.withAlpha(0.9f)); g.setFont(juce::FontOptions(11.0f));
        g.drawText(line1, box.withHeight(18).reduced(8, 0), juce::Justification::centredLeft);
        g.setColour(juce::Colour(0xffffe066)); g.drawText(tip, box.withTrimmedTop(17).withHeight(18).reduced(8, 0), juce::Justification::centredLeft);
    }
    // protected harmonics (Harmonic Protect): small ticks at the bottom of the graph
    if (const float pf = proc.engine.meterPitchHz.load(); pf > 0) {
        g.setColour(juce::Colour(0xffd98cff).withAlpha(0.55f));
        for (int h = 1; h * pf < 12000.0f; ++h) { const float x = xForFreq(h * pf); g.drawLine(x, plot.getBottom() - 10, x, plot.getBottom(), 1.5f); }
        g.setFont(juce::FontOptions(10.0f)); g.drawText("f0 " + juce::String(int(pf)) + " Hz", int(plot.getX()) + 6, int(plot.getBottom()) - 24, 90, 12, juce::Justification::left);
    }
    // sensitivity curve
    const auto P = refs.read();
    juce::Path curve;
    const int n = int(plot.getWidth() / 2);
    for (int i = 0; i <= n; ++i) {
        const float x = plot.getX() + plot.getWidth() * float(i) / float(n), f = freqForX(x);
        const double w = CalmEngine::depthCurveDb(P, f);
        const float y = juce::jlimit(plot.getY(), plot.getBottom(), yForSens(float(w)));
        if (i == 0) curve.startNewSubPath(x, y); else curve.lineTo(x, y);
    }
    strokeGlow(g, curve, juce::Colour(0xffdfe6f0), 1.8f);
    g.setColour(colours::curve.withAlpha(0.85f)); g.strokePath(curve, juce::PathStrokeType(1.3f));
    // nodes
    for (int b = 0; b < kNumWeightBands; ++b) {
        const auto pos = nodePos(b); const bool on = P.bands[size_t(b)].enabled;
        const auto c = colours::band(b); const float rr = kNodeR + (b == hovered || b == dragging ? 2.0f : 0.0f);
        g.setColour(juce::Colours::black.withAlpha(0.4f)); g.fillEllipse(pos.x - rr + 1, pos.y - rr + 2, 2 * rr, 2 * rr);
        if (on) { g.setColour(c.withAlpha(0.22f)); g.fillEllipse(pos.x - rr - 4, pos.y - rr - 4, 2 * rr + 8, 2 * rr + 8);
                  g.setGradientFill(juce::ColourGradient(c.brighter(0.45f), pos.x, pos.y - rr, c.darker(0.15f), pos.x, pos.y + rr, false)); g.fillEllipse(pos.x - rr, pos.y - rr, 2 * rr, 2 * rr); }
        g.setColour(on ? c.brighter(0.5f) : c.withAlpha(0.8f)); g.drawEllipse(pos.x - rr, pos.y - rr, 2 * rr, 2 * rr, on ? 1.2f : 2.0f);
    }
    // band listen indicator
    if (const int lbn = int(proc.apvts.getRawParameterValue(params::kListenBand)->load()); lbn > 0) {
        const auto pos = nodePos(lbn - 1);
        g.setColour(juce::Colour(0xffffe066)); g.drawEllipse(pos.x - 13, pos.y - 13, 26, 26, 2.0f);
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold)); g.drawText("LISTEN", int(pos.x) - 30, int(pos.y) + 14, 60, 12, juce::Justification::centred);
    }
    // label
    const int lb = dragging >= 0 ? dragging : hovered;
    if (lb >= 0) {
        const auto& b = P.bands[size_t(lb)];
        juce::String t = params::kBandTypes[int(b.type)] + "  " + (b.freq >= 1000 ? juce::String(b.freq / 1000, 2) + " kHz" : juce::String(int(b.freq)) + " Hz");
        if (b.type == peq::BandType::Bell || b.type == peq::BandType::LowShelf || b.type == peq::BandType::HighShelf || b.type == peq::BandType::TiltShelf)
            t << "  sens " << (b.gainDb > 0 ? "+" : "") << juce::String(b.gainDb, 1) << " dB";
        t << "  Q " << juce::String(b.q, 2) << (b.enabled ? "" : "  (off)");
        const auto pos = nodePos(lb);
        juce::Rectangle<float> box(pos.x + 14, pos.y - 30, 12.0f + 6.2f * float(t.length()), 20);
        if (box.getRight() > plot.getRight()) box.setX(pos.x - 14 - box.getWidth());
        if (box.getY() < plot.getY()) box.setY(pos.y + 12);
        g.setColour(colours::panel.withAlpha(0.95f)); g.fillRoundedRectangle(box, 5);
        g.setColour(colours::curve); g.setFont(juce::FontOptions(11.0f)); g.drawText(t, box, juce::Justification::centred);
    }
    g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.0f));
    for (float d : { -24.f, -12.f, 12.f, 24.f }) g.drawText((d > 0 ? "+" : "") + juce::String(int(d)), int(plot.getRight()) + 2, int(yForSens(d)) - 6, 24, 12, juce::Justification::left);
}

void CalmGraph::mouseMove(const juce::MouseEvent& e) { const int h = hitNode(e.position); if (h != hovered) { hovered = h; repaint(); } }
void CalmGraph::mouseExit(const juce::MouseEvent&) { hovered = -1; }

void CalmGraph::mouseDown(const juce::MouseEvent& e) {
    const int h = hitNode(e.position); if (h < 0) return;
    proc.undo.beginNewTransaction();
    if (e.mods.isPopupMenu()) { showMenu(h); return; }
    if (e.mods.isAltDown()) {   // Alt-click: band listen on/off (hear what this band removes)
        auto* p = proc.apvts.getParameter(params::kListenBand);
        const int curLb = int(proc.apvts.getRawParameterValue(params::kListenBand)->load());
        p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(float(curLb == h + 1 ? 0 : h + 1))); p->endChangeGesture();
        return;
    }
    dragging = h; dragStart = e.position; f0 = refs.bands[h].freq->load(); s0 = refs.bands[h].sens->load();
    for (auto w : { "freq", "sens" }) proc.apvts.getParameter(params::bandId(h, w))->beginChangeGesture();
}
void CalmGraph::mouseDrag(const juce::MouseEvent& e) {
    if (dragging < 0) return;
    const float fine = e.mods.isShiftDown() ? 0.1f : 1.0f;
    const auto d = (e.position - dragStart) * fine;
    setParam(dragging, "freq", juce::jlimit(20.0f, 20000.0f, freqForX(xForFreq(f0) + d.x)));
    setParam(dragging, "sens", juce::jlimit(-24.0f, 24.0f, s0 - d.y / (plot.getHeight() * 0.5f) * kSensRange));
}
void CalmGraph::mouseUp(const juce::MouseEvent&) {
    if (dragging >= 0) for (auto w : { "freq", "sens" }) proc.apvts.getParameter(params::bandId(dragging, w))->endChangeGesture();
    dragging = -1;
}
void CalmGraph::mouseDoubleClick(const juce::MouseEvent& e) {
    const int h = hitNode(e.position);
    if (h < 0) {
        // double-click on empty graph: enable the next unused band there (bell; near the ends: low/high cut)
        if (!plot.contains(e.position)) return;
        const float f = freqForX(e.position.x);
        for (int b = 2; b < kNumWeightBands; ++b) {
            if (refs.bands[b].on->load() > 0.5f) continue;
            proc.undo.beginNewTransaction();
            const int type = f < 40 ? 3 : (f > 15000 ? 4 : 0);
            auto set = [&](const char* w, float v) { auto* p = proc.apvts.getParameter(params::bandId(b, w)); p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(v)); p->endChangeGesture(); };
            set("type", float(type)); set("freq", juce::jlimit(20.0f, 20000.0f, f)); set("q", 1.0f);
            set("sens", juce::jlimit(-24.0f, 24.0f, sensForY(e.position.y))); set("on", 1.0f);
            return;
        }
        return;
    }
    auto* p = proc.apvts.getParameter(params::bandId(h, "on"));
    p->beginChangeGesture(); p->setValueNotifyingHost(p->getValue() > 0.5f ? 0.0f : 1.0f); p->endChangeGesture();
}
void CalmGraph::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const int h = hitNode(e.position); if (h < 0) return;
    auto* p = proc.apvts.getParameter(params::bandId(h, "q"));
    const float q = refs.bands[h].q->load() * std::exp((w.isReversed ? -w.deltaY : w.deltaY) * (e.mods.isShiftDown() ? 0.3f : 1.5f));
    p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(0.1f, 10.0f, q))); p->endChangeGesture();
}
void CalmGraph::showMenu(int b) {
    juce::PopupMenu m, types, slopes;
    const int t = int(refs.bands[b].type->load()), s = int(refs.bands[b].slope->load());
    for (int i = 0; i < params::kBandTypes.size(); ++i) types.addItem(100 + i, params::kBandTypes[i], true, t == i);
    const char* sl[] = { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" };
    for (int i = 0; i < 6; ++i) slopes.addItem(200 + i, sl[i], true, s == i);
    m.addSectionHeader("Sensitivity band " + juce::String(b + 1));
    m.addSubMenu("Type", types); m.addSubMenu("Slope", slopes);
    m.addItem(1, refs.bands[b].on->load() > 0.5f ? "Disable" : "Enable");
    const bool listening = int(proc.apvts.getRawParameterValue(params::kListenBand)->load()) == b + 1;
    m.addItem(2, listening ? "Stop listening" : "Listen (what this band removes)  [Alt-click]");
    juce::Component::SafePointer<CalmGraph> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(), [safe, b](int r) {
        if (!safe || r == 0) return;
        auto set = [&](const char* w, float v) { auto* p = safe->proc.apvts.getParameter(params::bandId(b, w)); p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(v)); p->endChangeGesture(); };
        if (r == 1) set("on", safe->refs.bands[b].on->load() > 0.5f ? 0.0f : 1.0f);
        else if (r == 2) {
            auto* p = safe->proc.apvts.getParameter(params::kListenBand);
            const int curLb = int(safe->proc.apvts.getRawParameterValue(params::kListenBand)->load());
            p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(float(curLb == b + 1 ? 0 : b + 1))); p->endChangeGesture();
        }
        else if (r >= 200) set("slope", float(r - 200));
        else set("type", float(r - 100));
    });
}
} // namespace calm::ui
