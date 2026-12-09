#include "EssEditor.h"

using namespace peq::ui;
namespace ep = ess::params;
using ess::ui::kSignature;

void ess::ui::Knob::paint(juce::Graphics& g) {
    juce::Slider::paint(g);
    if (!meter) return;
    // detection level ring just inside the tick ring (helps setting the threshold)
    auto r = getLookAndFeel().getSliderLayout(*this).sliderBounds.toFloat().reduced(10.0f);
    const float rad = juce::jmin(r.getWidth(), r.getHeight()) * 0.5f + 1.0f;
    const auto c = r.getCentre(); const auto rp = getRotaryParameters();
    const float lv = juce::jlimit(0.0f, 1.0f, (meter() + 60.0f) / 60.0f);
    juce::Path p; p.addCentredArc(c.x, c.y, rad + 7, rad + 7, 0, rp.startAngleRadians, rp.startAngleRadians + lv * (rp.endAngleRadians - rp.startAngleRadians), true);
    g.setColour(juce::Colour(0xff7ee081).withAlpha(0.85f));
    g.strokePath(p, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

static void styleLabel(juce::Label& l, const juce::String& t, float size = 11.0f) {
    l.setText(t, juce::dontSendNotification); l.setJustificationType(juce::Justification::centred);
    l.setFont(juce::FontOptions(size, juce::Font::bold).withKerningFactor(0.12f)); l.setColour(juce::Label::textColourId, colours::gridText.brighter(0.25f));
}

EssEditor::EssEditor(EssProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 980))), savedH(int(p.uiState.getProperty("height", 600))),
      headerCtl(p.apvts, p.undo, p.uiState, ep::kBypass, kSignature), display(p), band(p) {
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p);
    lnf.signature = kSignature;
    setLookAndFeel(&lnf);
    addAndMakeVisible(display); addAndMakeVisible(band);

    struct K { ess::ui::Knob* k; juce::Label* l; const char* name; juce::String id; juce::uint32 col; };
    for (auto [k, l, name, id, col] : { K { &thr, &thrL, "THRESHOLD", ep::kThreshold, 0xffc58bff }, K { &range, &rangeL, "RANGE", ep::kRange, 0xffff7a8a },
                                        K { &lookahead, &laL, "LOOKAHEAD", ep::kLookahead, 0xff8fb8ff }, K { &link, &linkL, "STEREO LINK", ep::kLink, 0xff8fb8ff },
                                        K { &sAmt, &sL, "S", ep::kSAmount, 0xffffb44d }, K { &shAmt, &shL, "SH", ep::kShAmount, 0xffffb44d } }) {
        addAndMakeVisible(k); sAtt.push_back(peq::ui::attachKnob(p.apvts, id, *k));
        k->setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(col));
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id)))
            k->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
        styleLabel(*l, name); addAndMakeVisible(l);
    }
    thr.getProperties().set("minText", "-60 dB"); thr.getProperties().set("maxText", "0 dB");
    range.getProperties().set("minText", "0 dB"); range.getProperties().set("maxText", "24 dB");
    thr.meter = [this] { return proc.engine.meterDetectDb.load(); };
    thr.setTooltip("Level above which sibilants are reduced; the green ring shows the detection level. Lower = more de-essing (default -20 dB)");
    range.setTooltip("Maximum reduction applied to a sibilant (0-24 dB, default 12 dB)");
    lookahead.setTooltip("Shifts the detection ahead of the audio so reduction starts before the sibilant (0-15 ms); latency stays constant");
    link.setTooltip("How strongly both channels share the same reduction: 100 % = linked, 0 % = each channel on its own");
    sAmt.setTooltip("Strength for bright S sounds (spectral centroid above ~5 kHz)");
    shAmt.setTooltip("Strength for darker SH sounds (centroid ~2.5-4.5 kHz); lower the detection band to ~2 kHz to catch them");
    input.setTooltip("Input gain before the de-esser (-24 to +24 dB); changes how hard the threshold is hit");
    output.setTooltip("Output gain after the de-esser (-24 to +24 dB)");
    for (auto [s, id, nm] : { std::tuple { &input, ep::kInput, "IN" }, std::tuple { &output, ep::kOutput, "OUT" } }) {
        s->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0); s->setTextValueSuffix(" dB");
        s->setColour(juce::Slider::trackColourId, kSignature.withAlpha(0.35f)); s->setColour(juce::Slider::backgroundColourId, juce::Colour(0xff15181d));
        s->setColour(juce::Slider::textBoxTextColourId, colours::curve);
        sAtt.push_back(peq::ui::attachKnob(p.apvts, id, *s)); addAndMakeVisible(s);
    }
    for (auto [l, t] : { std::pair { &modeL, "MODE" }, std::pair { &procL, "PROCESSING" }, std::pair { &scL, "SIDE CHAIN" } }) { styleLabel(*l, t, 10.5f); addAndMakeVisible(l); }
    for (auto [l, t] : { std::pair { &osL, "Oversampling" }, std::pair { &inL, "Input" }, std::pair { &outL, "Output" } }) {
        l->setText(t, juce::dontSendNotification); l->setFont(juce::FontOptions(11.5f)); l->setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
        l->setJustificationType(juce::Justification::centredRight); addAndMakeVisible(l);
    }
    oversampling.addItemList({ "Off", "2x", "4x" }, 1); stereoMode.addItemList({ "Stereo", "Mid only", "Side only" }, 1);
    cAtt.push_back(std::make_unique<CA>(p.apvts, ep::kOversampling, oversampling)); cAtt.push_back(std::make_unique<CA>(p.apvts, ep::kStereoMode, stereoMode));
    oversampling.setTooltip("Linear-phase oversampling around the gain stage (Off / 2x / 4x); adds latency. Needs lookahead on");
    stereoMode.setTooltip("Which part of the signal is de-essed: full stereo, only the mid (centre) or only the side");
    addAndMakeVisible(oversampling); addAndMakeVisible(stereoMode);

    // segmented groups (radio-like, driven by choice parameters)
    auto group = [this](std::initializer_list<juce::TextButton*> bs, int gid) {
        const int n = int(bs.size()); int i = 0;
        for (auto* b : bs) {
            b->setRadioGroupId(gid); b->setClickingTogglesState(false);
            b->setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < n - 1 ? juce::Button::ConnectedOnRight : 0));
            b->setColour(juce::TextButton::buttonOnColourId, kSignature); addAndMakeVisible(b); ++i;
        }
    };
    group({ &vocalB, &allroundB }, 1); group({ &wideB, &splitB, &specB }, 2); group({ &scInB, &scExtB }, 3);
    vocalB.onClick = [this] { setChoice(ep::kMode, 1); }; allroundB.onClick = [this] { setChoice(ep::kMode, 0); };
    wideB.onClick = [this] { setChoice(ep::kProcessing, 0); }; splitB.onClick = [this] { setChoice(ep::kProcessing, 1); }; specB.onClick = [this] { setChoice(ep::kProcessing, 2); };
    scInB.onClick = [this] { setChoice(ep::kSidechain, 0); }; scExtB.onClick = [this] { setChoice(ep::kSidechain, 1); };
    vocalB.setTooltip("Single Vocal: sibilance-aware detection that leaves voiced sounds alone, even bright ones (+10 ms latency)");
    allroundB.setTooltip("Allround: classic level detection in the band (works like a high-frequency limiter), for any source");
    wideB.setTooltip("Wide band: the whole signal is turned down while a sibilant is reduced");
    splitB.setTooltip("Split band: only the range above the detection high-pass is reduced (linear phase)");
    scInB.setTooltip("Detect from the plug-in's own input");
    scExtB.setTooltip("Detect from the external side-chain input");
    specB.setTooltip("Spectral: reduces only the frequencies the sibilant occupies (keeps air and harmonics)");
    auditionB.setClickingTogglesState(false); auditionB.setColour(juce::TextButton::buttonOnColourId, kSignature);
    auditionB.setTooltip("Listen to the detection band (trigger)");
    auditionB.onClick = [this] { setChoice(ep::kListen, int(proc.apvts.getRawParameterValue(ep::kListen)->load()) == 1 ? 0 : 1); };
    deltaB.onColour = kSignature; deltaB.setTooltip("Hear only what is removed (delta)");
    deltaB.onClick = [this] { setChoice(ep::kListen, int(proc.apvts.getRawParameterValue(ep::kListen)->load()) == 2 ? 0 : 2); };
    addAndMakeVisible(auditionB); addAndMakeVisible(deltaB);

    autoThr.setClickingTogglesState(true); autoThr.setColour(juce::TextButton::buttonOnColourId, kSignature);
    autoThr.setTooltip("Auto threshold: the threshold follows the running vocal level (same de-essing in quiet and loud parts)");
    autoThrAtt = std::make_unique<BA>(p.apvts, ep::kAutoThreshold, autoThr);
    laPower.setClickingTogglesState(true); laPower.onColour = kSignature; laPower.setTooltip("Lookahead on (off = zero latency, wide band, no oversampling)");
    laOnAtt = std::make_unique<BA>(p.apvts, ep::kLookaheadOn, laPower);
    learnB.setTooltip("Listen for 10 s and set the detection band and threshold from the sibilants found");
    learnB.onClick = [this] { proc.engine.requestLearn(10.0); lastLearn = proc.engine.learnReadyCount.load(); };
    statsB.setClickingTogglesState(true); statsB.setColour(juce::TextButton::buttonOnColourId, kSignature);
    statsB.setToggleState(bool(p.uiState.getProperty("stats", true)), juce::dontSendNotification);
    statsB.setTooltip("Show each reduced sibilant with its reduction, plus a summary");
    statsB.onClick = [this] { proc.uiState.setProperty("stats", statsB.getToggleState(), nullptr); };
    for (juce::Component* c : { (juce::Component*) &laPower, (juce::Component*) &autoThr, (juce::Component*) &learnB, (juce::Component*) &statsB })
        addAndMakeVisible(c);
    lastLearn = proc.engine.learnReadyCount.load();
    addMouseListener(this, true);
    setResizable(true, true); setResizeLimits(900, 540, 2200, 1400);
    restoring = false;
    setSize(juce::jlimit(900, 2200, savedW), juce::jlimit(540, 1400, savedH));
    timerCallback();
    startTimerHz(30);
}

