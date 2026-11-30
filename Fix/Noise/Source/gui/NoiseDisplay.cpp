#include "NoiseDisplay.h"
#include "../NoiseProcessor.h"
#include "dsp/NoiseTuning.h"
#include "FixUi.h"

using namespace peq::ui;

namespace fixnoise::ui {
NoiseDisplay::NoiseDisplay(NoiseProcessor& p) : proc(p) { in.fill(-140.0f); out.fill(-140.0f); nz.fill(-140.0f); startTimerHz(30); }

void NoiseDisplay::timerCallback() {
    for (int b = 0; b < NoiseEngine::kDisplayBands; ++b) {   // fast rise, slow fall (readable)
        auto upd = [](float& v, float x) { v = x > v ? x : 0.85f * v + 0.15f * x; };
        upd(in[size_t(b)], proc.engine.dispIn[size_t(b)].load()); upd(out[size_t(b)], proc.engine.dispOut[size_t(b)].load());
        nz[size_t(b)] = 0.8f * nz[size_t(b)] + 0.2f * proc.engine.dispNoise[size_t(b)].load();
    }
    repaint();
}

float NoiseDisplay::xFor(double hz) const { return juce::jmap(float(std::log(hz / 20.0) / std::log(1000.0)), 0.0f, 1.0f, 40.0f, float(getWidth()) - 10.0f); }
float NoiseDisplay::yFor(float db) const { return juce::jmap(juce::jlimit(-120.0f, 0.0f, db), 0.0f, -120.0f, 22.0f, float(getHeight()) - 20.0f); }
// the curve lives in the lower third: 0 dB on its centre line, +12 dB (more reduction) at the bottom
float NoiseDisplay::curveY(float db) const { const float c = float(getHeight()) * 0.72f, h = float(getHeight()) * 0.16f; return c + h * db / 12.0f; }
float NoiseDisplay::curveDbFor(float y) const { const float c = float(getHeight()) * 0.72f, h = float(getHeight()) * 0.16f; return juce::jlimit(-12.0f, 12.0f, 12.0f * (y - c) / h); }

int NoiseDisplay::pointAt(juce::Point<float> p) const {
    int best = -1; float bd = 14.0f;
    for (int i = 0; i < 8; ++i) {
        const float d = p.getDistanceFrom({ xFor(tuning::kCurveHz[i]), curveY(proc.apvts.getRawParameterValue(params::curveId(i))->load()) });
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

void NoiseDisplay::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat(); const auto sig = fix::ui::kSignature;
    drawGraphBackground(g, b, 6.0f);
    g.setFont(juce::FontOptions(10.0f));
    for (double hz : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 }) {
        const float x = xFor(hz); g.setColour(colours::grid); g.drawVerticalLine(int(x), 18, b.getHeight() - 18);
        g.setColour(colours::gridText); g.drawText(hz >= 1000 ? juce::String(int(hz / 1000)) + "k" : juce::String(int(hz)), int(x) - 15, int(b.getHeight()) - 16, 30, 12, juce::Justification::centred);
    }
    for (float db : { -100.f, -80.f, -60.f, -40.f, -20.f }) {
        const float y = yFor(db); g.setColour(colours::grid.withAlpha(0.6f)); g.drawHorizontalLine(int(y), 40, b.getWidth() - 10);
        g.setColour(colours::gridText); g.drawText(juce::String(int(db)), 4, int(y) - 6, 32, 12, juce::Justification::centredRight);
    }
    auto path = [&](const std::array<float, NoiseEngine::kDisplayBands>& v, bool close) {
        juce::Path p;
        for (int i = 0; i < NoiseEngine::kDisplayBands; ++i) { const float x = xFor(proc.engine.displayFreq(i)), y = yFor(v[size_t(i)]); if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y); }
        if (close) { p.lineTo(xFor(20000), b.getHeight() - 20); p.lineTo(xFor(20), b.getHeight() - 20); p.closeSubPath(); }
        return p;
    };
    g.setColour(colours::analyzerPre.withAlpha(0.35f)); g.fillPath(path(in, true));
    g.setColour(colours::gridText.withAlpha(0.7f)); g.strokePath(path(in, false), juce::PathStrokeType(1.0f));
    g.setColour(sig.withAlpha(0.25f)); g.fillPath(path(out, true));
    g.setColour(sig.withAlpha(0.9f)); g.strokePath(path(out, false), juce::PathStrokeType(1.2f));
    g.setColour(colours::reduction.withAlpha(0.9f)); g.strokePath(path(nz, false), juce::PathStrokeType(1.6f));
    // reduction curve
    const float c0 = curveY(0.0f);
    g.setColour(colours::grid.brighter(0.3f)); g.drawHorizontalLine(int(c0), 40, b.getWidth() - 10);
    juce::Path cp; std::array<juce::Point<float>, 8> pts;
    for (int i = 0; i < 8; ++i) pts[size_t(i)] = { xFor(tuning::kCurveHz[i]), curveY(proc.apvts.getRawParameterValue(params::curveId(i))->load()) };
    cp.startNewSubPath(40, pts[0].y); for (auto& q : pts) cp.lineTo(q); cp.lineTo(b.getWidth() - 10, pts[7].y);
    g.setColour(colours::curve.withAlpha(0.85f)); g.strokePath(cp, juce::PathStrokeType(1.5f));
    for (int i = 0; i < 8; ++i) {
        const auto q = pts[size_t(i)];
        g.setColour(i == drag ? sig : colours::curve); g.fillEllipse(q.x - 5, q.y - 5, 10, 10);
        g.setColour(colours::bg); g.drawEllipse(q.x - 5, q.y - 5, 10, 10, 1.2f);
    }
    g.setFont(juce::FontOptions(10.5f)); g.setColour(colours::gridText.brighter(0.2f));
    g.drawText("REDUCTION CURVE (down = more)", juce::Rectangle<float>(46, c0 - 16, 220, 12), juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(11.5f, juce::Font::bold)); g.setColour(sig);
    g.drawText("SPECTRUM", juce::Rectangle<float>(10, 2, 120, 16), juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(10.5f));
    const bool learned = proc.apvts.getRawParameterValue(params::kMode)->load() > 0.5f;
    g.setColour(colours::gridText.brighter(0.3f)); g.drawText("input", juce::Rectangle<float>(b.getWidth() - 270, 3, 60, 14), juce::Justification::centredRight);
    g.setColour(sig); g.drawText("output", juce::Rectangle<float>(b.getWidth() - 205, 3, 60, 14), juce::Justification::centredRight);
    g.setColour(colours::reduction); g.drawText(learned ? "learned profile" : "noise estimate", juce::Rectangle<float>(b.getWidth() - 140, 3, 130, 14), juce::Justification::centredRight);
    if (proc.isLearning()) { g.setColour(colours::reduction); g.setFont(juce::FontOptions(13.0f, juce::Font::bold)); g.drawText("LEARNING - play a noise-only passage", b.withHeight(40).withY(20), juce::Justification::centred); }
}

