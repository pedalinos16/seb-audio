#include "RiderEditor.h"

using namespace peq::ui;
namespace rp = rider::params;

static const juce::Colour kSignature { 0xffffd25e };   // Rider signature colour (design 2)

namespace rider::ui {
float RiderFader::yFor(float db) const { const auto r = getLocalBounds().toFloat().reduced(10, 18); return r.getCentreY() - db / float(kFaderRangeDb) * r.getHeight() * 0.5f; }
float RiderFader::dbFor(float y) const { const auto r = getLocalBounds().toFloat().reduced(10, 18); return juce::jlimit(-float(kFaderRangeDb), float(kFaderRangeDb), (r.getCentreY() - y) / (r.getHeight() * 0.5f) * float(kFaderRangeDb)); }
void RiderFader::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    const float cx = r.getCentreX(), lo = proc.apvts.getRawParameterValue(rp::kRangeMin)->load(), hi = proc.apvts.getRawParameterValue(rp::kRangeMax)->load();
    // allowed range: soft signature glow behind the slot
    const juce::Rectangle<float> band(cx - 16, yFor(hi), 32, yFor(lo) - yFor(hi));
    g.setGradientFill(juce::ColourGradient(kSignature.withAlpha(0.20f), cx, band.getY(), kSignature.withAlpha(0.06f), cx, band.getBottom(), false)); g.fillRoundedRectangle(band, 6);
    g.setColour(kSignature.withAlpha(0.35f)); g.drawRoundedRectangle(band, 6, 1.0f);
    const juce::Rectangle<float> slot(cx - 3, yFor(float(kFaderRangeDb)), 6, yFor(-float(kFaderRangeDb)) - yFor(float(kFaderRangeDb)));
    g.setColour(juce::Colours::black.withAlpha(0.7f)); g.fillRoundedRectangle(slot, 3);
    g.setColour(juce::Colours::white.withAlpha(0.06f)); g.drawRoundedRectangle(slot.expanded(0.5f), 3, 1.0f);
    g.setFont(juce::FontOptions(9.5f));
    for (int d = -24; d <= 24; d += 6) {
        const float y = yFor(float(d));
        g.setColour(colours::gridText); g.drawText((d > 0 ? "+" : "") + juce::String(d), juce::Rectangle<float>(r.getX() + 2, y - 6, 24, 12), juce::Justification::centredLeft);
        g.drawHorizontalLine(int(y), cx + 8, cx + 14);
    }
    const float ride = proc.engine.rideDb.load(), y = yFor(ride);
    const bool touch = proc.touching.load();
    {   // value trail from 0 dB to the cap
        const float y0 = yFor(0);
        g.setColour(kSignature.withAlpha(0.85f)); g.fillRoundedRectangle(juce::Rectangle<float>(cx - 2, std::min(y, y0), 4, std::abs(y - y0)), 2);
    }
    juce::Rectangle<float> cap(cx - 26, y - 12, 52, 24);
    juce::DropShadow(juce::Colours::black.withAlpha(0.6f), 8, { 0, 3 }).drawForRectangle(g, cap.toNearestInt());
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4a505b), cx, cap.getY(), juce::Colour(0xff1f232a), cx, cap.getBottom(), false)); g.fillRoundedRectangle(cap, 5);
    g.setColour(juce::Colours::white.withAlpha(0.18f)); g.drawRoundedRectangle(cap.reduced(0.5f), 5, 1.0f);
    const auto lc = touch ? juce::Colour(0xffffffff) : kSignature;
    g.setColour(lc.withAlpha(0.3f)); g.fillRect(cap.withSizeKeepingCentre(44, 6));
    g.setColour(lc); g.fillRect(cap.withSizeKeepingCentre(40, 2));
    g.setColour(colours::curve); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    g.drawText(juce::String(ride, 1) + " dB", r.withHeight(16).translated(0, r.getHeight() - 16), juce::Justification::centred);
}
void RiderFader::mouseDown(const juce::MouseEvent& e) {
    auto* p = proc.apvts.getParameter(rp::kFader);
    grabOffset = e.position.y - yFor(proc.engine.rideDb.load());
    if (std::abs(grabOffset) > 12) grabOffset = 0;
    proc.undo.beginNewTransaction(); p->beginChangeGesture(); proc.touching = true;
    mouseDrag(e);
}
void RiderFader::mouseDrag(const juce::MouseEvent& e) {
    auto* p = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(rp::kFader));
    p->setValueNotifyingHost(p->convertTo0to1(dbFor(e.position.y - grabOffset))); repaint();
}
void RiderFader::mouseUp(const juce::MouseEvent&) { proc.touching = false; proc.apvts.getParameter(rp::kFader)->endChangeGesture(); repaint(); }
void RiderFader::mouseDoubleClick(const juce::MouseEvent&) {
    auto* p = proc.apvts.getParameter(rp::kFader); p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(0.0f)); p->endChangeGesture();
}

