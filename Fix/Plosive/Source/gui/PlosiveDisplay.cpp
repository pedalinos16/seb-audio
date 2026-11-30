#include "PlosiveDisplay.h"
#include "../PlosiveProcessor.h"
#include "FixUi.h"

using namespace peq::ui;

namespace fixplosive::ui {
PlosiveDisplay::PlosiveDisplay(PlosiveProcessor& p) : proc(p) { lastEvents = p.engine.eventCount.load(); startTimerHz(30); }

void PlosiveDisplay::timerCallback() {
    auto& e = proc.engine; Frame f;
    f.lf = e.meterLfDb.load(); f.voice = e.meterVoiceDb.load(); f.bg = e.meterBgDb.load(); f.red = e.meterReductionDb.exchange(0.0f);
    const int ev = e.eventCount.load(); f.event = ev != lastEvents; lastEvents = ev;
    hist[size_t(head)] = f; head = (head + 1) % kFrames;
    repaint();
}

float PlosiveDisplay::yFor(float db) const { return juce::jmap(juce::jlimit(-90.0f, 0.0f, db), 0.0f, -90.0f, 16.0f, float(getHeight()) - 6.0f); }

void PlosiveDisplay::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat(); const auto sig = fix::ui::kSignature;
    drawGraphBackground(g, b, 6.0f);
    g.setFont(juce::FontOptions(10.0f));
    for (float db : { -12.f, -24.f, -36.f, -48.f, -60.f, -72.f }) {
        g.setColour(colours::grid.withAlpha(0.5f)); g.drawHorizontalLine(int(yFor(db)), 0, b.getWidth());
        g.setColour(colours::gridText); g.drawText(juce::String(int(db)), int(b.getWidth()) - 34, int(yFor(db)) - 12, 30, 12, juce::Justification::right);
    }
    const float dx = b.getWidth() / float(kFrames - 1);
    auto at = [&](int i) -> const Frame& { return hist[size_t((head + i) % kFrames)]; };
    juce::Path lf, voice, bg; lf.startNewSubPath(0, b.getHeight());
    for (int i = 0; i < kFrames; ++i) {
        const float x = i * dx; const auto& f = at(i);
        lf.lineTo(x, yFor(f.lf));
        if (i == 0) { voice.startNewSubPath(x, yFor(f.voice)); bg.startNewSubPath(x, yFor(f.bg)); } else { voice.lineTo(x, yFor(f.voice)); bg.lineTo(x, yFor(f.bg)); }
    }
    lf.lineTo(b.getWidth(), b.getHeight()); lf.closeSubPath();
    g.setColour(sig.withAlpha(0.28f)); g.fillPath(lf);
    g.setColour(colours::gridText.withAlpha(0.8f)); g.strokePath(voice, juce::PathStrokeType(1.2f));
    juce::Path dashed; const float dash[] = { 4.0f, 4.0f }; juce::PathStrokeType(1.0f).createDashedStroke(dashed, bg, dash, 2);
    g.setColour(colours::gridText.withAlpha(0.6f)); g.fillPath(dashed);
    // reduction from the top + pop markers
    for (int i = 0; i < kFrames; ++i) {
        const auto& f = at(i); const float x = i * dx;
        if (f.red > 0.3f) { g.setColour(colours::reduction.withAlpha(0.85f)); g.fillRect(x - dx * 0.5f, 16.0f, dx + 0.5f, juce::jmap(juce::jmin(30.0f, f.red), 0.0f, 30.0f, 0.0f, b.getHeight() * 0.4f)); }
        if (f.event) { g.setColour(sig); g.fillEllipse(x - 4, 4, 8, 8); }
    }
    g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
    g.setColour(sig); g.drawText("LOW END 20-80 Hz", juce::Rectangle<float>(10, b.getHeight() - 18, 160, 14), juce::Justification::centredLeft);
    g.setColour(colours::gridText.brighter(0.3f)); g.drawText("VOICE", juce::Rectangle<float>(140, b.getHeight() - 18, 60, 14), juce::Justification::centredLeft);
    g.drawText("BACKGROUND (dashed)", juce::Rectangle<float>(196, b.getHeight() - 18, 160, 14), juce::Justification::centredLeft);
    g.setColour(colours::reduction); g.drawText("REDUCTION", juce::Rectangle<float>(340, b.getHeight() - 18, 100, 14), juce::Justification::centredLeft);
}
} // namespace fixplosive::ui
