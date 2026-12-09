#include "CeilingEditor.h"

using namespace peq::ui;
namespace cp = ceiling::params;

static const juce::Colour kSignature { 0xffff6b81 };   // Ceiling signature colour (design 2)

CeilingEditor::CeilingEditor(CeilingProcessor& p) : AudioProcessorEditor(p), proc(p), headerCtl(p.apvts, p.undo, p.uiState, cp::kBypass, kSignature),
      assist(peq::ui::DynAssistPanel::Host { p.apvts, p.undo, p.uiState, p.assistFifo, p.assistActive, p.currentRate,
                                             peq::assist::DynPlugin::Ceiling, [&p] { return p.getMainBusNumInputChannels(); } }), display(p) {
    lnf.signature = kSignature;
    setLookAndFeel(&lnf);
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p); addAndMakeVisible(display);
    styleDesc.setFont(juce::FontOptions(11.5f)); styleDesc.setColour(juce::Label::textColourId, colours::gridText.brighter(0.15f));
    styleDesc.setJustificationType(juce::Justification::topLeft); styleDesc.setMinimumHorizontalScale(1.0f); addAndMakeVisible(styleDesc);
    styleCaption(styleL, "STYLE"); styleCaption(advL, "ADVANCED"); addAndMakeVisible(styleL); addAndMakeVisible(advL);
    for (auto [l, t] : { std::pair { &osL, "Oversampling" }, std::pair { &ditherL, "Dither" }, std::pair { &dispL, "Display" } }) {
        l->setText(t, juce::dontSendNotification); l->setFont(juce::FontOptions(11.5f)); l->setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
        l->setJustificationType(juce::Justification::centredRight); addAndMakeVisible(l);
    }

    const std::tuple<juce::String, const char*, juce::uint32> ks[] = {
        { cp::kGain, "GAIN", 0xff4fc3f7 }, { cp::kCeiling, "OUTPUT LEVEL", 0xff4fe0d0 }, { cp::kLookahead, "LOOKAHEAD", 0xffffb44d },
        { cp::kAttack, "ATTACK", 0xff7ee081 }, { cp::kRelease, "RELEASE", 0xff7ee081 }, { cp::kLinkT, "TRANS. LINK", 0xffb48cff },
        { cp::kLinkR, "REL. LINK", 0xffb48cff } };
    const char* const knobTips[] = {
        "Input gain into the limiter (0 to +30 dB). More gain = louder output and more gain reduction.",
        "Maximum output level in dBFS (dBTP with TRUE PEAK on), e.g. -1 dBTP for EBU R128. Applied after the limiter.",
        "How far ahead the limiter sees peaks (0-5 ms). More gives smoother gain changes with less distortion; adds latency.",
        "Attack of the slow stage: how quickly sustained overload is pulled down. Shorter lets the release set in sooner.",
        "Release of the slow stage (program-dependent): how fast the gain recovers. Longer is smoother, shorter louder but can pump.",
        "Stereo linking of the fast transient stage: 100 % = same gain on both channels, 0 % = independent. Below 100 % often works well.",
        "Stereo linking of the slow release stage: 100 % = same gain on both channels, 0 % = independent. Start at 100 %." };
    for (auto& [id, nm, col] : ks) {
        LabeledKnob lk; lk.knob = std::make_unique<ceiling::ui::Knob>(); lk.label = std::make_unique<juce::Label>();
        styleCaption(*lk.label, nm, 9.5f); lk.label->setMinimumHorizontalScale(0.7f);
        lk.knob->setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(col));
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id)))
            lk.knob->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
        lk.knob->setTooltip(knobTips[knobs.size()]);
        sAtt.push_back(peq::ui::attachKnob(p.apvts, id, *lk.knob));
        addAndMakeVisible(*lk.knob); addAndMakeVisible(*lk.label); knobs.push_back(std::move(lk));
    }
    knobs[0].knob->getProperties().set("hero", true); knobs[1].knob->getProperties().set("hero", true);
    for (int i : { 0, 1 }) knobs[size_t(i)].knob->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 18);
    knobs[0].knob->setColour(juce::Slider::rotarySliderFillColourId, kSignature);
    knobs[0].knob->getProperties().set("minText", "0 dB"); knobs[0].knob->getProperties().set("maxText", "+30 dB");
    style.addItemList(cp::styleNames(), 1);
    oversampling.addItemList({ "Off", "2x", "4x", "8x", "16x", "32x" }, 1);
    dither.addItemList({ "Off", "16 bit", "24 bit" }, 1);
    shaping.addItemList({ "Optimized", "Moderate", "Strong" }, 1);
    for (auto [c, id] : { std::pair { &style, cp::kStyle }, std::pair { &oversampling, cp::kOversampling }, std::pair { &dither, cp::kDither }, std::pair { &shaping, cp::kShaping } }) {
        cAtt.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, id, *c)); addAndMakeVisible(c);
    }
    for (auto [b, id] : { std::pair { (juce::Button*) &tpB, cp::kTruePeak }, std::pair { (juce::Button*) &unityB, cp::kUnity }, std::pair { (juce::Button*) &auditionB, cp::kAudition },
                          std::pair { (juce::Button*) &dcB, cp::kDc } }) {
        b->setClickingTogglesState(true); b->setColour(juce::TextButton::buttonOnColourId, kSignature);
        bAtt.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, id, *b)); addAndMakeVisible(b);
    }
    auditionB.onColour = kSignature;
    tpB.setTooltip("True peak limiting: the output never exceeds the output level in dBTP (ITU-R BS.1770-4)");
    unityB.setTooltip("Output level = -Gain: hear the limiting at matched level");
    auditionB.setTooltip("Hear what the limiter removes (input - output)");
    style.setTooltip("Limiter style: sets attack/release behaviour, transient handling and minimum lookahead. Modern is the all-round default.");
    oversampling.setTooltip("Oversampling of the limiter (up to 32x): less aliasing and fewer inter-sample peaks, at the cost of CPU and latency.");
    dcB.setTooltip("DC filter: removes DC offset (5 Hz high-pass) before the limiter");
    dither.setTooltip("TPDF dither for the final bit depth: 16 bit for 16-bit exports, 24 bit for 24-bit. Use it only at the very end of the chain.");
    shaping.setTooltip("Noise shaping of the dither: Optimized adds none; Moderate and Strong move the noise to frequencies where hearing is less sensitive.");
    dispMode.addItemList({ "Fast", "Slow", "Very slow", "Off" }, 1);
    dispMode.setSelectedItemIndex(int(p.uiState.getProperty("displayMode", 1)), juce::dontSendNotification);
    dispMode.onChange = [this] { display.mode = dispMode.getSelectedItemIndex(); proc.uiState.setProperty("displayMode", display.mode, nullptr); };
    display.mode = dispMode.getSelectedItemIndex();
    dispMode.setTooltip("Scroll speed of the level display (input, output, gain reduction); Off stops it");
    for (const auto& s : ceiling::ui::kScales) scale.addItem(s.name, scale.getNumItems() + 1);
    scale.setSelectedItemIndex(int(p.uiState.getProperty("loudScale", 1)), juce::dontSendNotification);
    scale.setTooltip("Loudness meter scale: absolute LUFS, EBU +9 / +18 (0 = -23 LUFS) or K-System K-12 / K-14 / K-20");
    scale.onChange = [this] { proc.uiState.setProperty("loudScale", scale.getSelectedItemIndex(), nullptr); repaint(); };
    loudMode.addItemList({ "Short-term", "Momentary" }, 1);
    loudMode.setSelectedItemIndex(int(p.uiState.getProperty("loudMode", 0)), juce::dontSendNotification);
    loudMode.setTooltip("Loudness shown by the bar: short-term (3 s window) or momentary (400 ms window)");
    loudMode.onChange = [this] { proc.uiState.setProperty("loudMode", loudMode.getSelectedItemIndex(), nullptr); };
    resetB.onClick = [this] { proc.engine.loudnessReset = true; grHold = 0; proc.engine.grPeakHoldDb = 0; };
    resetB.setTooltip("Reset integrated loudness, loudness range, true peak and peak hold");
    for (auto* c : { &dispMode, &scale, &loudMode }) addAndMakeVisible(c);
    compactB.setClickingTogglesState(true); compactB.onClick = [this] { setCompact(compactB.getToggleState()); };
    compactB.setColour(juce::TextButton::buttonOnColourId, kSignature);
    compactB.setTooltip("Compact layout: hide the scrolling level display and keep only the controls and meters");
    for (auto* b : { &compactB, &resetB }) addAndMakeVisible(b);
    // Mixing Assist: side panel left of the meters (docs/MIX_ASSIST.md, "Dynamics assists")
    assistB.setClickingTogglesState(true);
    assistB.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffe8e2a0).withAlpha(0.45f));
    assistB.setToggleState(bool(p.uiState.getProperty("assistOpen", false)), juce::dontSendNotification);
    assistB.setTooltip("Mixing Assist: listens to the master and proposes gain, ceiling, style and true-peak settings for where it is going (streaming, CD, club, ...)");
    assistB.onClick = [this] {
        const bool on = assistB.getToggleState();
        proc.uiState.setProperty("assistOpen", on, nullptr); assist.setVisible(on);
        if (on && compact) setCompact(false);                       // the panel needs the height
        if (on && getWidth() < 1250) setSize(1250, getHeight()); else resized();
    };
    addAndMakeVisible(assistB);
    addChildComponent(assist); assist.setVisible(assistB.getToggleState());
    setWantsKeyboardFocus(true);
    setResizable(true, true); setResizeLimits(900, 330, 2400, 1500);
    compact = bool(p.uiState.getProperty("compact", false)) && !assistB.getToggleState(); compactB.setToggleState(compact, juce::dontSendNotification);
    display.setVisible(!compact);
    setSize(std::max(assistB.getToggleState() ? 1250 : 900, int(p.uiState.getProperty("width", 1000))), compact ? 340 : int(p.uiState.getProperty("height", 620)));
    startTimerHz(30);
}

