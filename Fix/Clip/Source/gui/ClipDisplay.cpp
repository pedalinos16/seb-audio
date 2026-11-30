#include "ClipDisplay.h"
#include "../ClipProcessor.h"
#include "FixUi.h"

using namespace peq::ui;

namespace fixclip::ui {
ClipDisplay::ClipDisplay(ClipProcessor& p) : proc(p), hist(size_t(ClipEngine::kHistBins), 0.0f) { startTimerHz(20); }

void ClipDisplay::timerCallback() {
    for (int b = 0; b < ClipEngine::kHistBins; ++b) hist[size_t(b)] = 0.97f * hist[size_t(b)] + float(proc.engine.histogram[size_t(b)].exchange(0));
    repaint();
}

float ClipDisplay::xFor(float db) const { return juce::jmap(juce::jlimit(-48.0f, 0.0f, db), -48.0f, 0.0f, 8.0f, float(getWidth()) - 40.0f); }
float ClipDisplay::dbFor(float x) const { return juce::jmap(x, 8.0f, float(getWidth()) - 40.0f, -48.0f, 0.0f); }

void ClipDisplay::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat(); const auto sig = fix::ui::kSignature;
    drawGraphBackground(g, b, 6.0f);
    g.setFont(juce::FontOptions(10.0f));
    for (float db : { -42.f, -36.f, -30.f, -24.f, -18.f, -12.f, -6.f, -3.f, 0.f }) {
        const float x = xFor(db); g.setColour(colours::grid); g.drawVerticalLine(int(x), 16, b.getHeight() - 18);
        g.setColour(colours::gridText); g.drawText(juce::String(int(db)), int(x) - 15, int(b.getHeight()) - 16, 30, 12, juce::Justification::centred);
    }
    float mx = 1; for (float v : hist) mx = std::max(mx, v);
    const float top = 18, bottom = b.getHeight() - 20, bw = (xFor(0) - xFor(-48)) / float(hist.size());
    const bool autoT = proc.apvts.getRawParameterValue(params::kAuto)->load() > 0.5f;
    const float lvl = autoT ? proc.engine.clipLevelDb.load() : proc.apvts.getRawParameterValue(params::kThreshold)->load();
    for (size_t i = 0; i < hist.size(); ++i) {
        if (hist[i] <= 0) continue;
        const float db = -48.0f + 0.25f * float(i), h = (bottom - top) * std::log1p(hist[i]) / std::log1p(mx), x = xFor(db);
        g.setColour((db >= lvl - 0.25f ? colours::reduction : sig).withAlpha(0.75f)); g.fillRect(x, bottom - h, std::max(1.0f, bw), h);   // red: at / above the clip level
    }
    if (lvl > -48.0f) {
        const float x = xFor(lvl); g.setColour(colours::curve); g.drawLine(x, top - 4, x, bottom, dragging ? 2.5f : 1.5f);
        g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        g.drawText(juce::String::formatted("%s clip level %.2f dBFS", autoT ? "detected" : "set", lvl), juce::Rectangle<float>(x - 190, top - 2, 182, 14), juce::Justification::centredRight);
    }
    g.setFont(juce::FontOptions(11.5f, juce::Font::bold)); g.setColour(sig);
    g.drawText("INPUT LEVEL HISTOGRAM", juce::Rectangle<float>(10, 2, 220, 14), juce::Justification::centredLeft);
    g.setColour(colours::gridText.brighter(0.3f));
    g.drawText(juce::String::formatted("clipped %.2f %% of the samples", proc.engine.clippedPercent.load()), juce::Rectangle<float>(10, 16, 260, 14), juce::Justification::centredLeft);
}

void ClipDisplay::mouseDown(const juce::MouseEvent& e) {
    if (proc.apvts.getRawParameterValue(params::kAuto)->load() > 0.5f) return;   // auto: the line only shows the detected level
    dragging = true; proc.undo.beginNewTransaction(); proc.apvts.getParameter(params::kThreshold)->beginChangeGesture(); mouseDrag(e);
}
void ClipDisplay::mouseDrag(const juce::MouseEvent& e) {
    if (!dragging) return;
    auto* prm = proc.apvts.getParameter(params::kThreshold); prm->setValueNotifyingHost(prm->convertTo0to1(juce::jlimit(-24.0f, 0.0f, dbFor(e.position.x))));
}
void ClipDisplay::mouseUp(const juce::MouseEvent&) { if (dragging) proc.apvts.getParameter(params::kThreshold)->endChangeGesture(); dragging = false; }
} // namespace fixclip::ui
