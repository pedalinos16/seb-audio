#include "BreathDisplay.h"
#include "../BreathProcessor.h"
#include "FixUi.h"

using namespace peq::ui;

namespace fixbreath::ui {
BreathDisplay::BreathDisplay(BreathProcessor& p) : proc(p) { lastEvents = p.engine.breathCount.load(); startTimerHz(30); }

void BreathDisplay::timerCallback() {
    auto& e = proc.engine; Frame f;
    f.level = e.meterLevelDb.load(); f.voice = e.meterVoiceDb.load(); f.floor = e.meterFloorDb.load(); f.red = e.meterReductionDb.exchange(0.0f); f.like = e.meterLikelihood.load();
    const int ev = e.breathCount.load(); f.event = ev != lastEvents; lastEvents = ev;
    hist[size_t(head)] = f; head = (head + 1) % kFrames;
    repaint();
}

float BreathDisplay::yFor(float db) const { return juce::jmap(juce::jlimit(-90.0f, 0.0f, db), 0.0f, -90.0f, 16.0f, float(getHeight()) - 22.0f); }

void BreathDisplay::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat(); const auto sig = fix::ui::kSignature;
    drawGraphBackground(g, b, 6.0f);
    g.setFont(juce::FontOptions(10.0f));
    for (float db : { -12.f, -24.f, -36.f, -48.f, -60.f, -72.f }) {
        g.setColour(colours::grid.withAlpha(0.5f)); g.drawHorizontalLine(int(yFor(db)), 0, b.getWidth());
        g.setColour(colours::gridText); g.drawText(juce::String(int(db)), int(b.getWidth()) - 34, int(yFor(db)) - 12, 30, 12, juce::Justification::right);
    }
    const float dx = b.getWidth() / float(kFrames - 1);
    auto at = [&](int i) -> const Frame& { return hist[size_t((head + i) % kFrames)]; };
    // the analysis runs ahead of the (delayed) output: shade candidate frames as detected
    for (int i = 0; i < kFrames; ++i) if (at(i).like > 0.5f) { g.setColour(juce::Colour(0xff8fb8ff).withAlpha(0.12f)); g.fillRect(i * dx - dx * 0.5f, 14.0f, dx + 0.5f, b.getHeight() - 34); }
    juce::Path lv, voice, fl; lv.startNewSubPath(0, b.getHeight() - 20);
    for (int i = 0; i < kFrames; ++i) {
        const float x = i * dx; const auto& f = at(i);
        lv.lineTo(x, yFor(f.level));
        if (i == 0) { voice.startNewSubPath(x, yFor(f.voice)); fl.startNewSubPath(x, yFor(f.floor)); } else { voice.lineTo(x, yFor(f.voice)); fl.lineTo(x, yFor(f.floor)); }
    }
    lv.lineTo(b.getWidth(), b.getHeight() - 20); lv.closeSubPath();
    g.setColour(sig.withAlpha(0.28f)); g.fillPath(lv);
    g.setColour(colours::curve.withAlpha(0.7f)); g.strokePath(voice, juce::PathStrokeType(1.2f));
    juce::Path dashed; const float dash[] = { 4.0f, 4.0f }; juce::PathStrokeType(1.0f).createDashedStroke(dashed, fl, dash, 2);
    g.setColour(colours::gridText.withAlpha(0.6f)); g.fillPath(dashed);
    for (int i = 0; i < kFrames; ++i) {
        const auto& f = at(i); const float x = i * dx;
        if (f.red > 0.3f) { g.setColour(colours::reduction.withAlpha(0.8f)); g.fillRect(x - dx * 0.5f, 16.0f, dx + 0.5f, juce::jmap(juce::jmin(40.0f, f.red), 0.0f, 40.0f, 0.0f, b.getHeight() * 0.4f)); }
        if (f.event) { g.setColour(sig); g.fillEllipse(x - 4, 4, 8, 8); }
    }
    g.setFont(juce::FontOptions(11.5f, juce::Font::bold)); const float ly = b.getHeight() - 18;
    g.setColour(sig); g.drawText("LEVEL", juce::Rectangle<float>(10, ly, 60, 14), juce::Justification::centredLeft);
    g.setColour(colours::curve.withAlpha(0.8f)); g.drawText("VOICE REFERENCE", juce::Rectangle<float>(62, ly, 130, 14), juce::Justification::centredLeft);
    g.setColour(colours::gridText.brighter(0.3f)); g.drawText("NOISE FLOOR (dashed)", juce::Rectangle<float>(186, ly, 160, 14), juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xff8fb8ff)); g.drawText("BREATH-LIKE", juce::Rectangle<float>(338, ly, 110, 14), juce::Justification::centredLeft);
    g.setColour(colours::reduction); g.drawText("REDUCTION", juce::Rectangle<float>(440, ly, 100, 14), juce::Justification::centredLeft);
}
} // namespace fixbreath::ui
