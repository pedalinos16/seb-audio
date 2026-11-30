#include "EssDisplay.h"
#include "gui/PeqLookAndFeel.h"
#include "../EssProcessor.h"

namespace ess::ui {
using namespace peq::ui;
namespace { constexpr float kDbMin = -60.0f; const juce::Colour kSib { 0xffff8a5c }, kGr { 0xffff5c7a }, kIn { 0xff5ab8ff }; }

// ------------------------------------------------------------------ scrolling display
ScrollingDisplay::ScrollingDisplay(EssProcessor& p) : proc(p) { startTimerHz(60); }

// mirrored display: 0 dB at the top / bottom edge, -60 dB at the centre line
float ScrollingDisplay::yForDb(float db) const { const float h = float(getHeight()) * 0.5f - 6.0f; return float(getHeight()) * 0.5f - h * juce::jlimit(0.0f, 1.0f, 1.0f - db / kDbMin); }
float ScrollingDisplay::dbForY(float y) const { const float h = float(getHeight()) * 0.5f - 6.0f; const float t = std::abs(float(getHeight()) * 0.5f - y) / h; return juce::jlimit(kDbMin, 0.0f, (1.0f - t) * kDbMin); }

void ScrollingDisplay::timerCallback() {
    DisplayFrame f; bool any = false;
    while (proc.engine.display.pop(f)) { hist[size_t(head)] = f; head = (head + 1) % kFrames; any = true; }
    if (any || dragThr) repaint();
}

void ScrollingDisplay::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat();
    drawGraphBackground(g, b, 6.0f);
    const float cy = b.getCentreY(), w = b.getWidth() / kFrames;
    const auto sig = juce::Colour(0xffc58bff);
    g.setFont(juce::FontOptions(9.5f));
    for (float d = -6; d > kDbMin; d -= 12) {   // mirrored dB grid
        g.setColour(colours::grid.withAlpha(0.6f)); g.drawHorizontalLine(int(yForDb(d)), 0, b.getWidth()); g.drawHorizontalLine(int(2 * cy - yForDb(d)), 0, b.getWidth());
    }
    g.setColour(colours::grid); g.drawHorizontalLine(int(cy), 0, b.getWidth());
    auto levelDb = [](float v) { return juce::Decibels::gainToDecibels(v, -100.0f); };
    // input envelope (grey), the part that was removed (signature colour, glowing), output envelope on top
    juce::Path in, out;
    in.startNewSubPath(0, cy); out.startNewSubPath(0, cy);
    for (int i = 0; i < kFrames; ++i) { const auto& f = hist[size_t((head + i) % kFrames)]; in.lineTo(i * w, yForDb(levelDb(f.inPeak))); out.lineTo(i * w, yForDb(levelDb(f.outPeak))); }
    for (int i = kFrames - 1; i >= 0; --i) { const auto& f = hist[size_t((head + i) % kFrames)]; in.lineTo(i * w, 2 * cy - yForDb(levelDb(f.inPeak))); out.lineTo(i * w, 2 * cy - yForDb(levelDb(f.outPeak))); }
    in.closeSubPath(); out.closeSubPath();
    g.setColour(juce::Colour(0xff4a505a)); g.fillPath(in);
    for (int i = 0; i < kFrames; ++i) {   // reduced columns
        const auto& f = hist[size_t((head + i) % kFrames)];
        if (f.grDb < 0.3f) continue;
        const float yi = yForDb(levelDb(f.inPeak)), a = juce::jlimit(0.3f, 1.0f, f.grDb / 6.0f);
        g.setColour(sig.withAlpha(0.18f * a)); g.fillRect(i * w, yi - 6, w + 0.6f, 2 * (cy - yi) + 12);
        g.setColour(sig.withAlpha(0.85f * a)); g.fillRect(i * w, yi, w + 0.6f, 2 * (cy - yi));
    }
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xffaab2bf), 0, b.getY(), juce::Colour(0xff6c7380), 0, cy, true)); g.fillPath(out);
    g.setColour(juce::Colours::white.withAlpha(0.25f)); g.strokePath(out, juce::PathStrokeType(0.8f));
    g.setFont(juce::FontOptions(9.5f));
    for (float d = -6; d > kDbMin; d -= 12)   // dB labels on top of the waveform
        for (float yy : { yForDb(d), 2 * cy - yForDb(d) }) {
            const juce::Rectangle<float> lr(b.getWidth() - 30, yy - 7, 26, 14);
            g.setColour(juce::Colours::black.withAlpha(0.35f)); g.fillRoundedRectangle(lr, 3);
            g.setColour(colours::gridText.withAlpha(0.85f)); g.drawText(juce::String(int(d)), lr.reduced(3, 0), juce::Justification::centredRight);
        }
    // threshold lines (mirrored, draggable)
    const bool autoT = proc.apvts.getRawParameterValue(params::kAutoThreshold)->load() > 0.5f;
    const float thr = proc.apvts.getRawParameterValue(params::kThreshold)->load() + (autoT ? proc.engine.meterLoudnessDb.load() : 0.0f);
    const float ty = yForDb(thr);
    for (float yy : { ty, 2 * cy - ty }) { juce::Path l; l.startNewSubPath(0, yy); l.lineTo(b.getWidth(), yy); strokeGlow(g, l, sig.withAlpha(hoverThr || dragThr ? 1.0f : 0.75f), hoverThr || dragThr ? 1.6f : 1.0f); }
    g.setColour(sig); g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    g.drawText((autoT ? "AUTO THRESHOLD " : "THRESHOLD ") + juce::String(thr, 1) + " dB", 10, int(ty) - 18, 220, 16, juce::Justification::centredLeft);
    if (bool(proc.uiState.getProperty("stats", true))) {
        int cnt = 0; double sum = 0, mx = 0;
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        float lastX = -1e9f;
        for (int i = 0; i < kFrames; ++i) {
            const auto& f = hist[size_t((head + i) % kFrames)];
            if (f.eventDb <= 0) continue;
            ++cnt; sum += f.eventDb; mx = std::max(mx, double(f.eventDb));
            const float x = juce::jlimit(22.0f, b.getWidth() - 56.0f, i * w);
            if (x - lastX < 44) continue;   // keep labels readable
            lastX = x;
            const juce::Rectangle<float> lr(x - 20, b.getBottom() - 44, 40, 15);
            g.setColour(juce::Colours::black.withAlpha(0.5f)); g.fillRoundedRectangle(lr, 4);
            g.setColour(sig); g.drawText("-" + juce::String(f.eventDb, 1), lr, juce::Justification::centred);
        }
        const auto box = juce::Rectangle<float>(8, b.getBottom() - 24, 300, 18);
        g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRoundedRectangle(box, 4);
        g.setColour(colours::curve.withAlpha(0.9f)); g.setFont(juce::FontOptions(11.0f));
        g.drawText(cnt > 0 ? juce::String(cnt) + " sibilants   avg -" + juce::String(sum / cnt, 1) + " dB   max -" + juce::String(mx, 1) + " dB"
                           : juce::String("no sibilants reduced in the last 4 s"), box.reduced(6, 0).toNearestInt(), juce::Justification::centredLeft);
    }
}