EssEditor::~EssEditor() { removeMouseListener(this); setLookAndFeel(nullptr); }
void EssEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

void EssEditor::setChoice(const juce::String& id, int v) {
    auto* p = proc.apvts.getParameter(id); proc.undo.beginNewTransaction();
    p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(float(v))); p->endChangeGesture();
}

void EssEditor::applyLearn() {
    const auto sug = proc.engine.learnSuggestion();
    if (!sug.valid) { learnB.setButtonText("NO SIBILANTS"); return; }
    proc.undo.beginNewTransaction();
    auto set = [this](const juce::String& id, float v) { auto* p = proc.apvts.getParameter(id); p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(v)); p->endChangeGesture(); };
    set(ep::kHp, float(sug.hpHz)); set(ep::kLp, float(sug.lpHz));
    const bool autoT = proc.apvts.getRawParameterValue(ep::kAutoThreshold)->load() > 0.5f;
    set(ep::kThreshold, float(autoT ? sug.thresholdDb - proc.engine.meterLoudnessDb.load() : sug.thresholdDb));
    learnB.setButtonText("LEARN");
}

void EssEditor::timerCallback() {
    if (const int lc = proc.engine.learnReadyCount.load(); lc != lastLearn) { lastLearn = lc; applyLearn(); }
    else if (const int pct = proc.engine.learnProgressPct.load(); pct > 0 && pct < 100) learnB.setButtonText(juce::String(pct) + " %");
    const auto get = [this](const juce::String& id) { return int(proc.apvts.getRawParameterValue(id)->load()); };
    const int m = get(ep::kMode), pr = get(ep::kProcessing), sc = get(ep::kSidechain), li = get(ep::kListen);
    vocalB.setToggleState(m == 1, juce::dontSendNotification); allroundB.setToggleState(m == 0, juce::dontSendNotification);
    wideB.setToggleState(pr == 0, juce::dontSendNotification); splitB.setToggleState(pr == 1, juce::dontSendNotification); specB.setToggleState(pr == 2, juce::dontSendNotification);
    scInB.setToggleState(sc == 0, juce::dontSendNotification); scExtB.setToggleState(sc == 1, juce::dontSendNotification);
    auditionB.setToggleState(li == 1, juce::dontSendNotification); deltaB.setToggleState(li == 2, juce::dontSendNotification);
    const bool la = laPower.getToggleState();
    for (juce::Component* c : { (juce::Component*) &wideB, (juce::Component*) &splitB, (juce::Component*) &specB, (juce::Component*) &oversampling, (juce::Component*) &lookahead }) c->setEnabled(la);
    // meters
    auto& e = proc.engine; auto fall = [](float& h, float v) { h = v > h ? v : std::max(v, h - 0.8f); };
    fall(inHold, e.meterInDb.load()); fall(outHold, e.meterOutDb.load());
    const float gr = -e.meterGrDb.load(); grHold = gr < grHold ? gr : std::min(0.0f, grHold + 0.3f);
    thr.repaint(); repaint(meters); repaint(status);
}

void EssEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Ess", kSignature);
    for (auto* r : { &pLeft, &pMid, &pRight }) drawPanel(g, r->toFloat());
    // LED meters: IN, OUT, GR
    auto m = meters.toFloat(); const float w = (m.getWidth() - 8) / 3;
    auto& e = proc.engine;
    const float vals[3] = { e.meterInDb.load(), e.meterOutDb.load(), -e.meterGrDb.load() }, holds[3] = { inHold, outHold, grHold };
    const char* names[3] = { "IN", "OUT", "GR" };
    for (int i = 0; i < 3; ++i) {
        auto col = m.removeFromLeft(w); m.removeFromLeft(4);
        g.setColour(colours::curve.withAlpha(0.9f)); g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText(holds[i] <= -89 ? juce::String("-inf") : juce::String(holds[i], 1), col.removeFromTop(14), juce::Justification::centred);
        g.setColour(colours::gridText); g.drawText(names[i], col.removeFromBottom(14), juce::Justification::centred);
        drawLedMeter(g, col.reduced(2, 2), vals[i], holds[i], i == 2 ? -24.0f : -60.0f, i == 2, i == 2 ? colours::reduction : kSignature);
    }
    // status bar
    const auto sb = status.toFloat();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff15181d), 0, sb.getY(), juce::Colour(0xff0f1115), 0, sb.getBottom(), false)); g.fillRect(sb);
    g.setColour(juce::Colours::white.withAlpha(0.05f)); g.drawHorizontalLine(int(sb.getY()), sb.getX(), sb.getRight());
    g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
    g.drawText(juce::String::formatted("%+.1f dB", proc.apvts.getRawParameterValue(ep::kInput)->load()), input.getBounds().translated(0, 0), juce::Justification::centred);
    g.drawText(juce::String::formatted("%+.1f dB", proc.apvts.getRawParameterValue(ep::kOutput)->load()), output.getBounds(), juce::Justification::centred);
    g.drawText("latency " + juce::String(proc.getLatencySamples()) + " smp", juce::Rectangle<float>(sb.getX() + 12, sb.getY(), 160, sb.getHeight()), juce::Justification::centredLeft);
}

