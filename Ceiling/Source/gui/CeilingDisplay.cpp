#include "CeilingDisplay.h"
#include "../CeilingProcessor.h"
#include "gui/PeqLookAndFeel.h"

namespace ceiling::ui {
using namespace peq::ui;

void LevelDisplay::pull() {
    auto& e = proc.engine;
    const int w = e.histWrite.load(std::memory_order_acquire);
    if (w - lastRead > ceiling::CeilingEngine::kHist) lastRead = w - ceiling::CeilingEngine::kHist;
    for (; lastRead < w; ++lastRead) {
        const auto& h = e.hist[size_t(lastRead % ceiling::CeilingEngine::kHist)];
        pts[size_t(head)] = { h.in, h.out, h.gr }; head = (head + 1) % int(pts.size());
    }
}

void LevelDisplay::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    drawGraphBackground(g, r, 8);
    const auto plot = r.reduced(2).withTrimmedRight(30);
    auto yFor = [&](float db) { return plot.getY() + plot.getHeight() * juce::jlimit(0.0f, 1.0f, -db / kRange); };
    g.setFont(juce::FontOptions(10.0f));
    for (int db = 0; db >= -int(kRange); db -= 6) {
        const float y = yFor(float(db));
        g.setColour(colours::grid); g.drawHorizontalLine(int(y), plot.getX(), plot.getRight());
        g.setColour(colours::gridText); g.drawText(juce::String(db), juce::Rectangle<float>(plot.getRight() + 2, y - 7, 28, 14), juce::Justification::centredLeft);
    }
    if (mode == 3) { g.setColour(colours::gridText); g.drawText("display off", plot, juce::Justification::centred); return; }
    const int span = mode == 0 ? 300 : mode == 1 ? 800 : 2000;   // points (100 per second)
    const int N = int(pts.size());
    auto at = [&](int k) -> const P& { return pts[size_t(((head - span + k) % N + N) % N)]; };
    const float dx = plot.getWidth() / float(span);
    juce::Path pin, pout, pgr;
    pin.startNewSubPath(plot.getX(), plot.getBottom()); pout.startNewSubPath(plot.getX(), plot.getBottom()); pgr.startNewSubPath(plot.getX(), plot.getY());
    for (int k = 0; k < span; ++k) {
        const auto& p = at(k); const float x = plot.getX() + k * dx;
        pin.lineTo(x, yFor(p.in)); pout.lineTo(x, yFor(p.out)); pgr.lineTo(x, yFor(p.gr));
    }
    for (auto* p : { &pin, &pout }) { p->lineTo(plot.getRight(), plot.getBottom()); p->closeSubPath(); }
    pgr.lineTo(plot.getRight(), plot.getY()); pgr.closeSubPath();
    const juce::Colour sig { 0xffff6b81 };
    g.setColour(juce::Colour(0xff3a4250)); g.fillPath(pin);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xffa9b3c2), 0, plot.getY(), juce::Colour(0xff5d6573), 0, plot.getBottom(), false)); g.fillPath(pout);
    {   // input outline on top, so overshoot above the output stays visible
        juce::Path line; line.startNewSubPath(plot.getX(), yFor(at(0).in));
        for (int k = 1; k < span; ++k) line.lineTo(plot.getX() + k * dx, yFor(at(k).in));
        g.setColour(juce::Colour(0xffb8c4d4).withAlpha(0.6f)); g.strokePath(line, juce::PathStrokeType(1.0f));
    }
    g.setGradientFill(juce::ColourGradient(sig.withAlpha(0.85f), 0, plot.getY(), sig.withAlpha(0.35f), 0, plot.getY() + plot.getHeight() * 0.4f, false)); g.fillPath(pgr);
    strokeGlow(g, pgr, sig.brighter(0.3f), 1.0f);
    // peak GR labels: deepest point of every ~1.5 s section
    const int sec = mode == 0 ? 100 : mode == 1 ? 150 : 400;
    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
    for (int s0 = 0; s0 + sec <= span; s0 += sec) {
        int best = -1; float m = -0.3f;
        for (int k = s0; k < s0 + sec; ++k) if (at(k).gr < m) { m = at(k).gr; best = k; }
        if (best < 0) continue;
        const float x = plot.getX() + best * dx, y = yFor(m);
        g.setColour(juce::Colours::white.withAlpha(0.9f));
        g.drawText(juce::String(m, 1), juce::Rectangle<float>(x - 20, y + 2, 40, 13), juce::Justification::centred);
    }
}
} // namespace ceiling::ui