void RideDisplay::pull() {
    auto& e = proc.engine; const int w = e.histWrite.load(std::memory_order_acquire);
    if (w - lastRead > rider::RiderEngine::kHist) lastRead = w - rider::RiderEngine::kHist;
    for (; lastRead < w; ++lastRead) { pts[size_t(head)] = e.hist[size_t(lastRead % rider::RiderEngine::kHist)]; head = (head + 1) % int(pts.size()); }
}
void RideDisplay::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    drawGraphBackground(g, r, 8);
    const auto plot = r.reduced(30, 10);
    auto yL = [&](float db) { return plot.getY() + plot.getHeight() * juce::jlimit(0.0f, 1.0f, -db / 60.0f); };
    auto yR = [&](float db) { return plot.getCentreY() - db / float(kFaderRangeDb) * plot.getHeight() * 0.5f; };
    g.setFont(juce::FontOptions(9.5f));
    for (int d = 0; d >= -60; d -= 12) { g.setColour(colours::grid); g.drawHorizontalLine(int(yL(float(d))), plot.getX(), plot.getRight());
        g.setColour(colours::gridText); g.drawText(juce::String(d), juce::Rectangle<float>(r.getX() + 2, yL(float(d)) - 6, 26, 12), juce::Justification::centredRight); }
    for (int d = -24; d <= 24; d += 12) { g.setColour(kSignature.withAlpha(0.75f)); g.drawText((d > 0 ? "+" : "") + juce::String(d), juce::Rectangle<float>(plot.getRight() + 3, yR(float(d)) - 6, 26, 12), juce::Justification::centredLeft); }
    const int N = int(pts.size()); const float dx = plot.getWidth() / float(N);
    auto at = [&](int k) -> const rider::RiderEngine::HistPoint& { return pts[size_t((head + k) % N)]; };
    juce::Path voc, mus, tgt, ride; bool ms = false;
    voc.startNewSubPath(plot.getX(), plot.getBottom());
    for (int k = 0; k < N; ++k) {
        const auto& p = at(k); const float x = plot.getX() + k * dx;
        voc.lineTo(x, yL(p.vocal));
        if (p.music > -100) { if (!ms) { mus.startNewSubPath(x, yL(p.music)); ms = true; } else mus.lineTo(x, yL(p.music)); }
        if (k == 0) { tgt.startNewSubPath(x, yL(p.target)); ride.startNewSubPath(x, yR(p.ride)); } else { tgt.lineTo(x, yL(p.target)); ride.lineTo(x, yR(p.ride)); }
        if (p.active) { g.setColour(juce::Colour(0xff7ee081).withAlpha(0.06f)); g.fillRect(juce::Rectangle<float>(x, plot.getY(), dx + 0.5f, plot.getHeight())); }
    }
    voc.lineTo(plot.getRight(), plot.getBottom()); voc.closeSubPath();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff9aa6b8).withAlpha(0.55f), 0, plot.getY(), juce::Colour(0xff9aa6b8).withAlpha(0.10f), 0, plot.getBottom(), false)); g.fillPath(voc);
    g.setColour(juce::Colour(0xff6f7a8b)); g.strokePath(mus, juce::PathStrokeType(1.0f));
    g.setColour(colours::accent); { juce::Path d; const float dash[] = { 5, 4 }; juce::PathStrokeType(1.2f).createDashedStroke(d, tgt, dash, 2); g.fillPath(d); }
    strokeGlow(g, ride, kSignature, 2.0f);
    g.setFont(juce::FontOptions(10.5f));
    {   // legend
        const juce::Rectangle<float> box(plot.getX() + 6, plot.getY() + 6, 270, 20);
        g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRoundedRectangle(box, 5);
        auto t = box.reduced(8, 0);
        const std::pair<juce::Colour, const char*> items[] = { { juce::Colour(0xff9aa6b8), "vocal" }, { juce::Colour(0xff6f7a8b), "music" },
                                                                { colours::accent, "target" }, { kSignature, "ride (right scale)" } };
        for (auto& [c, n] : items) { g.setColour(c); g.fillEllipse(t.removeFromLeft(7).withSizeKeepingCentre(7, 7)); t.removeFromLeft(4);
                                     g.setColour(colours::curve.withAlpha(0.85f)); const float w = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), n) + 12;
                                     g.drawText(n, t.removeFromLeft(w), juce::Justification::centredLeft); }
    }
}
} // namespace rider::ui