void NoiseDisplay::mouseDown(const juce::MouseEvent& e) {
    drag = pointAt(e.position);
    if (drag < 0) return;
    auto* prm = proc.apvts.getParameter(params::curveId(drag));
    proc.undo.beginNewTransaction(); prm->beginChangeGesture();
    if (e.mods.isAltDown()) { prm->setValueNotifyingHost(prm->getDefaultValue()); prm->endChangeGesture(); drag = -1; }
}
void NoiseDisplay::mouseDrag(const juce::MouseEvent& e) {
    if (drag < 0) return;
    auto* prm = proc.apvts.getParameter(params::curveId(drag)); prm->setValueNotifyingHost(prm->convertTo0to1(curveDbFor(e.position.y)));
}
void NoiseDisplay::mouseUp(const juce::MouseEvent&) { if (drag >= 0) proc.apvts.getParameter(params::curveId(drag))->endChangeGesture(); drag = -1; }
void NoiseDisplay::mouseDoubleClick(const juce::MouseEvent& e) {   // double-click a point: back to 0
    if (const int i = pointAt(e.position); i >= 0) { auto* prm = proc.apvts.getParameter(params::curveId(i)); prm->beginChangeGesture(); prm->setValueNotifyingHost(prm->getDefaultValue()); prm->endChangeGesture(); }
}
} // namespace fixnoise::ui