CeilingEditor::~CeilingEditor() { setLookAndFeel(nullptr); }

void CeilingEditor::setCompact(bool c) {
    compact = c; proc.uiState.setProperty("compact", c, nullptr);
    display.setVisible(!c);
    setSize(getWidth(), c ? 340 : std::max(560, int(proc.uiState.getProperty("height", 620))));
}

void CeilingEditor::timerCallback() {
    display.pull(); display.repaint();
    auto& e = proc.engine;
    auto fall = [](float& m, float v) { m = v > m ? v : std::max(v, m - 1.2f); };
    fall(outL, e.outPeakDb.load()); outR = outL;
    gr = e.grDb.load();
    if (gr < grHold) { grHold = gr; grHoldAge = 0; } else if (++grHoldAge > 60) grHold = std::min(0.0f, grHold + 0.3f);
    const int st = juce::jlimit(0, ceiling::kNumStyles - 1, int(proc.apvts.getRawParameterValue(cp::kStyle)->load()));
    styleDesc.setText(ceiling::kStyles[st].description, juce::dontSendNotification);
    repaint(meterArea); repaint(loudArea);
}

bool CeilingEditor::keyPressed(const juce::KeyPress& k) {
    if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'Z') { if (k.getModifiers().isShiftDown()) proc.undo.redo(); else proc.undo.undo(); return true; }
    return false;
}

void CeilingEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Ceiling", kSignature);
    for (auto* r : { &rightPanel, &stylePanel, &knobArea, &advPanel }) drawPanel(g, r->toFloat());
    if (display.isVisible()) juce::DropShadow(juce::Colours::black.withAlpha(0.5f), 12, { 0, 3 }).drawForRectangle(g, display.getBounds());
    drawStatusBar(g, status);
    if (proc.getLatencySamples() > 0) {
        g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
        g.drawText("latency " + juce::String(proc.getLatencySamples()) + " smp", status.reduced(12, 0), juce::Justification::centredRight);
    }
    auto& e = proc.engine;
    // output and gain-reduction meters
    {
        auto m = meterArea; const int w = (m.getWidth() - 8) / 3;
        auto bar = [&](juce::Rectangle<int> r, float db, bool fromTop, juce::Colour c, const juce::String& lab, float range) {
            auto rr = r.withTrimmedBottom(16).toFloat();
            drawLedMeter(g, rr, db, db, -range, fromTop, c);
            g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.0f, juce::Font::bold)); g.drawText(lab, r.withTop(r.getBottom() - 16), juce::Justification::centred);
        };
        const float ceilDb = proc.apvts.getRawParameterValue(cp::kCeiling)->load();
        bar(m.removeFromLeft(w), outL, false, juce::Colour(0xff9fd3ff), "OUT", 48.0f); m.removeFromLeft(4);
        bar(m.removeFromLeft(w), outR, false, juce::Colour(0xff9fd3ff), "", 48.0f); m.removeFromLeft(4);
        bar(m, gr, true, colours::reduction, "GR", 24.0f);
        // ceiling marker + numbers
        const auto rr = meterArea.withTrimmedBottom(16).toFloat();
        const float yc = rr.getBottom() - rr.getHeight() * (1.0f + ceilDb / 48.0f);
        g.setColour(juce::Colours::white.withAlpha(0.8f)); g.drawHorizontalLine(int(yc), rr.getX(), rr.getX() + 2 * w + 4);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold)); g.setColour(colours::curve);
        g.drawText(juce::String(grHold, 1), meterArea.withHeight(14).translated(0, -16), juce::Justification::centredRight);
    }
    // loudness
    {
        const auto& sc = ceiling::ui::kScales[juce::jlimit(0, 5, scale.getSelectedItemIndex())];
        auto la = loudArea;
        auto barR = la.removeFromLeft(34).withTrimmedBottom(16).toFloat();
        const double val = loudMode.getSelectedItemIndex() == 1 ? e.loudness.momentary.load() : e.loudness.shortTerm.load();
        const float rel = float(val) - sc.ref;
        g.setColour(juce::Colours::black.withAlpha(0.5f)); g.fillRoundedRectangle(barR, 3);
        const float t = juce::jlimit(0.0f, 1.0f, (rel - sc.lo) / (sc.hi - sc.lo));
        const auto lc = rel > 0 && std::abs(sc.ref) > 0.01f ? juce::Colour(0xffffb44d) : juce::Colour(0xff7ee081);
        const auto fillR = barR.reduced(2).withTop(barR.getBottom() - 2 - (barR.getHeight() - 4) * t);
        g.setGradientFill(juce::ColourGradient(lc.brighter(0.3f), 0, fillR.getY(), lc.darker(0.4f), 0, barR.getBottom(), false)); g.fillRoundedRectangle(fillR, 2);
        g.setFont(juce::FontOptions(9.5f)); g.setColour(colours::gridText);
        for (float v = sc.lo; v <= sc.hi + 0.01f; v += (sc.hi - sc.lo) / 6) {
            const float y = barR.getBottom() - barR.getHeight() * (v - sc.lo) / (sc.hi - sc.lo);
            g.drawHorizontalLine(int(y), barR.getRight(), barR.getRight() + 4);
            g.drawText(juce::String(int(std::round(v))), juce::Rectangle<float>(barR.getRight() + 5, y - 6, 28, 12), juce::Justification::centredLeft);
        }
        la.removeFromLeft(34);
        la.removeFromLeft(16); auto txt = la.reduced(2, 0); g.setFont(juce::FontOptions(11.5f));
        auto line = [&](const juce::String& k, double v, const juce::String& unit) {
            auto row = txt.removeFromTop(22);
            g.setColour(colours::gridText); g.drawText(k, row.removeFromLeft(72), juce::Justification::centredLeft);
            g.setColour(colours::curve); g.drawText(v <= -199 ? juce::String("-inf") : juce::String(v, 1) + " " + unit, row, juce::Justification::centredRight);
        };
        line("Momentary", e.loudness.momentary.load(), "LUFS"); line("Short-term", e.loudness.shortTerm.load(), "LUFS");
        line("Integrated", e.loudness.integrated.load(), "LUFS"); line("Range", e.loudness.range.load(), "LU");
        line("True peak", e.loudness.truePeakDb.load(), "dBTP"); line("Max M", e.loudness.maxMomentary.load(), "LUFS");
    }
}

