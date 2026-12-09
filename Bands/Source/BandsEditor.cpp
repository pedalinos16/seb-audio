#include "BandsEditor.h"

using namespace peq::ui;
namespace bp = bands::params;

static const std::pair<const char*, const char*> kBandKnobs[] = {
    { "thresh", "THRESHOLD" }, { "range", "RANGE" }, { "ratio", "RATIO" }, { "knee", "KNEE" }, { "attack", "ATTACK" }, { "release", "RELEASE" },
    { "lookahead", "LOOKAHEAD" }, { "gain", "GAIN" }, { "link", "LINK" }, { "tlo", "TRIG LOW" }, { "thi", "TRIG HIGH" } };

// help texts for the band knobs, same order as kBandKnobs
static const char* const kBandKnobTips[] = {
    "Level (dBFS, sine peak) in the band where the gain change starts",
    "Maximum gain change of this band in dB. Limits how far it can cut or boost",
    "How strongly the band reacts above/below the threshold. 2:1 to 4:1 is gentle, max = inf:1",
    "Softens the transition around the threshold over this many dB. 0 = hard knee",
    "How fast the gain change reacts (ms). Short = catches transients, long = lets them through",
    "How fast the gain returns (ms). Faster in the highs, slower in the lows, and slower after sustained gain change",
    "Delays the audio so the band can react before peaks arrive (0-20 ms). Adds latency",
    "Static gain of this band region in dB, added to the dynamic gain change",
    "Stereo link of the detection: 100 % = both channels get the same gain change, 0 % = independent",
    "Low edge of the detection range when TRIGGER is on",
    "High edge of the detection range when TRIGGER is on" };
static_assert(std::size(kBandKnobTips) == std::size(kBandKnobs), "one help text per band knob");

static const juce::Colour kSignature { 0xffffa94d };   // Bands signature colour (design 2)

static void styleLabel(juce::Label& l, float size, bool bold = false) {
    l.setFont(juce::FontOptions(size, juce::Font::bold).withKerningFactor(bold ? 0.1f : 0.12f));
    l.setColour(juce::Label::textColourId, colours::gridText.brighter(0.25f)); l.setJustificationType(juce::Justification::centred);
}

