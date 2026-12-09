#include "PressEditor.h"

using namespace peq::ui;
namespace pp = press::params;

static const juce::Colour kSignature { 0xff8be37a };   // Press signature colour (design 2)

PressEditor::PressEditor(PressProcessor& p) : AudioProcessorEditor(p), proc(p), headerCtl(p.apvts, p.undo, p.uiState, pp::kBypass, kSignature),
                                              assist(DynAssistPanel::Host { p.apvts, p.undo, p.uiState, p.assistFifo, p.assistActive, p.currentRate,
                                                                            peq::assist::DynPlugin::Press, [&p] { return p.getMainBusNumInputChannels(); } }),
                                              knee(p), history(p), scMeter(p), scEq(p) {
    lnf.signature = kSignature;
    setLookAndFeel(&lnf);
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p);
    for (juce::Component* c : { (juce::Component*) &knee, (juce::Component*) &history, (juce::Component*) &scMeter }) addAndMakeVisible(c);
    addChildComponent(scEq);
    styleDesc.setFont(juce::FontOptions(11.5f)); styleDesc.setColour(juce::Label::textColourId, colours::gridText.brighter(0.15f));
    styleDesc.setJustificationType(juce::Justification::topLeft); addAndMakeVisible(styleDesc);
    styleCaption(styleL, "STYLE"); styleCaption(charL, "CHARACTER"); addAndMakeVisible(styleL); addAndMakeVisible(charL);
    for (auto [l, t] : { std::pair { &osL, "Oversampling" }, std::pair { &stereoL, "Stereo" }, std::pair { &scL, "Side chain" }, std::pair { &listenL, "Listen" } }) {
        l->setText(t, juce::dontSendNotification); l->setFont(juce::FontOptions(11.5f)); l->setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
        l->setJustificationType(juce::Justification::centredRight); addAndMakeVisible(l);
    }
    const std::tuple<juce::String, const char*, juce::uint32> ks[] = {
        { pp::kThreshold, "THRESHOLD", 0xff4fc3f7 }, { pp::kRatio, "RATIO", 0xff4fc3f7 }, { pp::kKnee, "KNEE", 0xff4fc3f7 }, { pp::kRange, "RANGE", 0xff4fc3f7 },
        { pp::kAttack, "ATTACK", 0xff7ee081 }, { pp::kRelease, "RELEASE", 0xff7ee081 }, { pp::kHold, "HOLD", 0xff7ee081 },
        { pp::kLookahead, "LOOKAHEAD", 0xffffb44d }, { pp::kLookaheadMax, "LA MAX", 0xffffb44d }, { pp::kMakeup, "MAKEUP", 0xff4fe0d0 },
        { pp::kMix, "DRY/WET", 0xff4fe0d0 }, { pp::kOut, "OUTPUT", 0xff4fe0d0 }, { pp::kDrive, "DRIVE", 0xffff8a5c }, { pp::kLink, "LINK", 0xffb48cff } };
    const char* const knobTips[] = {
        "Level above which the compressor reduces the gain (-60 to 0 dB). Lower = more compression. Upward style: raises the level below it.",
        "Amount of compression above the threshold: at 4:1, 4 dB more input gives 1 dB more output. inf:1 acts as a limiter.",
        "Width of the soft transition around the threshold: 0 dB = hard knee, up to 72 dB = very gentle. Some styles set a minimum.",
        "Maximum gain change in dB: the compressor never reduces (or raises) more than this. Low values give gentle, capped compression.",
        "How fast the gain reduction sets in (0.005 to 250 ms). Longer lets transients through for more punch, shorter catches peaks.",
        "How fast the gain recovers after the level drops (5 ms to 2.5 s). Short is lively but can pump, long is smoother.",
        "Holds the gain reduction for this time (0-500 ms) before the release starts.",
        "Starts the gain reduction before a transient arrives (0-20 ms), limited to LA MAX. Catches fast peaks more cleanly.",
        "Maximum lookahead: sets the latency reported to the host. LOOKAHEAD can then be changed smoothly up to this value.",
        "Gain after the compression to bring the level back up (-36 to +36 dB). Added on top of AUTO GAIN.",
        "Mix of compressed and dry signal. Below 100 % gives parallel compression.",
        "Final output level (-36 to +36 dB).",
        "Amount of saturation for the selected character (0-24 dB). No effect while Character is Off.",
        "Stereo link of the two detectors: 100 % = same gain reduction on both channels (or mid and side), 0 % = independent." };
    for (auto& [id, nm, col] : ks) {
        LabeledKnob lk; lk.knob = std::make_unique<press::ui::Knob>(); lk.label = std::make_unique<juce::Label>();
        styleCaption(*lk.label, nm, 10.0f); lk.label->setMinimumHorizontalScale(0.7f);
        lk.knob->setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(col));
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id)))
            lk.knob->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
        lk.knob->setTooltip(knobTips[knobs.size()]);
        sAtt.push_back(peq::ui::attachKnob(p.apvts, id, *lk.knob));
        addAndMakeVisible(*lk.knob); addAndMakeVisible(*lk.label); knobs.push_back(std::move(lk));
    }
    ratioTip = knobs[1].knob->getTooltip(); kneeTip = knobs[2].knob->getTooltip();   // knobs: 0 threshold, 1 ratio, 2 knee, ...
    for (int i : { 0, 1 }) { knobs[size_t(i)].knob->getProperties().set("hero", true); knobs[size_t(i)].knob->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 18);
                             knobs[size_t(i)].knob->setColour(juce::Slider::rotarySliderFillColourId, kSignature); }
    knobs[0].knob->getProperties().set("minText", "-60 dB");
    knobs[1].knob->getProperties().set("minText", "1:1"); knobs[1].knob->getProperties().set("maxText", "inf");
    style.addItemList(pp::styleNames(), 1); character.addItemList({ "Off", "Tube", "Diode", "Bright" }, 1);
    oversampling.addItemList({ "Off", "2x", "4x", "8x", "16x", "32x" }, 1); stereo.addItemList(pp::kStereoNames, 1);
    for (auto [c, id] : { std::pair { &style, pp::kStyle }, std::pair { &character, pp::kCharacter }, std::pair { &oversampling, pp::kOversampling }, std::pair { &stereo, pp::kStereo } }) {
        cAtt.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, id, *c)); addAndMakeVisible(c);
    }
    for (auto [b, id] : { std::pair { (juce::Button*) &scB, pp::kSidechain }, std::pair { (juce::Button*) &listenB, pp::kScListen }, std::pair { (juce::Button*) &autoRelB, pp::kAutoRelease },
                          std::pair { (juce::Button*) &autoGainB, pp::kAutoGain }, std::pair { (juce::Button*) &postB, pp::kCharPost } }) {
        b->setClickingTogglesState(true); b->setColour(juce::TextButton::buttonOnColourId, kSignature);
        bAtt.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, id, *b)); addAndMakeVisible(b);
    }
    listenB.onColour = kSignature; listenB.setTooltip("Listen to the side chain");
    style.setTooltip("Compressor style: sets detector, topology, knee and release behaviour. The description of the style is shown below.");
    character.setTooltip("Analog-style saturation: Tube (even harmonics), Diode (odd harmonics), Bright (high-frequency emphasis). Amount with DRIVE.");
    oversampling.setTooltip("Oversampling of the gain stage and character (up to 32x): less aliasing from fast gain changes and saturation; costs CPU and latency.");
    stereo.setTooltip("Stereo mode: Stereo, Mid/Side, Mid or Side only, or Mid > Side / Side > Mid (one part's level controls the other's compression).");
    scIn.setTooltip("Side chain from the plug-in's own input (normal compression)");
    scB.setTooltip("External side chain: the compressor reacts to the host's side-chain input, e.g. a kick for ducking");
    eqB.setTooltip("Show the side-chain EQ: filters only the detector signal, e.g. a low cut so bass does not trigger the compression");
    autoRelB.setTooltip("Program-dependent release: faster after short percussive peaks, slower on sustained material");
    autoGainB.setTooltip("Automatic makeup gain: compensates half of the gain reduction a 0 dBFS signal would get (follows threshold, ratio, knee)");
    makeSegmented({ &scIn, &scB }, kSignature);
    scIn.onClick = [this] { auto* q = proc.apvts.getParameter(pp::kSidechain); proc.undo.beginNewTransaction(); q->beginChangeGesture(); q->setValueNotifyingHost(0.0f); q->endChangeGesture(); };
    addAndMakeVisible(scIn);
    eqB.setColour(juce::TextButton::buttonOnColourId, kSignature);
    postB.setTooltip("Character after the compression (otherwise before)");
    eqB.setClickingTogglesState(true); eqB.setToggleState(bool(p.uiState.getProperty("showScEq", false)), juce::dontSendNotification);
    eqB.onClick = [this] { proc.uiState.setProperty("showScEq", eqB.getToggleState(), nullptr); scEq.setVisible(eqB.getToggleState()); history.setVisible(!eqB.getToggleState()); };
    scEq.setVisible(eqB.getToggleState()); history.setVisible(!eqB.getToggleState());
    addAndMakeVisible(eqB);
    // Mixing Assist: side panel right of the displays (docs/MIX_ASSIST.md, "Dynamics assists")
    assistB.setClickingTogglesState(true);
    assistB.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffe8e2a0).withAlpha(0.45f));
    assistB.setToggleState(bool(p.uiState.getProperty("assistOpen", false)), juce::dontSendNotification);
    assistB.setTooltip("Mixing Assist: listens to the track and proposes a starting compressor setting for the chosen source (vocal, drums, ...)");
    assistB.onClick = [this] {
        const bool on = assistB.getToggleState();
        proc.uiState.setProperty("assistOpen", on, nullptr); assist.setVisible(on);
        if (on && getWidth() < 1300) setSize(1300, getHeight()); else resized();
    };
    addAndMakeVisible(assistB);
    addChildComponent(assist); assist.setVisible(assistB.getToggleState());
    setWantsKeyboardFocus(true);
    setResizable(true, true); setResizeLimits(980, 620, 2400, 1500);
    setSize(std::max(assistB.getToggleState() ? 1300 : 980, int(p.uiState.getProperty("width", 1060))), std::max(620, int(p.uiState.getProperty("height", 680))));
    applyStyleLocks(juce::jlimit(0, press::kNumStyles - 1, int(proc.apvts.getRawParameterValue(pp::kStyle)->load())));   // correct from the first frame
    startTimerHz(30);
}