RiderEditor::RiderEditor(RiderProcessor& p) : AudioProcessorEditor(p), proc(p), headerCtl(p.apvts, p.undo, p.uiState, rp::kBypass, kSignature), fader(p), display(p) {
    lnf.signature = kSignature;
    setLookAndFeel(&lnf);
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p); addAndMakeVisible(fader); addAndMakeVisible(display);
    styleCaption(modeL, "MODE", 10.5f); styleCaption(speedL, "SPEED", 10.5f); styleCaption(faderL, "RIDE FADER", 10.5f);
    for (auto* l : { &modeL, &speedL, &faderL }) addAndMakeVisible(l);
    const std::tuple<juce::String, const char*, juce::uint32> ks[] = {
        { rp::kTarget, "TARGET", 0xffffd25e }, { rp::kVocalSens, "VOCAL SENS", 0xff7ee081 }, { rp::kMusicSens, "MUSIC SENS", 0xff8a96a8 },
        { rp::kRangeMin, "RANGE MIN", 0xffffb44d }, { rp::kRangeMax, "RANGE MAX", 0xffffb44d }, { rp::kLookahead, "LOOKAHEAD", 0xffb48cff }, { rp::kOut, "OUTPUT", 0xff4fe0d0 } };
    const char* const knobTips[] = {
        "Level the vocal is ridden to (K-weighted, -42 to 0 dB). Set it after VOCAL SENS so the vocal sits right in the mix.",
        "Vocal detector: set it first so the vocal LED lights only on words, not on breaths or spill. Higher values detect quieter parts.",
        "How much the target follows the music on the side-chain input: -12 dB = not at all, +12 dB = fully. Needs MUSIC SIDE CHAIN.",
        "Lowest fader position: Ride never turns the vocal down by more than this (0 to -24 dB).",
        "Highest fader position: Ride never turns the vocal up by more than this (0 to +24 dB).",
        "Lets the ride start before a phrase (0-50 ms). Adds the same latency.",
        "Output level after the ride (-24 to +24 dB)." };
    for (auto& [id, nm, col] : ks) {
        LabeledKnob lk; lk.knob = std::make_unique<rider::ui::Knob>(); lk.label = std::make_unique<juce::Label>();
        styleCaption(*lk.label, nm, 10.0f); lk.label->setMinimumHorizontalScale(0.7f);
        lk.knob->setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(col));
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id))) lk.knob->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
        lk.knob->setTooltip(knobTips[knobs.size()]);
        sAtt.push_back(peq::ui::attachKnob(p.apvts, id, *lk.knob));
        addAndMakeVisible(*lk.knob); addAndMakeVisible(*lk.label); knobs.push_back(std::move(lk));
    }
    knobs[0].knob->getProperties().set("hero", true); knobs[0].knob->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 18);
    makeSegmented({ &offB, &writeB, &readB }, kSignature); makeSegmented({ &slowB, &fastB }, kSignature);
    musicB.setColour(juce::TextButton::buttonOnColourId, kSignature);
    for (auto [b, v] : { std::pair { &offB, 0 }, std::pair { &writeB, 1 }, std::pair { &readB, 2 } }) {
        b->setRadioGroupId(10); b->setClickingTogglesState(true); b->onClick = [this, v] { setChoice(rp::kMode, v); }; addAndMakeVisible(b);
    }
    writeB.setTooltip("Write: arm the track for automation write in the host; the ride is recorded on the 'Ride Fader' lane");
    readB.setTooltip("Read: the Ride fader follows the host automation (edit it there)");
    offB.setTooltip("Off: rides live, without writing or reading automation");
    slowB.setTooltip("Slow: 300 ms detector and gentle, smooth riding (default)");
    fastB.setTooltip("Fast: 80 ms detector and quicker riding that follows fast level changes");
    fader.setTooltip("Ride fader: shows the ride. Drag to override by hand; riding resumes on release (recorded in Write mode). Double-click: 0 dB.");
    for (auto [b, v] : { std::pair { &slowB, 0 }, std::pair { &fastB, 1 } }) { b->setRadioGroupId(11); b->setClickingTogglesState(true); b->onClick = [this, v] { setChoice(rp::kAttack, v); }; addAndMakeVisible(b); }
    musicB.setClickingTogglesState(true); bAtt.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, rp::kUseMusic, musicB)); addAndMakeVisible(musicB);
    musicB.setTooltip("Adapt the target to the music on the side-chain input (route the instrumental bus there)");
    setWantsKeyboardFocus(true); setResizable(true, true); setResizeLimits(940, 540, 2000, 1400);
    setSize(std::max(940, int(p.uiState.getProperty("width", 980))), std::max(540, int(p.uiState.getProperty("height", 600))));
    timerCallback(); startTimerHz(30);
}
RiderEditor::~RiderEditor() { setLookAndFeel(nullptr); }