BandsEditor::BandsEditor(BandsProcessor& p) : AudioProcessorEditor(p), proc(p), headerCtl(p.apvts, p.undo, p.uiState, bp::kBypass, kSignature),
      assist(peq::ui::DynAssistPanel::Host { p.apvts, p.undo, p.uiState, p.assistFifo, p.assistActive, p.currentRate,
                                             peq::assist::DynPlugin::Bands, [&p] { return p.getMainBusNumInputChannels(); } }), graph(p) {
    lnf.signature = kSignature;
    setLookAndFeel(&lnf);
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p); addAndMakeVisible(graph);
    graph.onSelect = [this](int b) { bindBand(b); };
    styleLabel(bandTitle, 14.0f, true); bandTitle.setJustificationType(juce::Justification::centredLeft); addAndMakeVisible(bandTitle);
    hint.setFont(juce::FontOptions(13.0f)); hint.setColour(juce::Label::textColourId, colours::gridText.brighter(0.1f)); hint.setJustificationType(juce::Justification::centred);
    hint.setText("Double-click in the display to create a band. Drag a band sideways to move it, its edges to resize, up/down for threshold.\n"
                                          "Wheel = range, Cmd/Ctrl+wheel = ratio, Shift = fine, right-click = band menu, double-click a band = bypass.", juce::dontSendNotification);
    addAndMakeVisible(hint);

    for (int i = 0; i < int(std::size(kBandKnobs)); ++i) {
        LabeledKnob lk; lk.knob = std::make_unique<bands::ui::Knob>(); lk.label = std::make_unique<juce::Label>();
        lk.label->setText(kBandKnobs[i].second, juce::dontSendNotification); styleLabel(*lk.label, 10.5f);
        lk.knob->setTooltip(kBandKnobTips[i]);
        addChildComponent(*lk.knob); addChildComponent(*lk.label); bandKnobs.push_back(std::move(lk));
    }
    mode.addItemList(bp::kModes, 1); stereo.addItemList(bp::kStereo, 1); slope.addItemList(bp::kSlopeNames, 1);
    for (auto* c : { &mode, &stereo, &slope }) addChildComponent(c);
    mode.setTooltip("Compress/Limit: turn loud parts down. Expand/Gate: turn quiet parts down. Upward: bring quiet parts up");
    stereo.setTooltip("Process the band on both channels (Stereo), or only on the Mid or the Side signal");
    slope.setTooltip("Steepness of the band edges, 6-48 dB/oct. Steeper = sharper separation from the neighbouring range");
    for (auto* b : { &soloB, &muteB, &bandBypB, &trigB, &scB }) { b->setClickingTogglesState(true); addChildComponent(b); }
    trigB.setTooltip("Separate trigger range: detect in TRIG LOW..TRIG HIGH, process the band range");
    scB.setTooltip("Detect from the external side-chain input");
    soloB.setTooltip("Listen to this band region only");
    muteB.setTooltip("Silence this band region");
    bandBypB.setTooltip("Bypass this band: no gain change in its range");
    delB.setTooltip("Remove this band (Delete/Backspace)");
    delB.onClick = [this] { const int b = graph.selected(); if (b < 0) return; proc.undo.beginNewTransaction();
        auto* q = proc.apvts.getParameter(bp::bandId(b, "on")); q->beginChangeGesture(); q->setValueNotifyingHost(0.0f); q->endChangeGesture(); graph.select(-1); };
    addChildComponent(delB);

    // global
    phase.addItemList({ "Dynamic Phase", "Linear Phase", "Minimum Phase" }, 1);
    oversampling.addItemList({ "Off", "2x", "4x" }, 1);
    for (auto [l, t] : { std::pair { &phaseL, "Processing" }, std::pair { &osL, "Oversampling" }, std::pair { &anL, "Analyzer" } }) {
        l->setText(t, juce::dontSendNotification); l->setFont(juce::FontOptions(11.5f)); l->setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
        l->setJustificationType(juce::Justification::centredRight); addAndMakeVisible(l);
    }
    for (auto [c, id] : { std::pair { &phase, bp::kPhase }, std::pair { &oversampling, bp::kOversampling } }) {
        globalCAtt.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, id, *c)); addAndMakeVisible(c);
    }
    oversampling.setTooltip("Runs the processing at 2x or 4x the sample rate: less aliasing from fast gain changes, more CPU and a little latency");
    phase.setTooltip("Dynamic Phase: zero latency, untouched where no gain changes. Linear Phase: no phase shift, latency. Minimum Phase: crossover based");
    analyzer.addItemList({ "Off", "Pre", "Post", "Pre + Post" }, 1);
    analyzer.setSelectedItemIndex(graph.analyzerMode(), juce::dontSendNotification);
    analyzer.onChange = [this] { proc.uiState.setProperty("analyzer", analyzer.getSelectedItemIndex(), nullptr); };
    analyzer.setTooltip("Spectrum display: input (Pre, filled), output (Post, line), both, or off");
    addAndMakeVisible(analyzer);
    freezeB.setClickingTogglesState(true); freezeB.onClick = [this] { graph.frozen = freezeB.getToggleState(); };
    freezeB.setColour(juce::TextButton::buttonOnColourId, kSignature); freezeB.setTooltip("Freeze the analyzer");
    for (auto [lk, id, nm] : { std::tuple { &mixK, bp::kMix, "MIX" }, std::tuple { &outK, bp::kOut, "OUTPUT" } }) {
        lk->knob = std::make_unique<bands::ui::Knob>(); lk->label = std::make_unique<juce::Label>();
        lk->label->setText(nm, juce::dontSendNotification); styleLabel(*lk->label, 10.5f);
        lk->knob->setColour(juce::Slider::rotarySliderFillColourId, kSignature);
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id)))
            lk->knob->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
        lk->knob->setTooltip(juce::String(nm) == "MIX" ? "Dry/processed balance, 0-200 %. 100 % = fully processed, above 100 % exaggerates the effect"
                                                       : "Output level after the processing, +-36 dB");
        globalSAtt.push_back(peq::ui::attachKnob(p.apvts, id, *lk->knob));
        addAndMakeVisible(*lk->knob); addAndMakeVisible(*lk->label);
    }
    addAndMakeVisible(freezeB);
    makeSegmented({ &soloB, &muteB }, kSignature); makeSegmented({ &bandBypB, &scB }, kSignature); makeSegmented({ &trigB, &delB }, kSignature);

    // Mixing Assist: side panel right of the graph (docs/MIX_ASSIST.md, "Dynamics assists")
    assistB.setClickingTogglesState(true);
    assistB.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffe8e2a0).withAlpha(0.45f));
    assistB.setToggleState(bool(p.uiState.getProperty("assistOpen", false)), juce::dontSendNotification);
    assistB.setTooltip("Mixing Assist: listens to the track and proposes a band split with threshold, ratio and times where the level varies (bands 1 to 5)");
    assistB.onClick = [this] {
        const bool on = assistB.getToggleState();
        proc.uiState.setProperty("assistOpen", on, nullptr); assist.setVisible(on);
        if (on && getWidth() < 1200) setSize(1200, getHeight()); else resized();
    };
    addAndMakeVisible(assistB);
    addChildComponent(assist); assist.setVisible(assistB.getToggleState());
    bindBand(graph.selected());
    setWantsKeyboardFocus(true);
    setResizable(true, true); setResizeLimits(860, 540, 2400, 1500);
    setSize(std::max(assistB.getToggleState() ? 1200 : 860, int(p.uiState.getProperty("width", 1040))), int(p.uiState.getProperty("height", 640)));
    startTimerHz(30);
}

