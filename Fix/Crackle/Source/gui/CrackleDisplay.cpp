#include "CrackleDisplay.h"
#include "../CrackleProcessor.h"
#include "FixUi.h"

using namespace peq::ui;

namespace fixcrackle::ui {
CrackleDisplay::CrackleDisplay(CrackleProcessor& p) : proc(p) { lastEvents = p.engine.totalRepairs(); startTimerHz(30); }

void CrackleDisplay::timerCallback() {
    auto& e = proc.engine; Frame f;
    f.in = e.inPeakDb.load(); f.out = e.outPeakDb.load();
    const int ev = e.totalRepairs(); f.repairs = ev - lastEvents; lastEvents = ev;
    hist[size_t(head)] = f; head = (head + 1) % kFrames;
    repaint();
}

float CrackleDisplay::yFor(float db) const { return juce::jmap(juce::jlimit(-72.0f, 0.0f, db), 0.0f, -72.0f, 16.0f, float(getHeight()) - 22.0f); }

void CrackleDisplay::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat(); const auto sig = fix::ui::kSignature;
    drawGraphBackground(g, b, 6.0f);
    g.setFont(juce::FontOptions(10.0f));
    for (float db : { -6.f, -12.f, -24.f, -36.f, -48.f, -60.f }) {
        g.setColour(colours::grid.withAlpha(0.5f)); g.drawHorizontalLine(int(yFor(db)), 0, b.getWidth());
        g.setColour(colours::gridText); g.drawText(juce::String(int(db)), int(b.getWidth()) - 34, int(yFor(db)) - 12, 30, 12, juce::Justification::right);
    }
    const float dx = b.getWidth() / float(kFrames - 1);
    auto at = [&](int i) -> const Frame& { return hist[size_t((head + i) % kFrames)]; };
    juce::Path in, out; in.startNewSubPath(0, b.getHeight() - 20);
    for (int i = 0; i < kFrames; ++i) {
        const float x = i * dx; in.lineTo(x, yFor(at(i).in));
        if (i == 0) out.startNewSubPath(x, yFor(at(i).out)); else out.lineTo(x, yFor(at(i).out));
    }
    in.lineTo(b.getWidth(), b.getHeight() - 20); in.closeSubPath();
    g.setColour(colours::gridText.withAlpha(0.25f)); g.fillPath(in);
    strokeGlow(g, out, sig, 1.3f);
    for (int i = 0; i < kFrames; ++i) if (at(i).repairs > 0) {
        const float x = i * dx, h = juce::jmin(1.0f, 0.15f + 0.03f * float(at(i).repairs)) * (b.getHeight() - 40);
        g.setColour(colours::reduction.withAlpha(0.45f)); g.fillRect(x - 0.75f, 16.0f, 1.5f, h);
    }
    g.setFont(juce::FontOptions(11.5f, juce::Font::bold)); const float ly = b.getHeight() - 18;
    g.setColour(colours::gridText.brighter(0.3f)); g.drawText("INPUT PEAK", juce::Rectangle<float>(10, ly, 90, 14), juce::Justification::centredLeft);
    g.setColour(sig); g.drawText("OUTPUT PEAK", juce::Rectangle<float>(96, ly, 100, 14), juce::Justification::centredLeft);
    g.setColour(colours::reduction); g.drawText("REPAIRED CRACKLE", juce::Rectangle<float>(190, ly, 130, 14), juce::Justification::centredLeft);
}
} // namespace fixcrackle::ui