void ScrollingDisplay::mouseMove(const juce::MouseEvent& e) {
    const auto& ap = proc.apvts;
    const bool autoT = ap.getRawParameterValue(params::kAutoThreshold)->load() > 0.5f;
    const float thr = ap.getRawParameterValue(params::kThreshold)->load() + (autoT ? proc.engine.meterLoudnessDb.load() : 0.0f);
    const float ty = yForDb(thr), cy = float(getHeight()) * 0.5f;
    const bool h = std::abs(e.position.y - ty) < 6 || std::abs(e.position.y - (2 * cy - ty)) < 6;
    if (h != hoverThr) { hoverThr = h; repaint(); }
    setMouseCursor(h ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
}
void ScrollingDisplay::mouseDown(const juce::MouseEvent& e) {
    if (!hoverThr) return;
    proc.undo.beginNewTransaction();
    dragThr = true; proc.apvts.getParameter(params::kThreshold)->beginChangeGesture(); mouseDrag(e);
}
void ScrollingDisplay::mouseDrag(const juce::MouseEvent& e) {
    if (!dragThr) return;
    auto* p = proc.apvts.getParameter(params::kThreshold);
    const bool autoT = proc.apvts.getRawParameterValue(params::kAutoThreshold)->load() > 0.5f;
    p->setValueNotifyingHost(p->convertTo0to1(dbForY(e.position.y) - (autoT ? proc.engine.meterLoudnessDb.load() : 0.0f)));
}
void ScrollingDisplay::mouseUp(const juce::MouseEvent&) {
    if (dragThr) proc.apvts.getParameter(params::kThreshold)->endChangeGesture();
    dragThr = false;
}

// ------------------------------------------------------------------ band controller
BandController::BandController(EssProcessor& p) : proc(p) { startTimerHz(60); }

float BandController::xForFreq(float f) const { return float(getWidth()) * std::log(f / 500.0f) / std::log(22000.0f / 500.0f); }
float BandController::freqForX(float x) const { return 500.0f * std::pow(22000.0f / 500.0f, x / float(getWidth())); }

void BandController::timerCallback() { spec.update(proc.inputFifo, proc.currentRate); repaint(); }

int BandController::hit(float x) const {
    const float hx = xForFreq(proc.apvts.getRawParameterValue(params::kHp)->load());
    const float lx = xForFreq(proc.apvts.getRawParameterValue(params::kLp)->load());
    if (std::abs(x - hx) < 8) return 0;
    if (std::abs(x - lx) < 8) return 1;
    if (x > hx && x < lx) return 2; // whole band
    return -1;
}

void BandController::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat();
    const auto sig = juce::Colour(0xffc58bff);
    drawGraphBackground(g, b, 5.0f);
    const float hp = proc.apvts.getRawParameterValue(params::kHp)->load(), lp = proc.apvts.getRawParameterValue(params::kLp)->load();
    const float hx = xForFreq(hp), lx = xForFreq(lp);
    // grid
    g.setFont(juce::FontOptions(10.0f));
    for (float f : { 1000.f, 2000.f, 3000.f, 5000.f, 7000.f, 10000.f, 15000.f, 20000.f }) {
        g.setColour(colours::grid); g.drawVerticalLine(int(xForFreq(f)), 0, b.getHeight());
        g.setColour(colours::gridText); g.drawText(juce::String(int(f / 1000)) + "k", int(xForFreq(f)) + 3, int(b.getHeight()) - 14, 30, 12, juce::Justification::left);
    }
    // detection band
    g.setGradientFill(juce::ColourGradient(sig.withAlpha(0.22f), 0, 0, sig.withAlpha(0.04f), 0, b.getHeight(), false));
    g.fillRect(juce::Rectangle<float>(hx, 1, lx - hx, b.getHeight() - 2));
    // spectrum
    juce::Path p; p.startNewSubPath(0, b.getHeight());
    const int n = int(b.getWidth() / 2);
    for (int i = 0; i <= n; ++i) {
        const float x = b.getWidth() * float(i) / float(n);
        const float lv = spec.levelAt(freqForX(x), freqForX(x + b.getWidth() / float(n)));
        p.lineTo(x, juce::jlimit(0.0f, 1.0f, -lv / 80.0f) * b.getHeight());
    }
    p.lineTo(b.getWidth(), b.getHeight()); p.closeSubPath();
    g.setGradientFill(juce::ColourGradient(colours::analyzerPost.withAlpha(0.6f), 0, 0, colours::analyzerPost.withAlpha(0.05f), 0, b.getHeight(), false));
    g.fillPath(p);
    // handles
    for (int h = 0; h < 2; ++h) {
        const float x = h == 0 ? hx : lx; const bool hi = hover == h || dragging == h;
        juce::Path line; line.startNewSubPath(x, 2); line.lineTo(x, b.getHeight() - 2);
        strokeGlow(g, line, sig.withAlpha(hi ? 1.0f : 0.8f), hi ? 1.8f : 1.2f);
        juce::Rectangle<float> cap(x - 6, b.getCentreY() - 13, 12, 26);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xffe9e3f5), 0, cap.getY(), juce::Colour(0xff9c94ad), 0, cap.getBottom(), false));
        g.fillRoundedRectangle(cap, 3); g.setColour(juce::Colours::black.withAlpha(0.5f)); g.drawRoundedRectangle(cap, 3, 1.0f);
        for (int k = -1; k <= 1; ++k) { g.setColour(juce::Colours::black.withAlpha(0.35f)); g.drawHorizontalLine(int(cap.getCentreY()) + 4 * k, cap.getX() + 3, cap.getRight() - 3); }
        g.setColour(colours::curve); g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        // labels inside the band; when the band is narrow they move outside so they never overlap
        const bool inside = lx - hx > 150.0f;
        const bool rightOf = (h == 0) == inside;
        g.drawText(params::hzText(h == 0 ? hp : lp), int(x) + (rightOf ? 8 : -78), 4, 70, 14, rightOf ? juce::Justification::left : juce::Justification::right);
    }
}

