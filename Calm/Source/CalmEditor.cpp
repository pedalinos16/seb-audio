#include "CalmEditor.h"

using namespace peq::ui;
namespace cp = calm::params;

CalmEditor::LabeledKnob& CalmEditor::addKnob(const juce::String& id, const juce::String& name, juce::uint32 colour, bool small) {
    auto& lk = knobs[id];
    lk.knob = std::make_unique<calm::ui::Knob>(small);
    lk.knob->setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(colour));
    if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(id)))
        lk.knob->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
    addAndMakeVisible(*lk.knob);
    sAtt.push_back(peq::ui::attachKnob(proc.apvts, id, *lk.knob));
    lk.label = std::make_unique<juce::Label>();
    styleCaption(*lk.label, name, small ? 10.0f : 11.0f);
    addAndMakeVisible(*lk.label);
    return lk;
}

static const juce::Colour kSignature { 0xff6fe3c1 };   // Calm signature colour (design 2)

CalmEditor::CalmEditor(CalmProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 1000))), savedH(int(p.uiState.getProperty("height", 620))),
      headerCtl(p.apvts, p.undo, p.uiState, cp::kBypass, kSignature), graph(p),
      assist(peq::ui::DynAssistPanel::Host { p.apvts, p.undo, p.uiState, p.assistFifo, p.assistActive, p.currentRate,
                                             peq::assist::DynPlugin::Calm, [&p] { return p.getMainBusNumInputChannels(); } }) {
    lnf.signature = kSignature;
    setLookAndFeel(&lnf);
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p); addAndMakeVisible(graph);
    for (auto [l, t] : { std::pair { &stereoTitle, "STEREO" }, std::pair { &tiltTitle, "TILT" }, std::pair { &scaleTitle, "SCALE" },
                         std::pair { &modeL, "MODE" }, std::pair { &scL, "SC" } }) { styleCaption(*l, t, 10.5f); addAndMakeVisible(l); }
    for (auto [l, t] : { std::pair { &lowL, "low" }, std::pair { &highL, "high" }, std::pair { &detL, "detail" }, std::pair { &atkL, "attack" }, std::pair { &relL, "release" } }) {
        l->setText(t, juce::dontSendNotification); l->setFont(juce::FontOptions(10.5f)); l->setColour(juce::Label::textColourId, colours::gridText.brighter(0.1f));
        l->setJustificationType(juce::Justification::centred); addAndMakeVisible(l);
    }
    for (auto [l, t] : { std::pair { &deltaL, "Delta" }, std::pair { &resL, "Resolution" }, std::pair { &qualL, "Quality" }, std::pair { &phaseL, "Phase" } }) {
        l->setText(t, juce::dontSendNotification); l->setFont(juce::FontOptions(11.5f)); l->setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
        l->setJustificationType(juce::Justification::centredRight); addAndMakeVisible(l);
    }
    // main knobs (depth is the hero control)
    addKnob(cp::kDepth, "DEPTH", 0xff6fe3c1, false); addKnob(cp::kDetail, "DETAIL", 0xffffb44d, false);
    addKnob(cp::kAttack, "ATTACK", 0xff7ee081, false); addKnob(cp::kRelease, "RELEASE", 0xff7ee081, false);
    addKnob(cp::kHarmonic, "HARMONIC", 0xffd98cff, false);
    addKnob(cp::kMix, "MIX", 0xff8fb8ff, false); addKnob(cp::kOut, "OUTPUT", 0xff8fb8ff, false);
    knobs[cp::kDepth].knob->getProperties().set("hero", true);
    knobs[cp::kDepth].knob->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 18);
    knobs[cp::kDepth].knob->setTooltip("How much the resonances are reduced, 0-20. Default 5; 2-6 is subtle, above 10 is strong");
    knobs[cp::kDetail].knob->setTooltip("Width of what counts as a resonance: low = broad areas, high = narrow peaks only. Default 5");
    knobs[cp::kAttack].knob->setTooltip("How fast the reduction reacts (ms, at 1 kHz; faster in the highs). Short = catches transients");
    knobs[cp::kRelease].knob->setTooltip("How fast the reduction lets go (ms). Short = more open, long = smoother");
    knobs[cp::kMix].knob->setTooltip("Balance between the dry and the processed signal, 0-100 %");
    knobs[cp::kOut].knob->setTooltip("Output level after the processing, +-24 dB");
    knobs[cp::kHarmonic].knob->setTooltip("Harmonic Protect: keeps the moving harmonics of a voice/instrument, cuts only stationary resonances");
    // side panel
    addKnob(cp::kLink, "LINK", 0xffb48cff, true); addKnob(cp::kFocus, "FOCUS", 0xffb48cff, true);
    for (auto id : { cp::kDetailTiltLo, cp::kDetailTiltHi, cp::kAttackTiltLo, cp::kAttackTiltHi, cp::kReleaseTiltLo, cp::kReleaseTiltHi })
        addKnob(id, "", 0xffffe066, true);
    addKnob(cp::kMaxCut, "MAX CUT", 0xffff6f91, true); addKnob(cp::kTrim, "WET TRIM", 0xffff6f91, true);
    for (auto [id, tip] : { std::pair { cp::kLink, "Stereo link of the detection: 100 % = both channels get the same reduction, 0 % = independent" },
                            std::pair { cp::kFocus, "Shifts the processing towards L/Mid (negative) or R/Side (positive). 0 = both equally" },
                            std::pair { cp::kDetailTiltLo, "Detail in the lows (below ~500 Hz): positive = narrower peaks only, negative = broader" },
                            std::pair { cp::kDetailTiltHi, "Detail in the highs (above ~2 kHz): positive = narrower peaks only, negative = broader" },
                            std::pair { cp::kAttackTiltLo, "Attack time in the lows (below ~500 Hz): positive = slower, negative = faster" },
                            std::pair { cp::kAttackTiltHi, "Attack time in the highs (above ~2 kHz): positive = slower, negative = faster" },
                            std::pair { cp::kReleaseTiltLo, "Release time in the lows (below ~500 Hz): positive = slower, negative = faster" },
                            std::pair { cp::kReleaseTiltHi, "Release time in the highs (above ~2 kHz): positive = slower, negative = faster" },
                            std::pair { cp::kMaxCut, "Upper limit of the reduction at any frequency, 0-40 dB. Default 24 dB" },
                            std::pair { cp::kTrim, "Level of the processed signal before it is mixed with the dry signal, +-24 dB" } })
        knobs[id].knob->setTooltip(tip);

    resolution.addItemList({ "Low", "Normal", "High" }, 1);
    stereoMode.addItemList({ "Left / Right", "Mid / Side" }, 1);
    quality.addItemList({ "Normal", "High", "Ultra" }, 1);
    phase.addItemList({ "Minimum", "Linear" }, 1);
    for (auto [c, id] : { std::pair { &resolution, cp::kResolution }, std::pair { &stereoMode, cp::kStereoMode },
                          std::pair { &quality, cp::kQuality }, std::pair { &phase, cp::kPhase } }) {
        cAtt.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, id, *c)); addAndMakeVisible(c);
    }
    resolution.setTooltip("Frequency resolution (FFT size). High = finer, more precise in the lows, but more latency and CPU");
    stereoMode.setTooltip("Process left and right, or mid and side");
    quality.setTooltip("Analysis overlap: higher = smoother, more accurate processing, more CPU");
    phase.setTooltip("Minimum: no pre-ringing, less latency. Linear: no phase shift, more latency (= FFT size)");
    delta.setClickingTogglesState(true); delta.onColour = kSignature; delta.setTooltip("Delta: hear only what Calm removes");
    bAtt.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, cp::kDelta, delta));
    for (auto [b, id] : { std::pair { &lowLat, cp::kLowLatency }, std::pair { &autoGain, cp::kAutoGain } }) {
        b->setClickingTogglesState(true); b->setColour(juce::TextButton::buttonOnColourId, kSignature);
        bAtt.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, id, *b));
    }
    lowLat.setTooltip("Low latency: 0 samples, minimum phase without lookahead (reacts a bit later)");
    makeSegmented({ &soft, &hard }, kSignature); makeSegmented({ &scIn, &scExt }, kSignature);
    soft.setTooltip("Soft: adaptive, reacts the same at any input level");
    hard.setTooltip("Hard: level dependent, louder resonances are cut more (like a fixed threshold)");
    scIn.setTooltip("Detect from the plug-in's own input");
    scExt.setTooltip("Use the external side-chain input for detection");
    auto setChoice = [this](const juce::String& id, int m) { auto* prm = proc.apvts.getParameter(id); proc.undo.beginNewTransaction();
        prm->beginChangeGesture(); prm->setValueNotifyingHost(prm->convertTo0to1(float(m))); prm->endChangeGesture(); };
    soft.onClick = [setChoice] { setChoice(cp::kMode, 0); }; hard.onClick = [setChoice] { setChoice(cp::kMode, 1); };
    scIn.onClick = [setChoice] { setChoice(cp::kSidechain, 0); }; scExt.onClick = [setChoice] { setChoice(cp::kSidechain, 1); };
    for (auto* b : { &soft, &hard, &scIn, &scExt, &lowLat, &autoGain }) addAndMakeVisible(b);
    addAndMakeVisible(delta);
    autoGain.setTooltip("Compensates the level lost by the processing (slow, max +-12 dB) for fair bypass comparisons");
    assistB.setTooltip("Mixing Assist: listens to the track and proposes depth-curve nodes where something rings or sticks out "
                       "(narrow resonances, harsh or sibilant ranges), each with a reason; ADD puts a node on a free depth band");
    freezeB.setTooltip("Turn the resonances Calm keeps cutting into fixed notches (the dynamic part then only handles the rest)");
    clearB.setTooltip("Remove all frozen notches");
    makeSegmented({ &freezeB, &clearB }, kSignature);
    assistB.setClickingTogglesState(true);
    assistB.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffe8e2a0).withAlpha(0.45f));
    assistB.setToggleState(bool(p.uiState.getProperty("assistOpen", false)), juce::dontSendNotification);
    assistB.onClick = [this] {
        const bool on = assistB.getToggleState();
        proc.uiState.setProperty("assistOpen", on, nullptr); assist.setVisible(on);
        if (on && getWidth() < 1320) setSize(1320, getHeight()); else resized();
    };
    addChildComponent(assist); assist.setVisible(assistB.getToggleState());
    freezeB.onClick = [this] { applyFreeze(); };
    clearB.onClick = [this] { proc.undo.beginNewTransaction(); for (int b = 0; b < calm::kNumFreeze; ++b) setParam(cp::freezeId(b, "on"), 0.0f); };
    for (auto* b : { &assistB, &freezeB, &clearB }) addAndMakeVisible(b);
    addMouseListener(this, true);
    setResizable(true, true); setResizeLimits(1000, 560, 2400, 1500);
    restoring = false;
    setSize(juce::jlimit(assistB.getToggleState() ? 1320 : 1000, 2400, savedW), juce::jlimit(560, 1500, savedH));
    timerCallback(); startTimerHz(15);
}