void CeilingEditor::resized() {
    proc.uiState.setProperty("width", getWidth(), nullptr); if (!compact) proc.uiState.setProperty("height", getHeight(), nullptr);
    auto r = getLocalBounds();
    header = r.removeFromTop(48);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    status = r.removeFromBottom(32);
    {
        auto s = status.reduced(10, 4);
        osL.setBounds(s.removeFromLeft(86)); s.removeFromLeft(4); oversampling.setBounds(s.removeFromLeft(66)); s.removeFromLeft(12);
        tpB.setBounds(s.removeFromLeft(90)); dcB.setBounds(s.removeFromLeft(40)); s.removeFromLeft(14);
        ditherL.setBounds(s.removeFromLeft(48)); s.removeFromLeft(4); dither.setBounds(s.removeFromLeft(76)); s.removeFromLeft(4); shaping.setBounds(s.removeFromLeft(96)); s.removeFromLeft(14);
        dispL.setBounds(s.removeFromLeft(50)); s.removeFromLeft(4); dispMode.setBounds(s.removeFromLeft(90)); s.removeFromLeft(10);
        compactB.setBounds(s.removeFromLeft(80)); s.removeFromLeft(10);
        assistB.setBounds(s.removeFromLeft(70));
    }
    r.reduce(10, 8);
    if (assist.isVisible()) { assist.setBounds(r.removeFromRight(peq::ui::DynAssistPanel::kWidth)); r.removeFromRight(10); }
    rightPanel = r.removeFromRight(340); r.removeFromRight(10);
    {
        auto right = rightPanel.reduced(10, 10);
        auto sub = right.removeFromTop(24);
        scale.setBounds(sub.removeFromLeft(88)); sub.removeFromLeft(4); loudMode.setBounds(sub.removeFromLeft(100)); sub.removeFromLeft(4); resetB.setBounds(sub);
        right.removeFromTop(8);
        meterArea = right.removeFromLeft(70).withTrimmedTop(18);
        right.removeFromLeft(10);
        loudArea = right;
    }
    auto bottom = r.removeFromBottom(compact ? r.getHeight() : 200);
    if (!compact) { r.removeFromBottom(10); display.setBounds(r); }
    stylePanel = bottom.removeFromLeft(220); bottom.removeFromLeft(10);
    {
        auto a = stylePanel.reduced(12, 10);
        styleL.setBounds(a.removeFromTop(16)); a.removeFromTop(2);
        style.setBounds(a.removeFromTop(26)); a.removeFromTop(8);
        auto ub = a.removeFromBottom(26);
        unityB.setBounds(ub.removeFromLeft(ub.getWidth() - 34)); ub.removeFromLeft(6); auditionB.setBounds(ub);
        a.removeFromBottom(6);
        styleDesc.setBounds(a);
    }
    knobArea = bottom.removeFromLeft(juce::jmin(320, bottom.getWidth() / 2)); bottom.removeFromLeft(10);
    {
        auto a = knobArea.reduced(10, 8); const int w = a.getWidth() / 2;
        for (int i = 0; i < 2; ++i) { auto c = a.removeFromLeft(w); knobs[size_t(i)].label->setBounds(c.removeFromTop(16)); knobs[size_t(i)].knob->setBounds(c); }
    }
    advPanel = bottom;
    {
        auto a = advPanel.reduced(10, 8);
        advL.setBounds(a.removeFromTop(16));
        const int n = int(knobs.size()) - 2, perRow = 3, rows = 2;
        const int kw = a.getWidth() / perRow, kh = a.getHeight() / rows;
        for (int i = 0; i < n; ++i) {
            auto c = juce::Rectangle<int>(a.getX() + (i % perRow) * kw, a.getY() + (i / perRow) * kh, kw, kh).reduced(2, 1);
            knobs[size_t(i + 2)].label->setBounds(c.removeFromTop(13)); knobs[size_t(i + 2)].knob->setBounds(c);
        }
    }
}