BandsEditor::~BandsEditor() { setLookAndFeel(nullptr); }

void BandsEditor::bindBand(int b) {
    if (b == bound) return;
    bound = b;
    bandSAtt.clear(); bandCAtt.clear(); bandBAtt.clear();
    const bool on = b >= 0;
    for (size_t i = 0; i < bandKnobs.size(); ++i) {
        auto& lk = bandKnobs[i];
        lk.knob->setVisible(on); lk.label->setVisible(on);
        if (!on) continue;
        const auto id = bp::bandId(b, kBandKnobs[i].first);
        lk.knob->setColour(juce::Slider::rotarySliderFillColourId, colours::band(b));
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(id)))
            lk.knob->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
        bandSAtt.push_back(peq::ui::attachKnob(proc.apvts, id, *lk.knob));
    }
    for (auto [c, id] : { std::pair { &mode, "mode" }, std::pair { &stereo, "stereo" }, std::pair { &slope, "slope" } }) {
        c->setVisible(on); if (on) bandCAtt.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, bp::bandId(b, id), *c));
    }
    for (auto [bt, id] : { std::pair { &soloB, "solo" }, std::pair { &muteB, "mute" }, std::pair { &bandBypB, "bypass" }, std::pair { &trigB, "trig" }, std::pair { &scB, "sc" } }) {
        bt->setVisible(on); if (on) bandBAtt.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc.apvts, bp::bandId(b, id), *bt));
    }
    delB.setVisible(on); hint.setVisible(!on); bandTitle.setVisible(on);
    if (on) {
        bandTitle.setText("BAND " + juce::String(b + 1), juce::dontSendNotification); bandTitle.setColour(juce::Label::textColourId, colours::band(b));
        for (auto* bt : { &soloB, &muteB, &bandBypB, &trigB, &scB, &delB }) bt->setColour(juce::TextButton::buttonOnColourId, colours::band(b));
    }
    resized();
}

void BandsEditor::timerCallback() {
    // band deleted / disabled elsewhere (undo, automation) -> drop the selection
    const int s = graph.selected();
    if (s >= 0 && proc.apvts.getRawParameterValue(bp::bandId(s, "on"))->load() < 0.5f) graph.select(-1);
    if (s != bound) bindBand(graph.selected());
    if (s >= 0) {
        const bool trig = proc.apvts.getRawParameterValue(bp::bandId(s, "trig"))->load() > 0.5f;
        for (size_t i = 9; i < bandKnobs.size(); ++i) bandKnobs[i].knob->setEnabled(trig);
    }
    auto fall = [](float& m, float v) { m = v > m ? v : std::max(v, m - 1.5f); };
    fall(inMeter, proc.engine.inPeakDb.load()); fall(outMeter, proc.engine.outPeakDb.load());
    repaint(meterArea);
}

bool BandsEditor::keyPressed(const juce::KeyPress& k) {
    const bool cmd = k.getModifiers().isCommandDown();
    if (cmd && k.getKeyCode() == 'Z') { if (k.getModifiers().isShiftDown()) proc.undo.redo(); else proc.undo.undo(); return true; }
    if ((k.getKeyCode() == juce::KeyPress::deleteKey || k.getKeyCode() == juce::KeyPress::backspaceKey) && graph.selected() >= 0) { delB.triggerClick(); return true; }
    return false;
}

void BandsEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Bands", kSignature);
    juce::DropShadow(juce::Colours::black.withAlpha(0.5f), 12, { 0, 3 }).drawForRectangle(g, graph.getBounds());
    drawPanel(g, panelArea.toFloat()); drawPanel(g, globalArea.toFloat());
    if (const int b = graph.selected(); b >= 0) {   // band colour accent on the band panel
        const auto c = colours::band(b); const auto pr = panelArea.toFloat();
        g.setGradientFill(juce::ColourGradient(c.withAlpha(0.14f), 0, pr.getY(), c.withAlpha(0.0f), 0, pr.getY() + 40, false));
        g.fillRoundedRectangle(pr.withHeight(40), 8.0f);
        g.setColour(c.withAlpha(0.6f)); g.drawHorizontalLine(int(pr.getY()), pr.getX() + 12, pr.getRight() - 12);
    }
    // in/out LED meters
    auto m = meterArea.toFloat(); const float w = (m.getWidth() - 4) / 2;
    const float vals[2] = { inMeter, outMeter }; const char* names[2] = { "IN", "OUT" };
    for (int i = 0; i < 2; ++i) {
        auto col = m.removeFromLeft(w); m.removeFromLeft(4);
        g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText(names[i], col.removeFromBottom(14), juce::Justification::centred);
        drawLedMeter(g, col.reduced(1, 2), vals[i], vals[i], -60.0f, false, kSignature);
    }
    drawStatusBar(g, status);
    if (proc.getLatencySamples() > 0) {
        g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
        g.drawText("latency " + juce::String(proc.getLatencySamples()) + " smp", status.reduced(12, 0), juce::Justification::centredRight);
    }
}

void BandsEditor::layoutKnob(LabeledKnob& k, juce::Rectangle<int> r) {
    k.label->setBounds(r.removeFromTop(14)); k.knob->setBounds(r);
}

void BandsEditor::resized() {
    proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr);
    auto r = getLocalBounds();
    header = r.removeFromTop(48);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    status = r.removeFromBottom(32);
    {
        auto s = status.reduced(10, 4);
        phaseL.setBounds(s.removeFromLeft(74)); s.removeFromLeft(4); phase.setBounds(s.removeFromLeft(140)); s.removeFromLeft(14);
        osL.setBounds(s.removeFromLeft(90)); s.removeFromLeft(4); oversampling.setBounds(s.removeFromLeft(64)); s.removeFromLeft(14);
        anL.setBounds(s.removeFromLeft(60)); s.removeFromLeft(4); analyzer.setBounds(s.removeFromLeft(100)); s.removeFromLeft(6);
        freezeB.setBounds(s.removeFromLeft(70)); s.removeFromLeft(14);
        assistB.setBounds(s.removeFromLeft(70));
    }
    r.reduce(10, 8);
    if (assist.isVisible()) { assist.setBounds(r.removeFromRight(peq::ui::DynAssistPanel::kWidth)); r.removeFromRight(10); }
    auto bottom = r.removeFromBottom(200);
    r.removeFromBottom(10);
    globalArea = bottom.removeFromRight(200); bottom.removeFromRight(10);
    panelArea = bottom;
    graph.setBounds(r);

    auto gl = globalArea.reduced(10);
    meterArea = gl.removeFromRight(52);
    gl.removeFromRight(6);
    auto half = gl.getHeight() / 2;
    layoutKnob(mixK, gl.removeFromTop(half).reduced(4, 0)); layoutKnob(outK, gl.reduced(4, 0));

    auto pa = panelArea.reduced(12, 10);
    hint.setBounds(pa);
    auto left = pa.removeFromLeft(150);
    bandTitle.setBounds(left.removeFromTop(20));
    mode.setBounds(left.removeFromTop(24).reduced(0, 1)); left.removeFromTop(2);
    stereo.setBounds(left.removeFromTop(24).reduced(0, 1)); left.removeFromTop(2);
    slope.setBounds(left.removeFromTop(24).reduced(0, 1)); left.removeFromTop(4);
    auto row1 = left.removeFromTop(24); auto row2 = left.removeFromTop(24); auto row3 = left.removeFromTop(24);
    soloB.setBounds(row1.removeFromLeft(72)); row1.removeFromLeft(6); muteB.setBounds(row1);
    bandBypB.setBounds(row2.removeFromLeft(72)); row2.removeFromLeft(6); scB.setBounds(row2);
    trigB.setBounds(row3.removeFromLeft(72)); row3.removeFromLeft(6); delB.setBounds(row3);
    pa.removeFromLeft(10);
    // knobs: two rows (dynamics on top, timing/trigger below) when space is tight
    const int n = int(bandKnobs.size());
    const int perRow = pa.getWidth() / n >= 66 ? n : (n + 1) / 2;
    const int rows = (n + perRow - 1) / perRow;
    const int kw = pa.getWidth() / perRow, kh = pa.getHeight() / rows;
    for (int i = 0; i < n; ++i) layoutKnob(bandKnobs[size_t(i)], juce::Rectangle<int>(pa.getX() + (i % perRow) * kw, pa.getY() + (i / perRow) * kh, kw, kh).reduced(3, 2));
}