PressEditor::~PressEditor() { setLookAndFeel(nullptr); }

// Styles with a fixed ratio (today "Vocal") set Ratio and Knee themselves and the engine ignores both knobs
// (press::withStyleLocks): grey them out and say why in their help text, so nobody turns knobs that do nothing.
void PressEditor::applyStyleLocks(int st) {
    const auto& s = press::kStyles[st];
    const bool locked = s.fixedRatio > 0;
    if (lockKnown && locked == ratioKneeLocked && (!locked || st == lockedStyle)) return;
    lockKnown = true; ratioKneeLocked = locked; lockedStyle = st;
    for (int i : { 1, 2 }) {
        knobs[size_t(i)].knob->setEnabled(!locked);
        knobs[size_t(i)].knob->setAlpha(locked ? 0.45f : 1.0f); knobs[size_t(i)].label->setAlpha(locked ? 0.45f : 1.0f);
    }
    const juce::String why = juce::String("Locked by the style \"") + s.name + "\": it sets its own ";
    knobs[1].knob->setTooltip(locked ? why + "Ratio (" + juce::String(s.fixedRatio, 1) + ":1)." : ratioTip);
    knobs[2].knob->setTooltip(locked ? why + "Knee." : kneeTip);
    repaint();
}

void PressEditor::timerCallback() {
    auto& e = proc.engine;
    history.pull(); history.repaint(); knee.repaint();
    auto fall = [](float& m, float v) { m = v > m ? v : std::max(v, m - 1.2f); };
    fall(inM, e.inPeakDb.load()); fall(outM, e.outPeakDb.load()); fall(scMeter.level, e.scPeakDb.load()); scMeter.repaint();
    grM = e.grDb.load();
    if (grM < grHold) { grHold = grM; holdAge = 0; } else if (++holdAge > 60) grHold = std::min(0.0f, grHold + 0.3f);
    const int st = juce::jlimit(0, press::kNumStyles - 1, int(proc.apvts.getRawParameterValue(pp::kStyle)->load()));
    styleDesc.setText(press::kStyles[st].description, juce::dontSendNotification);
    applyStyleLocks(st);
    scIn.setToggleState(!scB.getToggleState(), juce::dontSendNotification);
    repaint(meterArea);
}