void EssEditor::resized() {
    if (!restoring) { proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr); }
    auto r = getLocalBounds();
    header = r.removeFromTop(48);
    status = r.removeFromBottom(30);
    {   // header controls (right side)
        headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    }
    {   // status bar
        auto s = status.reduced(10, 4);
        output.setBounds(s.removeFromRight(110)); outL.setBounds(s.removeFromRight(56)); s.removeFromRight(16);
        input.setBounds(s.removeFromRight(110)); inL.setBounds(s.removeFromRight(46)); s.removeFromRight(16);
        oversampling.setBounds(s.removeFromRight(70)); osL.setBounds(s.removeFromRight(90));
    }
    r.reduce(12, 10);
    auto top = r.removeFromTop(int(r.getHeight() * 0.44f));
    meters = top.removeFromRight(96).reduced(4, 0); top.removeFromRight(8);
    display.setBounds(top);
    r.removeFromTop(12);
    const int lw = int(r.getWidth() * 0.42f), mw = int(r.getWidth() * 0.27f);
    pLeft = r.removeFromLeft(lw); r.removeFromLeft(10); pMid = r.removeFromLeft(mw); r.removeFromLeft(10); pRight = r;
    {   // left: hero knobs + band strip + audition
        auto a = pLeft.reduced(12, 8);
        auto strip = a.removeFromBottom(26); a.removeFromBottom(4);
        auditionB.setBounds(strip.withSizeKeepingCentre(110, 24));
        band.setBounds(a.removeFromBottom(std::max(46, a.getHeight() / 4))); a.removeFromBottom(6);
        auto k1 = a.removeFromLeft(a.getWidth() / 2), k2 = a;
        thrL.setBounds(k1.removeFromTop(16)); thr.setBounds(k1);
        rangeL.setBounds(k2.removeFromTop(16)); range.setBounds(k2);
        deltaB.setBounds(thr.getX() + 2, thr.getY() + 2, 28, 28);
        autoThr.setBounds(thr.getRight() - 52, thr.getY() + 4, 50, 20);
    }
    {   // middle: segmented groups
        auto a = pMid.reduced(14, 10); const int rowH = 26;
        modeL.setBounds(a.removeFromTop(16)); auto row = a.removeFromTop(rowH); vocalB.setBounds(row.removeFromLeft(row.getWidth() / 2)); allroundB.setBounds(row);
        a.removeFromTop(10);
        procL.setBounds(a.removeFromTop(16)); row = a.removeFromTop(rowH); const int third = row.getWidth() / 3;
        wideB.setBounds(row.removeFromLeft(third)); splitB.setBounds(row.removeFromLeft(third)); specB.setBounds(row);
        a.removeFromTop(10);
        scL.setBounds(a.removeFromTop(16)); row = a.removeFromTop(rowH); scInB.setBounds(row.removeFromLeft(row.getWidth() / 2)); scExtB.setBounds(row);
        a.removeFromTop(12);
        row = a.removeFromTop(rowH); learnB.setBounds(row.removeFromLeft(row.getWidth() / 2 - 3)); row.removeFromLeft(6); statsB.setBounds(row);
    }
    {   // right: link + stereo mode, lookahead (+ power), S / SH
        auto a = pRight.reduced(12, 8);
        auto top2 = a.removeFromTop(a.getHeight() / 2 + 6); a.removeFromTop(8);
        auto c1 = top2.removeFromLeft(top2.getWidth() / 2), c2 = top2;
        linkL.setBounds(c1.removeFromTop(16)); stereoMode.setBounds(c1.removeFromBottom(22).reduced(10, 0)); c1.removeFromBottom(4); link.setBounds(c1);
        c2.removeFromBottom(26);
        laL.setBounds(c2.removeFromTop(16)); lookahead.setBounds(c2); laPower.setBounds(lookahead.getRight() - 30, lookahead.getY(), 26, 26);
        auto c3 = a.removeFromLeft(a.getWidth() / 2), c4 = a;
        sL.setBounds(c3.removeFromTop(16)); sAmt.setBounds(c3); shL.setBounds(c4.removeFromTop(16)); shAmt.setBounds(c4);
    }
}