void BandController::mouseMove(const juce::MouseEvent& e) {
    const int h = hit(e.position.x); if (h != hover) { hover = h; repaint(); }
    setMouseCursor(h >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}
void BandController::mouseDown(const juce::MouseEvent& e) {
    dragging = hit(e.position.x);
    if (dragging < 0) return;
    proc.undo.beginNewTransaction();
    for (auto id : { params::kHp, params::kLp }) proc.apvts.getParameter(id)->beginChangeGesture();
}
void BandController::mouseDrag(const juce::MouseEvent& e) {
    if (dragging < 0) return;
    auto set = [&](const juce::String& id, float hz) { auto* p = proc.apvts.getParameter(id); p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(2000.0f, 20000.0f, hz))); };
    const float f = freqForX(e.position.x);
    if (dragging == 0) set(params::kHp, std::min(f, proc.apvts.getRawParameterValue(params::kLp)->load()));
    else if (dragging == 1) set(params::kLp, std::max(f, proc.apvts.getRawParameterValue(params::kHp)->load()));
    else {
        const float ratio = freqForX(e.position.x) / freqForX(e.getMouseDownPosition().toFloat().x);
        static float h0 = 0, l0 = 0; if (e.getDistanceFromDragStart() < 2) { h0 = proc.apvts.getRawParameterValue(params::kHp)->load(); l0 = proc.apvts.getRawParameterValue(params::kLp)->load(); }
        set(params::kHp, h0 * ratio); set(params::kLp, l0 * ratio);
    }
}
void BandController::mouseUp(const juce::MouseEvent&) {
    if (dragging >= 0) for (auto id : { params::kHp, params::kLp }) proc.apvts.getParameter(id)->endChangeGesture();
    dragging = -1;
}
void BandController::mouseDoubleClick(const juce::MouseEvent& e) {
    // double-click a handle: type the frequency
    const int h = hit(e.position.x); if (h < 0 || h > 1) return;
    auto* ed = new juce::AlertWindow("Detection " + juce::String(h == 0 ? "high-pass" : "low-pass"), "Frequency (Hz or e.g. 6.5k):", juce::MessageBoxIconType::NoIcon);
    const auto id = h == 0 ? params::kHp : params::kLp;
    ed->addTextEditor("v", juce::String(proc.apvts.getRawParameterValue(id)->load(), 0));
    ed->addButton("OK", 1); ed->addButton("Cancel", 0);
    juce::Component::SafePointer<BandController> safe(this);
    ed->enterModalState(true, juce::ModalCallbackFunction::create([safe, ed, id](int r) {
        if (safe && r == 1) {
            const auto t = ed->getTextEditorContents("v");
            float v = t.getFloatValue(); if (t.containsIgnoreCase("k")) v *= 1000.0f;
            auto* p = safe->proc.apvts.getParameter(id);
            safe->proc.undo.beginNewTransaction();
            p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(2000.0f, 20000.0f, v))); p->endChangeGesture();
        }
    }), true);
}
} // namespace ess::ui