bool PressEditor::keyPressed(const juce::KeyPress& k) {
    if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'Z') { if (k.getModifiers().isShiftDown()) proc.undo.redo(); else proc.undo.undo(); return true; }
    return false;
}

void PressEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Press", kSignature);
    for (auto* r : { &meterPanel, &stylePanel, &mainPanel, &outPanel }) drawPanel(g, r->toFloat());
    for (juce::Component* c : { (juce::Component*) &knee, (juce::Component*) (history.isVisible() ? (juce::Component*) &history : (juce::Component*) &scEq) })
        juce::DropShadow(juce::Colours::black.withAlpha(0.5f), 12, { 0, 3 }).drawForRectangle(g, c->getBounds());
    drawStatusBar(g, status);
    if (proc.getLatencySamples() > 0) {
        g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
        g.drawText("latency " + juce::String(proc.getLatencySamples()) + " smp", status.reduced(12, 0), juce::Justification::centredRight);
    }
    auto m = meterArea; const int w = (m.getWidth() - 12) / 4;
    auto bar = [&](juce::Rectangle<int> r, float v, float lo, bool fromTop, juce::Colour c, const juce::String& lab, const juce::String& val) {
        auto rr = r.withTrimmedBottom(30).toFloat();
        drawLedMeter(g, rr, v, v, lo, fromTop, c);
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold)); g.setColour(colours::gridText); g.drawText(lab, r.withTop(r.getBottom() - 14), juce::Justification::centred);
        g.setColour(colours::curve); g.drawText(val, r.withTop(r.getBottom() - 28).withHeight(14), juce::Justification::centred);
    };
    auto& e = proc.engine;
    const double mom = e.loudness.momentary.load();
    bar(m.removeFromLeft(w), inM, -60, false, juce::Colour(0xff9aa6b8), "IN", juce::String(inM, 1)); m.removeFromLeft(4);
    bar(m.removeFromLeft(w), outM, -60, false, kSignature, "OUT", juce::String(outM, 1)); m.removeFromLeft(4);
    bar(m.removeFromLeft(w), grM, -30, true, colours::reduction, "GR", juce::String(grHold, 1)); m.removeFromLeft(4);
    bar(m, float(mom), -48, false, juce::Colour(0xff9fd3ff), "LUFS", mom < -199 ? juce::String("-inf") : juce::String(mom, 1));
}