CalmEditor::~CalmEditor() { removeMouseListener(this); setLookAndFeel(nullptr); }
void CalmEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

void CalmEditor::setParam(const juce::String& id, float v) {
    if (auto* p = proc.apvts.getParameter(id)) { p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(v)); p->endChangeGesture(); }
}

void CalmEditor::applyFreeze() {
    auto& e = proc.engine;
    const auto peaks = calm::findCurvePeaks(e.freezeSource().data(), e.bins(), proc.currentRate, e.fftSize(), calm::kNumFreeze, 1.0);
    proc.undo.beginNewTransaction();
    for (int b = 0; b < calm::kNumFreeze; ++b) {
        if (b < int(peaks.size())) {
            setParam(cp::freezeId(b, "freq"), float(peaks[size_t(b)].freq));
            setParam(cp::freezeId(b, "gain"), float(-juce::jmin(12.0, peaks[size_t(b)].valueDb)));
            setParam(cp::freezeId(b, "q"), float(juce::jlimit(2.0, 10.0, peaks[size_t(b)].q)));
            setParam(cp::freezeId(b, "on"), 1.0f);
        } else setParam(cp::freezeId(b, "on"), 0.0f);
    }
}

void CalmEditor::timerCallback() {
    const int m = int(proc.apvts.getRawParameterValue(cp::kMode)->load());
    soft.setToggleState(m == 0, juce::dontSendNotification); hard.setToggleState(m == 1, juce::dontSendNotification);
    const bool ext = proc.apvts.getRawParameterValue(cp::kSidechain)->load() > 0.5f;
    scIn.setToggleState(!ext, juce::dontSendNotification); scExt.setToggleState(ext, juce::dontSendNotification);
    const bool ll = lowLat.getToggleState();
    autoGain.setButtonText(autoGain.getToggleState() ? "AUTO " + juce::String(proc.engine.meterAutoGainDb.load(), 1) + " dB" : "AUTO GAIN");
    phase.setEnabled(!ll); quality.setEnabled(!ll);
}

void CalmEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Calm", kSignature);
    drawPanel(g, sidePanel.toFloat()); drawPanel(g, knobPanel.toFloat());
    juce::DropShadow(juce::Colours::black.withAlpha(0.5f), 12, { 0, 3 }).drawForRectangle(g, graph.getBounds());
    drawStatusBar(g, status);
    if (proc.getLatencySamples() > 0) {
        g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
        g.drawText("latency " + juce::String(proc.getLatencySamples()) + " smp", status.reduced(12, 0).removeFromRight(120), juce::Justification::centredRight);
    }
}

void CalmEditor::layoutKnob(LabeledKnob& k, juce::Rectangle<int> r, int labelH) {
    if (labelH > 0) k.label->setBounds(r.removeFromTop(labelH)); else k.label->setBounds({});
    k.knob->setBounds(r);
}

void CalmEditor::resized() {
    if (!restoring) { proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr); }
    auto r = getLocalBounds();
    header = r.removeFromTop(48);
    {
        auto h = header.reduced(12, 9);
        headerCtl.setBounds(h.removeFromRight(headerCtl.preferredWidth()));
        h.removeFromLeft(250);
        modeL.setBounds({}); soft.setBounds(h.removeFromLeft(54)); hard.setBounds(h.removeFromLeft(54)); h.removeFromLeft(16);
        scL.setBounds(h.removeFromLeft(26)); scIn.setBounds(h.removeFromLeft(40)); scExt.setBounds(h.removeFromLeft(44));
    }
    status = r.removeFromBottom(32);
    {
        auto s = status.reduced(10, 4);
        deltaL.setBounds(s.removeFromLeft(40)); s.removeFromLeft(4); delta.setBounds(s.removeFromLeft(26)); s.removeFromLeft(14);
        autoGain.setBounds(s.removeFromLeft(110)); s.removeFromLeft(18);
        s.removeFromRight(130);
        lowLat.setBounds(s.removeFromRight(108)); s.removeFromRight(14);
        phase.setBounds(s.removeFromRight(96)); phaseL.setBounds(s.removeFromRight(46)); s.removeFromRight(8);
        quality.setBounds(s.removeFromRight(80)); qualL.setBounds(s.removeFromRight(52)); s.removeFromRight(8);
        resolution.setBounds(s.removeFromRight(84)); resL.setBounds(s.removeFromRight(70));
    }
    r.reduce(10, 8);
    sidePanel = r.removeFromRight(216); r.removeFromRight(10);
    if (assist.isVisible()) { assist.setBounds(r.removeFromRight(peq::ui::DynAssistPanel::kWidth)); r.removeFromRight(10); }
    {
        auto side = sidePanel.reduced(10, 10);
        stereoTitle.setBounds(side.removeFromTop(14)); side.removeFromTop(2);
        stereoMode.setBounds(side.removeFromTop(24).reduced(10, 0)); side.removeFromTop(4);
        { auto row = side.removeFromTop(72); const int w = row.getWidth() / 2;
          layoutKnob(knobs[cp::kLink], row.removeFromLeft(w), 13); layoutKnob(knobs[cp::kFocus], row, 13); }
        side.removeFromTop(8); tiltTitle.setBounds(side.removeFromTop(14));
        auto hdr = side.removeFromTop(13); hdr.removeFromLeft(50); const int hw = hdr.getWidth() / 2;
        lowL.setBounds(hdr.removeFromLeft(hw)); highL.setBounds(hdr);
        const juce::String ids[3][2] = { { cp::kDetailTiltLo, cp::kDetailTiltHi }, { cp::kAttackTiltLo, cp::kAttackTiltHi }, { cp::kReleaseTiltLo, cp::kReleaseTiltHi } };
        juce::Label* names[] = { &detL, &atkL, &relL };
        const int rowH = juce::jmin(64, (side.getHeight() - 110) / 3);
        for (int i = 0; i < 3; ++i) {
            auto row = side.removeFromTop(rowH);
            names[i]->setBounds(row.removeFromLeft(50));
            const int kw = row.getWidth() / 2;
            layoutKnob(knobs[ids[i][0]], row.removeFromLeft(kw), 0); layoutKnob(knobs[ids[i][1]], row, 0);
        }
        side.removeFromTop(8); scaleTitle.setBounds(side.removeFromTop(14));
        auto row = side.removeFromTop(juce::jmin(84, side.getHeight())); const int w = row.getWidth() / 2;
        layoutKnob(knobs[cp::kMaxCut], row.removeFromLeft(w), 13); layoutKnob(knobs[cp::kTrim], row, 13);
        auto btm = side.removeFromBottom(26);
        assistB.setBounds(btm.removeFromLeft(btm.getWidth() / 3 + 4)); btm.removeFromLeft(6);
        freezeB.setBounds(btm.removeFromLeft(btm.getWidth() / 2)); clearB.setBounds(btm);
    }
    knobPanel = r.removeFromBottom(juce::jlimit(130, 170, r.getHeight() / 3)); r.removeFromBottom(10);
    {
        auto k = knobPanel.reduced(10, 8);
        const int heroW = juce::jmin(k.getHeight() + 30, k.getWidth() / 5);
        const int sw = (k.getWidth() - heroW) / 6;
        layoutKnob(knobs[cp::kDepth], k.removeFromLeft(heroW).withSizeKeepingCentre(heroW, k.getHeight()), 15);
        for (auto& id : { cp::kDetail, cp::kAttack, cp::kRelease, cp::kHarmonic, cp::kMix, cp::kOut }) {
            auto c = k.removeFromLeft(sw); layoutKnob(knobs[id], c.withSizeKeepingCentre(sw, juce::jmin(c.getHeight(), 118)), 15);
        }
    }
    graph.setBounds(r);
}