void RiderEditor::setChoice(const juce::String& id, int v) {
    auto* p = proc.apvts.getParameter(id); proc.undo.beginNewTransaction();
    p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(float(v))); p->endChangeGesture();
}
void RiderEditor::timerCallback() {
    display.pull(); display.repaint(); fader.repaint();
    const int mode = int(proc.apvts.getRawParameterValue(rp::kMode)->load()), atk = int(proc.apvts.getRawParameterValue(rp::kAttack)->load());
    (mode == 0 ? offB : mode == 1 ? writeB : readB).setToggleState(true, juce::dontSendNotification);
    (atk == 0 ? slowB : fastB).setToggleState(true, juce::dontSendNotification);
    auto fall = [](float& m, float v) { m = v > m ? v : std::max(v, m - 1.2f); };
    fall(inM, proc.engine.inPeakDb.load()); fall(outM, proc.engine.outPeakDb.load());
    repaint(meterArea); repaint(ledArea);
}
bool RiderEditor::keyPressed(const juce::KeyPress& k) {
    if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'Z') { if (k.getModifiers().isShiftDown()) proc.undo.redo(); else proc.undo.undo(); return true; }
    return false;
}
void RiderEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Ride", kSignature);
    drawPanel(g, faderPanel.toFloat()); drawPanel(g, knobArea.toFloat());
    juce::DropShadow(juce::Colours::black.withAlpha(0.5f), 12, { 0, 3 }).drawForRectangle(g, display.getBounds());
    drawStatusBar(g, status);
    auto m = meterArea.toFloat(); const float w = (m.getWidth() - 4) / 2;
    const float vals[2] = { inM, outM }; const char* names[2] = { "IN", "OUT" };
    for (int i = 0; i < 2; ++i) {
        auto col = m.removeFromLeft(w); m.removeFromLeft(4);
        g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.0f, juce::Font::bold)); g.drawText(names[i], col.removeFromBottom(14), juce::Justification::centred);
        drawLedMeter(g, col.reduced(1, 2), vals[i], vals[i], -60.0f, false, i == 0 ? juce::Colour(0xff9aa6b8) : kSignature);
    }
    auto l = ledArea.toFloat();
    auto led = [&](juce::Rectangle<float> r, bool on, juce::Colour c, const juce::String& t) {
        auto d = r.removeFromLeft(12).withSizeKeepingCentre(9, 9);
        if (on) { g.setColour(c.withAlpha(0.3f)); g.fillEllipse(d.expanded(4)); }
        g.setColour(on ? c : juce::Colour(0xff2a2f38)); g.fillEllipse(d);
        g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f)); g.drawText(t, r.translated(4, 0), juce::Justification::centredLeft);
    };
    led(l.removeFromLeft(80), proc.engine.vocalActive.load(), juce::Colour(0xff7ee081), "vocal");
    led(l.removeFromLeft(140), proc.engine.musicConnected.load(), juce::Colour(0xff9fd3ff), "music connected");
}
void RiderEditor::resized() {
    proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr);
    auto r = getLocalBounds();
    header = r.removeFromTop(48);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    {
        auto h = header.reduced(12, 9); h.removeFromLeft(250);
        modeL.setBounds({}); for (auto* b : { &offB, &writeB, &readB }) b->setBounds(h.removeFromLeft(58));
    }
    status = r.removeFromBottom(32);
    {
        auto s = status.reduced(10, 4);
        speedL.setBounds(s.removeFromLeft(48)); for (auto* b : { &slowB, &fastB }) b->setBounds(s.removeFromLeft(54)); s.removeFromLeft(16);
        musicB.setBounds(s.removeFromLeft(150)); s.removeFromLeft(16);
        ledArea = s.removeFromLeft(240);
    }
    r.reduce(10, 8);
    knobArea = r.removeFromBottom(juce::jlimit(140, 170, r.getHeight() / 3)); r.removeFromBottom(10);
    {
        auto kr = knobArea.reduced(10, 8);
        const int heroW = juce::jmin(kr.getHeight() + 20, kr.getWidth() / 4);
        { auto c = kr.removeFromLeft(heroW); knobs[0].label->setBounds(c.removeFromTop(15)); knobs[0].knob->setBounds(c); }
        const int kw = kr.getWidth() / int(knobs.size() - 1);
        for (size_t i = 1; i < knobs.size(); ++i) { auto c = kr.removeFromLeft(kw).reduced(3, 0); c = c.withSizeKeepingCentre(c.getWidth(), juce::jmin(c.getHeight(), 112));
                                                   knobs[i].label->setBounds(c.removeFromTop(14)); knobs[i].knob->setBounds(c); }
    }
    faderPanel = r.removeFromRight(190); r.removeFromRight(10);
    {
        auto f = faderPanel.reduced(10, 8);
        faderL.setBounds(f.removeFromTop(15));
        meterArea = f.removeFromRight(46);
        fader.setBounds(f.reduced(4, 0));
    }
    display.setBounds(r);
}