void PressEditor::resized() {
    proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr);
    auto r = getLocalBounds();
    header = r.removeFromTop(48);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    status = r.removeFromBottom(32);
    {
        auto s = status.reduced(10, 4);
        osL.setBounds(s.removeFromLeft(86)); s.removeFromLeft(4); oversampling.setBounds(s.removeFromLeft(66)); s.removeFromLeft(14);
        stereoL.setBounds(s.removeFromLeft(46)); s.removeFromLeft(4); stereo.setBounds(s.removeFromLeft(110)); s.removeFromLeft(14);
        scL.setBounds(s.removeFromLeft(70)); s.removeFromLeft(4); scIn.setBounds(s.removeFromLeft(40)); scB.setBounds(s.removeFromLeft(44)); s.removeFromLeft(6);
        eqB.setBounds(s.removeFromLeft(66)); s.removeFromLeft(14);
        listenL.setBounds(s.removeFromLeft(44)); s.removeFromLeft(4); listenB.setBounds(s.removeFromLeft(26)); s.removeFromLeft(14);
        assistB.setBounds(s.removeFromLeft(70));
    }
    r.reduce(10, 8);
    if (assist.isVisible()) { assist.setBounds(r.removeFromRight(DynAssistPanel::kWidth)); r.removeFromRight(10); }
    auto bottom = r.removeFromBottom(juce::jlimit(200, 240, r.getHeight() * 2 / 5)); r.removeFromBottom(10);
    // display row: knee + side-chain meter | history | meters
    meterPanel = r.removeFromRight(170); r.removeFromRight(10);
    meterArea = meterPanel.reduced(10, 10);
    auto left = r.removeFromLeft(std::min(r.getHeight(), 260)); r.removeFromLeft(10);
    scMeter.setBounds(left.removeFromBottom(64).withSizeKeepingCentre(64, 64)); left.removeFromBottom(4);
    knee.setBounds(left);
    history.setBounds(r); scEq.setBounds(r);
    // bottom: style | main (threshold, ratio + timing) | output
    stylePanel = bottom.removeFromLeft(220); bottom.removeFromLeft(10);
    {
        auto a = stylePanel.reduced(12, 10);
        styleL.setBounds(a.removeFromTop(15)); style.setBounds(a.removeFromTop(26)); a.removeFromTop(4);
        auto tg = a.removeFromBottom(26); autoRelB.setBounds(tg.removeFromLeft(tg.getWidth() / 2 + 8)); tg.removeFromLeft(4); autoGainB.setBounds(tg);
        a.removeFromBottom(6);
        auto ch = a.removeFromBottom(26); a.removeFromBottom(2); charL.setBounds(a.removeFromBottom(15));
        character.setBounds(ch.removeFromLeft(ch.getWidth() - 56)); ch.removeFromLeft(4); postB.setBounds(ch);
        a.removeFromBottom(4); styleDesc.setBounds(a);
    }
    outPanel = bottom.removeFromRight(juce::jmin(300, bottom.getWidth() / 3)); bottom.removeFromRight(10);
    mainPanel = bottom;
    auto place = [this](int i, juce::Rectangle<int> c) { knobs[size_t(i)].label->setBounds(c.removeFromTop(14)); knobs[size_t(i)].knob->setBounds(c); };
    {
        auto a = mainPanel.reduced(10, 8);
        const int heroW = juce::jmin(a.getHeight() + 10, a.getWidth() / 4);
        place(0, a.removeFromLeft(heroW)); place(1, a.removeFromLeft(heroW)); a.removeFromLeft(6);
        const int idx[] = { 2, 3, 4, 5, 6, 7 }; const int kw = a.getWidth() / 3, kh = a.getHeight() / 2;
        for (int i = 0; i < 6; ++i) place(idx[i], juce::Rectangle<int>(a.getX() + (i % 3) * kw, a.getY() + (i / 3) * kh, kw, kh).reduced(2, 1));
    }
    {
        auto a = outPanel.reduced(10, 8);
        const int idx[] = { 8, 12, 13, 9, 10, 11 }; const int kw = a.getWidth() / 3, kh = a.getHeight() / 2;
        for (int i = 0; i < 6; ++i) place(idx[i], juce::Rectangle<int>(a.getX() + (i % 3) * kw, a.getY() + (i / 3) * kh, kw, kh).reduced(2, 1));
    }
    knobArea = {};
}
