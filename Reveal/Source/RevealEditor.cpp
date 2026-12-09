#include "RevealEditor.h"
#include "maskcore/RevealFormat.h"

using namespace peq::ui;
namespace rp = reveal::params;
namespace rf = reveal::fmt;

static const juce::Colour kSignature { 0xffff8ad8 };   // Reveal signature colour (design 2)

RevealEditor::LabeledKnob& RevealEditor::addKnob(const juce::String& id, const juce::String& name, juce::uint32 colour, bool small) {
    auto& lk = knobs[id];
    lk.knob = std::make_unique<reveal::ui::Knob>(small);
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

void RevealEditor::layoutKnob(LabeledKnob& k, juce::Rectangle<int> r) { k.label->setBounds(r.removeFromTop(14)); k.knob->setBounds(r); }

RevealEditor::RevealEditor(RevealProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 1180))), savedH(int(p.uiState.getProperty("height", 780))),
      headerCtl(p.apvts, p.undo, p.uiState, rp::kBypass, kSignature), graph(p), heat(p), gainView(p), calPanel(p) {
    lnf.signature = kSignature;
    setLookAndFeel(&lnf);
    addAndMakeVisible(headerCtl); addAndMakeVisible(graph); addAndMakeVisible(heat); addAndMakeVisible(gainView);
    // unmask panel
    addKnob(rp::kAmount, "AMOUNT", 0xffff8ad8, false).knob->getProperties().set("hero", true);
    knobs[rp::kAmount].knob->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 18);
    addKnob(rp::kSensitivity, "SENSITIVITY", 0xffffb44d, false);
    addKnob(rp::kAttack, "ATTACK", 0xff7ee081, true); addKnob(rp::kRelease, "RELEASE", 0xff7ee081, true);
    addKnob(rp::kMaxCut, "MAX CUT", 0xffff6f91, true); addKnob(rp::kMaxLift, "MAX LIFT", 0xff8be37a, true);
    addKnob(rp::kFreqLo, "LOW", 0xff8fb8ff, true); addKnob(rp::kFreqHi, "HIGH", 0xff8fb8ff, true);
    addKnob(rp::kMix, "MIX", 0xff8fb8ff, true); addKnob(rp::kOutput, "OUTPUT", 0xff8fb8ff, true);
    knobs[rp::kAmount].knob->setTooltip("How strongly the masked regions are cut (Cut Masker) or lifted (Lift Target): 100 % = 1 dB per dB of loudness loss");
    knobs[rp::kSensitivity].knob->setTooltip("Masking threshold: the processor acts where the target loses more than (100 % - sensitivity) x 12 dB of loudness");
    knobs[rp::kMaxCut].knob->setTooltip("Largest cut of the masker (Cut Masker mode)");
    knobs[rp::kMaxLift].knob->setTooltip("Largest boost of the target (Lift Target mode)");
    knobs[rp::kFreqLo].knob->setTooltip("Lower frequency limit of the processing"); knobs[rp::kFreqHi].knob->setTooltip("Upper frequency limit of the processing");
    knobs[rp::kAttack].knob->setTooltip("How fast the gain change follows when masking starts (1-200 ms, default 20 ms)");
    knobs[rp::kRelease].knob->setTooltip("How fast the gain change returns when masking ends (10-2000 ms, default 200 ms)");
    knobs[rp::kMix].knob->setTooltip("Blend of the unprocessed and the processed signal (100 % = fully processed)");
    knobs[rp::kOutput].knob->setTooltip("Output gain after the processing (-24 to +24 dB)");
    styleCaption(unmaskTitle, "UNMASK", 11.0f); addAndMakeVisible(unmaskTitle);
    applyBox.addItemList(rp::kApplyModes, 1); engineBox.addItemList(rp::kEngines, 1); listenBox.addItemList(rp::kListenModes, 1);
    for (auto [c, id] : { std::pair { &applyBox, rp::kApply }, std::pair { &engineBox, rp::kEngine }, std::pair { &listenBox, rp::kListen } }) {
        cAtt.push_back(std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, id, *c)); addAndMakeVisible(c);
    }
    engineBox.setTooltip("Low Latency: minimum-phase dynamic bells, 0 samples. Linear Phase: STFT, latency about 43 ms (reported to the host)");
    listenBox.setTooltip("Delta: hear only what is removed / added. Target: Masked Parts / Masker: Masking Parts: solo the regions where the decision acts");
    applyBox.setTooltip("Process both channels, only the mid or only the side signal");
    for (auto [l, t] : { std::pair { &applyL, "Apply" }, std::pair { &engineL, "Processing" }, std::pair { &listenL, "Listen" } }) {
        l->setText(t, juce::dontSendNotification); l->setFont(juce::FontOptions(11.0f)); l->setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
        l->setJustificationType(juce::Justification::centredLeft); addAndMakeVisible(l);
    }
    makeSegmented({ &cutB, &liftB }, kSignature);
    cutB.setTooltip("Reveal sits on the masking track (e.g. guitars); the target (e.g. vocal) comes in through the side chain");
    liftB.setTooltip("Reveal sits on the target track; the masker comes in through the side chain");
    cutB.onClick = [this] { setChoice(rp::kMode, 0); }; liftB.onClick = [this] { setChoice(rp::kMode, 1); };
    makeSegmented({ &erbB, &barkB, &hzB }, kSignature);
    erbB.setTooltip("Frequency axis: ERB-number scale (auditory filter spacing, the model's own scale)");
    barkB.setTooltip("Frequency axis: Bark (critical-band rate)"); hzB.setTooltip("Frequency axis: logarithmic Hz");
    auto setAxis = [this](int a) { proc.uiState.setProperty("axis", a, nullptr); graph.repaint(); heat.repaint(); };
    erbB.onClick = [setAxis] { setAxis(0); }; barkB.onClick = [setAxis] { setAxis(1); }; hzB.onClick = [setAxis] { setAxis(2); };
    makeSegmented({ &trackB, &analyzerB }, kSignature);
    trackB.setTooltip("Track role: only broadcasts this track's analysis to the Analyzer instances of the group (minimal CPU and UI)");
    analyzerB.setTooltip("Analyzer role: full view; sees all Track instances of the group");
    trackB.onClick = [this] { proc.uiState.setProperty("role", 0, nullptr); applyRoleVisibility(); resized(); repaint(); };
    analyzerB.onClick = [this] { proc.uiState.setProperty("role", 1, nullptr); applyRoleVisibility(); resized(); repaint(); };
    for (auto* b : { &cutB, &liftB, &erbB, &barkB, &hzB, &trackB, &analyzerB }) addAndMakeVisible(b);
    styleCaption(sessionTitle, "SESSION", 11.0f); addAndMakeVisible(sessionTitle);
    for (auto [l, t] : { std::pair { &groupL, "Group" }, std::pair { &offsetL, "Offset" } }) {
        l->setText(t, juce::dontSendNotification); l->setFont(juce::FontOptions(11.5f)); l->setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
        l->setJustificationType(juce::Justification::centredRight); addAndMakeVisible(l);
    }
    groupEdit.setText(p.groupName(), false);
    groupEdit.setTooltip("Instances with the same group name see each other (one group per song / project)");
    groupEdit.onReturnKey = groupEdit.onFocusLost = [this] {
        const auto g = groupEdit.getText().trim();
        if (g != proc.groupName()) proc.uiState.setProperty("group", g.isEmpty() ? juce::String("Default") : g, nullptr);
    };
    offsetEdit.setText(juce::String(double(p.uiState.getProperty("offsetMs", 0.0)), 1), false);
    offsetEdit.setInputRestrictions(8, "-0123456789.");
    offsetEdit.setTooltip("Delay compensation: latency of the plug-ins before Reveal on this track (ms); aligns this track with the others");
    offsetEdit.onReturnKey = offsetEdit.onFocusLost = [this] {
        const double v = juce::jlimit(-500.0, 500.0, offsetEdit.getText().getDoubleValue());
        proc.uiState.setProperty("offsetMs", v, nullptr); offsetEdit.setText(juce::String(v, 1), false);
    };
    addAndMakeVisible(groupEdit); addAndMakeVisible(offsetEdit);
    lastSession = std::make_unique<maskcore::SessionFrame>();
    makeSegmented({ &viewScB, &viewSessB }, kSignature);
    viewScB.setTooltip("Target vs. masker from this instance and its side chain");
    viewSessB.setTooltip("All tracks of the group: overlay, selected pair, masking matrix and conflict list");
    viewScB.onClick = [this] { proc.uiState.setProperty("view", 0, nullptr); applyRoleVisibility(); resized(); };
    viewSessB.onClick = [this] { proc.uiState.setProperty("view", 1, nullptr); applyRoleVisibility(); resized(); };
    addAndMakeVisible(viewScB); addAndMakeVisible(viewSessB);
    for (auto [l, t] : { std::pair { &targetL, "Target" }, std::pair { &maskerL, "Masker" } }) {
        l->setText(t, juce::dontSendNotification); l->setFont(juce::FontOptions(11.0f)); l->setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
        addAndMakeVisible(l);
    }
    targetBox.setTooltip("Track whose audibility is analysed"); maskerBox.setTooltip("Masker for the pair view: all other tracks or one track");
    targetBox.onChange = [this] {
        const int i = targetBox.getSelectedItemIndex();
        proc.analysis.session().targetOwner = i >= 0 && i < int(boxOwners.size()) ? boxOwners[size_t(i)] : 0;
    };
    maskerBox.onChange = [this] {
        const int i = maskerBox.getSelectedItemIndex() - 1;   // item 0 = all others
        proc.analysis.session().maskerOwner = i >= 0 && i < int(boxOwners.size()) ? boxOwners[size_t(i)] : 0;
    };
    addAndMakeVisible(targetBox); addAndMakeVisible(maskerBox);
    addAndMakeVisible(matrix); addAndMakeVisible(conflicts);
    matrix.onSelect = [this](int a, int b) {
        proc.analysis.session().targetOwner = lastSession->owners[b]; proc.analysis.session().maskerOwner = lastSession->owners[a];
        targetBox.setSelectedItemIndex(b, juce::dontSendNotification); maskerBox.setSelectedItemIndex(a + 1, juce::dontSendNotification);
    };
    conflicts.stateOf = [this](int slot, uint64_t owner, maskcore::bus::UnmaskState& u) { return proc.bus.unmaskState(slot, owner, u); };
    conflicts.onUndo = [this](const maskcore::Conflict& c, const maskcore::SessionFrame& f) {
        maskcore::bus::SharedBus::Command cmd; cmd.kind = 1; cmd.from = proc.bus.slotIndex();
        const bool ok = proc.sendSuggestion(f.slots[c.masker], f.owners[c.masker], cmd);
        conflicts.status = ok ? "Undone: the Reveal on " + juce::String(f.names[c.masker]) + " is back to its settings before LOWER."
                              : juce::String("Could not reach that instance (closed?)");
        conflicts.repaint();
    };
    undoLowerB.setTooltip("Take back what LOWER (in an Analyzer's conflict list) set on this Reveal: back to the settings before it");
    undoLowerB.onClick = [this] { proc.undoSuggestion(); repaint(banner); };
    addChildComponent(undoLowerB);
    conflicts.onApply = [this](const maskcore::Conflict& c, const maskcore::SessionFrame& f) {
        maskcore::bus::SharedBus::Command cmd;
        cmd.mode = 0; cmd.from = proc.bus.slotIndex(); cmd.freqLo = juce::jlimit(20.0f, 20000.0f, c.f1 / 1.2f); cmd.freqHi = juce::jlimit(20.0f, 20000.0f, c.f2 * 1.2f);
        cmd.maxCut = juce::jlimit(1.0f, 24.0f, c.cutDb); cmd.amount = 70; cmd.sensitivity = 50;
        const bool ok = proc.sendSuggestion(f.slots[c.masker], f.owners[c.masker], cmd);
        int st = 2; reveal::ui::ConflictList::sideChainStatus(c, f, st);
        conflicts.status = ok ? "Set on " + juce::String(f.names[c.masker]) + "'s Reveal: Cut Masker " + juce::String(reveal::fmt::hz(cmd.freqLo))
                                + " - " + juce::String(reveal::fmt::hz(cmd.freqHi)) + ", Max Cut " + juce::String(reveal::fmt::db(cmd.maxCut, 0))
                                + ". The row shows what that Reveal does now; UNDO LOWER takes it back."
                                + (st == 0 ? juce::String() : " Route " + juce::String(f.names[c.target]) + " into its side chain, otherwise nothing changes.")
                              : juce::String("Could not reach that instance (closed?)");
        conflicts.repaint();
    };
    styleCaption(calTitle, "LISTENING", 11.0f); addAndMakeVisible(calTitle);
    styleCaption(readTitle, "LOUDNESS", 11.0f); addAndMakeVisible(readTitle);
    calHelp.setText("level of a full-scale sine (0 dBFS) at the listening position. Masking depends on level: set it to your monitoring level.",
                    juce::dontSendNotification);
    calHelp.setFont(juce::FontOptions(10.5f)); calHelp.setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
    calHelp.setJustificationType(juce::Justification::topLeft); addAndMakeVisible(calHelp);
    calKnob.setColour(juce::Slider::rotarySliderFillColourId, kSignature);
    calKnob.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 100, 18);
    calKnob.setColour(juce::Slider::textBoxTextColourId, colours::curve);
    calKnob.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    calKnob.getProperties().set("hero", true);
    calKnob.setDoubleClickReturnValue(true, 90.0, juce::ModifierKeys::altModifier);
    addAndMakeVisible(calKnob);
    calAtt = peq::ui::attachKnob(p.apvts, rp::kCalSpl, calKnob);
    for (auto* k : { &calHpKnob }) {
        k->setColour(juce::Slider::rotarySliderFillColourId, kSignature); k->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 100, 18);
        k->setColour(juce::Slider::textBoxTextColourId, colours::curve); k->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k->getProperties().set("hero", true); k->setDoubleClickReturnValue(true, 90.0, juce::ModifierKeys::altModifier); addAndMakeVisible(k);
    }
    calHpAtt = peq::ui::attachKnob(p.apvts, rp::kCalSplHp, calHpKnob);
    calKnob.setTooltip("Monitors: SPL of a full-scale sine (0 dBFS) at the listening position (Manual level)");
    calHpKnob.setTooltip("Headphones: SPL of a full-scale sine (0 dBFS) at the ear (Manual level)");
    makeSegmented({ &monB, &hpB }, kSignature); makeSegmented({ &psyB, &lvlB }, kSignature);
    monB.setTooltip("Listening on loudspeakers: free-field ear, both ears hear both speakers");
    hpB.setTooltip("Listening on headphones: diffuse-field ear, left ear = left channel, right ear = right channel");
    psyB.setTooltip("Psychoacoustic model: level-dependent masking, absolute threshold, partial loudness (recommended)");
    lvlB.setTooltip("Level model (simple): only the level ratio of target and masker per ERB band; needs no calibration, ignores audibility");
    monB.onClick = [this] { setChoice(rp::kListening, 0); }; hpB.onClick = [this] { setChoice(rp::kListening, 1); };
    psyB.onClick = [this] { setChoice(rp::kModel, 0); }; lvlB.onClick = [this] { setChoice(rp::kModel, 1); };
    levelBox.addItemList(rp::kLevelModes, 1);
    levelAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, rp::kLevelMode, levelBox);
    levelBox.setTooltip("Auto: Reveal assumes the mix plays at 70 / 80 / 90 phon and sets the calibration itself. Manual: enter the measured level");
    calibrateB.setTooltip("Calibration assistant: reference noise, then type the level shown by a phone SPL meter app");
    for (auto* c : std::initializer_list<juce::Component*> { &monB, &hpB, &psyB, &lvlB, &levelBox, &calibrateB }) addAndMakeVisible(c);
    addChildComponent(calPanel);
    calibrateB.onClick = [this] { calPanel.setVisible(true); calPanel.toFront(true); };
    calPanel.onClose = [this] { calPanel.setVisible(false); };
    analysisBox.addItemList(rp::kAnalysisModes, 1); addAndMakeVisible(analysisBox);
    analysisBox.setTooltip("Stereo analysis for the display: Mono (sum), Left / Right (each channel one ear) or Mid / Side. Auto follows the listening profile");
    anaAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, rp::kAnalysis, analysisBox);
    for (auto [l, t] : { std::pair { &analysisL, "Stereo" }, std::pair { &axisL, "Axis" }, std::pair { &nameL, "Track" } }) {
        l->setText(t, juce::dontSendNotification); l->setFont(juce::FontOptions(11.5f)); l->setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
        l->setJustificationType(juce::Justification::centredRight); addAndMakeVisible(l);
    }
    nameEdit.setTextToShowWhenEmpty("host track name", colours::gridText);
    nameEdit.setText(p.uiState.getProperty("trackName").toString(), false);
    nameEdit.setTooltip("Name of this track in Reveal (empty: the host's track name)");
    nameEdit.onTextChange = [this] { proc.uiState.setProperty("trackName", nameEdit.getText().trim(), nullptr); };
    addAndMakeVisible(nameEdit);
    priorityBox.setTooltip("What this track is meant to be in the mix. Reveal reports a conflict only when a track masks one that is at least as "
                           "important: a lead vocal covering a pad is the intended balance, a pad covering the lead vocal is a conflict. "
                           "Background tracks may be masked. Auto: from the track name (vocal / lead -> Lead, pad / ambience / backing -> Background).");
    priorityBox.onChange = [this] { if (priorityBox.getSelectedId() > 0) proc.uiState.setProperty("priority", priorityBox.getSelectedId() - 1, nullptr); };
    addAndMakeVisible(priorityBox);
    updatePriorityBox();
    applyRoleVisibility();
    addMouseListener(this, true);
    setResizable(true, true); setResizeLimits(1120, 720, 2400, 1500);
    restoring = false;
    setSize(juce::jlimit(1120, 2400, savedW), juce::jlimit(720, 1500, savedH));
    timerCallback(); startTimerHz(30);
}

RevealEditor::~RevealEditor() { proc.calNoise = false; removeMouseListener(this); setLookAndFeel(nullptr); }
void RevealEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

bool RevealEditor::sessionView() const { return proc.role() == maskcore::bus::Role::Analyzer && int(proc.uiState.getProperty("view", 0)) == 1; }

void RevealEditor::refreshSessionBoxes() {
    const auto& f = *lastSession;
    std::vector<uint64_t> owners(f.owners, f.owners + f.nTracks);
    juce::StringArray names; for (int i = 0; i < f.nTracks; ++i) names.add(juce::String(i + 1) + " " + juce::String(f.names[i]));
    if (owners == boxOwners && names == boxNames) return;
    boxOwners = owners; boxNames = names;
    targetBox.clear(juce::dontSendNotification); maskerBox.clear(juce::dontSendNotification);
    targetBox.addItemList(names, 1); maskerBox.addItem("All other tracks", 1); maskerBox.addItemList(names, 2);
    targetBox.setSelectedItemIndex(f.target, juce::dontSendNotification);
    maskerBox.setSelectedItemIndex(f.masker < 0 ? 0 : f.masker + 1, juce::dontSendNotification);
}

void RevealEditor::updateCalibrationPanel() {
    const bool analyzer = proc.role() == maskcore::bus::Role::Analyzer;
    const bool hp = proc.headphones(), autoL = proc.autoLevel(), lvl = proc.levelModel();
    monB.setToggleState(!hp, juce::dontSendNotification); hpB.setToggleState(hp, juce::dontSendNotification);
    psyB.setToggleState(!lvl, juce::dontSendNotification); lvlB.setToggleState(lvl, juce::dontSendNotification);
    calKnob.setVisible(analyzer && !hp); calHpKnob.setVisible(analyzer && hp);
    for (auto* k : { &calKnob, &calHpKnob }) { k->setEnabled(!autoL && !lvl); k->setAlpha(autoL || lvl ? 0.35f : 1.0f); }
    calibrateB.setEnabled(!lvl); calibrateB.setAlpha(lvl ? 0.35f : 1.0f);
    levelBox.setEnabled(!lvl); levelBox.setAlpha(lvl ? 0.35f : 1.0f);
    juce::String help;
    if (lvl) help = "Level model: no calibration needed; level ratios only.";
    else if (autoL) help = "Auto: calibration follows the mix, now " + juce::String(reveal::fmt::dbSpl(proc.effectiveCal.load())) + " (0 dBFS sine).";
    else help = "Manual: SPL of a full-scale sine at your ears. Use CALIBRATE... to measure it.";
    calHelp.setText(help, juce::dontSendNotification);
}

void RevealEditor::applyRoleVisibility() {
    const bool analyzer = proc.role() == maskcore::bus::Role::Analyzer;
    const bool sess = sessionView();
    for (juce::Component* c : std::initializer_list<juce::Component*> { &matrix, &conflicts, &targetBox, &maskerBox, &targetL, &maskerL }) c->setVisible(sess);
    viewScB.setVisible(analyzer); viewSessB.setVisible(analyzer);
    heat.setDecimation(sess ? 1 : 2);
    if (!sess) graph.clearOverlay();
    for (juce::Component* c : std::initializer_list<juce::Component*> { &monB, &hpB, &psyB, &lvlB, &levelBox, &calibrateB })
        c->setVisible(analyzer);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &graph, &heat, &calTitle, &calHelp, &readTitle, &sessionTitle,
                                                                       &analysisBox, &analysisL, &axisL, &erbB, &barkB, &hzB })
        c->setVisible(analyzer);
}

void RevealEditor::drawSession(juce::Graphics& g, juce::Rectangle<int> r) {
    g.setFont(juce::FontOptions(11.0f));
    g.setColour(colours::gridText.brighter(0.2f));
    g.drawText("group \"" + proc.groupName() + "\" via " + proc.busStatus() + ", " + juce::String(proc.otherInstances()) + " other instance(s)",
               r.removeFromTop(16), juce::Justification::centredLeft);
    if (!haveMulti) return;
    const auto& m = lastMulti;
    for (int i = 1; i < m.nTracks && r.getHeight() >= 15; ++i) {
        const auto& t = m.tracks[i];
        auto row = r.removeFromTop(15);
        g.setColour(t.colour != 0 ? juce::Colour(t.colour).withAlpha(1.0f) : colours::reference);
        g.fillEllipse(row.removeFromLeft(10).toFloat().withSizeKeepingCentre(6, 6));
        g.setColour(colours::curve.withAlpha(0.9f));
        g.drawText(juce::String(t.name), row.removeFromLeft(96), juce::Justification::centredLeft);
        g.setColour(colours::gridText.brighter(0.3f));
        g.drawText(maskcore::bus::priorityName(maskcore::bus::Priority(t.priority)), row.removeFromLeft(62), juce::Justification::centredLeft);
        g.setColour(t.aligned ? colours::gridText.brighter(0.3f) : juce::Colour(0xffffe066));
        g.drawText(juce::String(t.role == 0 ? "track" : "analyzer") + (t.otherProcess ? " (other process)" : "") + (t.aligned ? ", aligned" : ", no aligned frame") + ", "
                   + juce::String(reveal::fmt::ms(std::abs(t.lagMs))) + (t.lagMs >= 0 ? " behind" : " ahead"), row, juce::Justification::centredLeft);
    }
}

void RevealEditor::drawTrackRole(juce::Graphics& g, juce::Rectangle<int> r) {
    drawPanel(g, r.toFloat());
    auto t = r.reduced(24, 20);
    g.setColour(kSignature); g.setFont(juce::FontOptions(18.0f));
    g.drawText("Track role: " + proc.displayName(), t.removeFromTop(28), juce::Justification::centredLeft);
    g.setColour(colours::curve.withAlpha(0.85f)); g.setFont(juce::FontOptions(13.0f));
    g.drawFittedText("This instance only analyses its own track and broadcasts the result (excitation pattern and tonality, no audio) to the "
                     "Analyzer instances of group \"" + proc.groupName() + "\". Switch to ANALYZER for the full view. The Unmask processor "
                     "below works in both roles.", t.removeFromTop(60), juce::Justification::topLeft, 4);
    t.removeFromTop(8);
    g.setColour(colours::gridText.brighter(0.3f));
    g.drawText("Bus: " + proc.busStatus() + "   slot " + juce::String(proc.bus.slotIndex()) + "   other instances: "
               + juce::String(proc.otherInstances()), t.removeFromTop(20), juce::Justification::centredLeft);
    g.drawText("Calibration: " + juce::String(reveal::fmt::dbSpl(proc.effectiveCal.load()))
               + " (shared by the group)", t.removeFromTop(20), juce::Justification::centredLeft);
    if (proc.lastReceived.isNotEmpty()) {
        t.removeFromTop(8); g.setColour(juce::Colour(0xff8be37a));
        g.drawFittedText(proc.lastReceived, t.removeFromTop(36), juce::Justification::topLeft, 2);
    }
}

void RevealEditor::setChoice(const juce::String& id, int v) {
    auto* prm = proc.apvts.getParameter(id); proc.undo.beginNewTransaction();
    prm->beginChangeGesture(); prm->setValueNotifyingHost(prm->convertTo0to1(float(v))); prm->endChangeGesture();
}

void RevealEditor::timerCallback() {
    maskcore::DisplayFrame d; bool any = false;
    const bool sess = sessionView();
    const double aSc = 1.0 - std::exp(-0.0025 / 2.0), aSess = 1.0 - std::exp(-0.01 / 2.0);
    while (proc.analysis.display.pop(d)) {
        const bool active = d.stlTarget > 0.05f;
        if (!sess) { heat.addColumn(d); graph.setFrame(d, 0.0025, active); }
        if (active) lossAvg += float(aSc * (d.lossPercent - lossAvg));
        last = d; any = !sess || any;
    }
    {
        bool gotS = false;
        while (proc.analysis.sessionFrames().pop(*lastSession)) {
            gotS = true; haveSession = true;
            if (sess) {   // the selected pair drives the main graph and the heatmap
                maskcore::DisplayFrame s2; const auto& f = *lastSession;
                s2.nch = f.nch;
                for (int i = 0; i < f.nch; ++i) { s2.targetDb[i] = f.targetDb[i]; s2.maskerDb[i] = f.maskerDb[i]; s2.thresholdDb[i] = f.thresholdDb[i]; s2.marginDb[i] = f.marginDb[i]; s2.lossDb[i] = f.lossDb[i]; }
                const bool active = f.targetStl > 0.05f;
                graph.setFrame(s2, 0.01, active); heat.addColumn(s2); any = true;
                if (active) lossAvgSess += float(aSess * (f.lossPercent - lossAvgSess));
            }
        }
        if (gotS) {
            refreshSessionBoxes(); matrix.setFrame(*lastSession); conflicts.setFrame(*lastSession);
        }
    }
    if (any) { haveLast = true; idleTicks = 0; } else if (++idleTicks > 3) graph.decay();
    { maskcore::MultiFrame m; while (proc.analysis.multi.pop(m)) { lastMulti = m; haveMulti = true; } }
    viewScB.setToggleState(!sess, juce::dontSendNotification); viewSessB.setToggleState(sess, juce::dontSendNotification);
    if (sess && haveMulti && haveSession) {
        std::vector<juce::Colour> cols;
        for (int i = 0; i < lastMulti.nTracks; ++i) {
            int k = -1; for (int j = 0; j < lastSession->nTracks; ++j) if (lastSession->owners[j] == lastMulti.tracks[i].owner) k = j;
            cols.push_back(k >= 0 ? reveal::ui::trackColour(*lastSession, k) : colours::band(i));
        }
        int ti = 0; for (int i = 0; i < lastMulti.nTracks; ++i) if (lastMulti.tracks[i].owner == lastSession->owners[lastSession->target]) ti = i;
        graph.setOverlay(lastMulti, ti, cols);
    }
    const bool trackRole = proc.role() == maskcore::bus::Role::Track;
    trackB.setToggleState(trackRole, juce::dontSendNotification); analyzerB.setToggleState(!trackRole, juce::dontSendNotification);
    if (trackRole == graph.isVisible()) { applyRoleVisibility(); resized(); }
    repaint(sessionArea); repaint(trackInfo); repaint(banner);
    undoLowerB.setVisible(proc.suggestionState() != 0);
    const bool lift = int(proc.apvts.getRawParameterValue(rp::kMode)->load()) == 1;
    cutB.setToggleState(!lift, juce::dontSendNotification); liftB.setToggleState(lift, juce::dontSendNotification);
    const int ax = int(proc.uiState.getProperty("axis", 0));
    erbB.setToggleState(ax == 0, juce::dontSendNotification); barkB.setToggleState(ax == 1, juce::dontSendNotification); hzB.setToggleState(ax == 2, juce::dontSendNotification);
    const auto me = proc.displayName();
    if (sess && haveSession) {
        const auto& f = *lastSession;
        graph.targetName = juce::String(f.names[f.target]);
        graph.maskerName = f.masker < 0 ? juce::String("all other tracks") : juce::String(f.names[f.masker]);
    } else { graph.targetName = lift ? me : juce::String("side chain"); graph.maskerName = lift ? juce::String("side chain") : me; }
    // controls inactive in the current mode are greyed out
    knobs[rp::kMaxCut].knob->setEnabled(!lift); knobs[rp::kMaxCut].label->setEnabled(!lift);
    knobs[rp::kMaxLift].knob->setEnabled(lift); knobs[rp::kMaxLift].label->setEnabled(lift);
    const bool monitor = int(proc.apvts.getRawParameterValue(rp::kListen)->load()) >= 2;   // solo listening ignores mix
    knobs[rp::kMix].knob->setEnabled(!monitor); knobs[rp::kMix].label->setEnabled(!monitor);
    applyBox.setEnabled(proc.getTotalNumInputChannels() > 1 || true);
    for (auto& [id, k] : knobs) { k.knob->setAlpha(k.knob->isEnabled() ? 1.0f : 0.35f); k.label->setAlpha(k.label->isEnabled() ? 1.0f : 0.35f); }
    gainView.update();
    updatePriorityBox();
    updateCalibrationPanel();
    if (calPanel.isVisible()) calPanel.update();
    graph.repaint(); heat.repaint(); repaint(readArea);
}

juce::StringArray RevealEditor::readoutLines() const {
    juce::StringArray s;
    if (proc.levelModel()) {   // relative values only: no loudness in sone / phon without calibration
        const bool sv = sessionView() && haveSession;
        const auto tn = sv ? juce::String(lastSession->names[lastSession->target])
                           : (int(proc.apvts.getRawParameterValue(rp::kMode)->load()) == 1 ? proc.displayName() : juce::String("Side chain"));
        s.add("Target (" + tn + ")");
        s.add("  masked     " + juce::String(rf::percent(sv ? lossAvgSess : lossAvg)) + " (avg)");
        s.add("  Level model: level ratios only,");
        s.add("  no loudness values (sone / phon)");
        return s;
    }
    if (sessionView() && haveSession) {
        const auto& f = *lastSession;
        s.add("Target (" + juce::String(f.names[f.target]) + ")");
        s.add("  alone      " + juce::String(rf::sone(f.targetStl)) + "   " + juce::String(rf::phon(f.phon[f.target])));
        s.add("  in the mix " + juce::String(rf::sone(f.targetPartial)));
        s.add("  loss       " + juce::String(rf::percent(lossAvgSess)) + " (avg 2 s)");
        s.add("Tracks (loudness alone)");
        for (int i = 0; i < f.nTracks && i < 8; ++i)
            s.add("  " + juce::String(f.names[i]).substring(0, 10).paddedRight(' ', 10) + " " + juce::String(rf::sone(f.loudness[i])) + "  " + juce::String(rf::phon(f.phon[i])));
        return s;
    }
    const bool lift = int(proc.apvts.getRawParameterValue(rp::kMode)->load()) == 1;
    const auto me = proc.displayName();
    const auto tn = lift ? me : juce::String("Side chain"), mn = lift ? juce::String("Side chain") : me;
    const auto& d = last;
    s.add("Target (" + tn + ")");
    s.add("  alone      " + juce::String(rf::sone(d.stlTarget)) + "   " + juce::String(rf::phon(d.phonTarget)));
    s.add("  in the mix " + juce::String(rf::sone(d.stlPartial)) + "   " + juce::String(rf::phon(d.phonPartial)));
    s.add("  loss       " + juce::String(rf::percent(lossAvg)) + " (avg 2 s)");
    s.add("Masker (" + mn + ")");
    s.add("  loudness   " + juce::String(rf::sone(d.stlMasker)) + "   " + juce::String(rf::phon(d.phonMasker)));
    s.add("Level   target " + juce::String(rf::dbSpl(d.targetLevelDb)));
    s.add("        masker " + juce::String(rf::dbSpl(d.maskerLevelDb)));
    return s;
}

void RevealEditor::drawReadouts(juce::Graphics& g, juce::Rectangle<int> r) {
    const auto lines = readoutLines();
    g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain));
    for (int i = 0; i < lines.size(); ++i) {
        const bool head = !lines[i].startsWith(" ") && !lines[i].startsWith("Level");
        if (lines[i].startsWith("Tracks")) r.removeFromTop(6);
        g.setColour(head ? (i == 0 ? kSignature : colours::reference) : colours::curve.withAlpha(haveLast ? 0.9f : 0.4f));
        g.drawText(lines[i], r.removeFromTop(18), juce::Justification::centredLeft);
        if (i == 3 || i == 5) r.removeFromTop(6);
    }
}

void RevealEditor::updatePriorityBox() {
    // the Auto entry shows what the name gives ("Auto (lead)"); rebuilt only when that changes
    const auto autoText = "Auto (" + juce::String(maskcore::bus::priorityName(maskcore::bus::autoPriority(proc.displayName().toStdString()))) + ")";
    if (priorityBox.getNumItems() > 0 && priorityBox.getItemText(0) == autoText) return;
    const int sel = int(proc.uiState.getProperty("priority", 0)) + 1;
    priorityBox.clear(juce::dontSendNotification);
    priorityBox.addItem(autoText, 1); priorityBox.addItem("Lead", 2); priorityBox.addItem("Normal", 3); priorityBox.addItem("Background", 4);
    priorityBox.setSelectedId(juce::jlimit(1, 4, sel), juce::dontSendNotification);
}

juce::String RevealEditor::sideChainName() const {
    if (!haveSession || lastSession->nTracks < 1) return {};
    const int k = lastSession->scOf[0];   // index 0 = this instance
    return k >= 0 && k < lastSession->nTracks ? juce::String(lastSession->names[k]) : juce::String();
}

void RevealEditor::drawBanner(juce::Graphics& g, juce::Rectangle<int> r) {
    if (r.isEmpty()) return;
    int state = 0; const auto text = proc.whatHappens(sideChainName(), state);
    if (sessionView() && state != 0) state = 2;
    const juce::Colour c = state == 0 ? juce::Colour(0xff8be37a) : state == 1 ? juce::Colour(0xffffb347) : colours::gridText.brighter(0.2f);
    g.setColour(colours::panel.brighter(0.05f)); g.fillRoundedRectangle(r.toFloat(), 6.0f);
    g.setColour(c.withAlpha(0.5f)); g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 6.0f, 1.0f);
    auto t = r.reduced(10, 0);
    if (proc.suggestionState() != 0) t.removeFromRight(104);   // UNDO LOWER button
    g.setColour(c); g.fillEllipse(t.removeFromLeft(10).toFloat().withSizeKeepingCentre(8, 8)); t.removeFromLeft(6);
    g.setFont(juce::FontOptions(12.5f)); g.setColour(colours::curve.withAlpha(0.95f));
    auto txt = text;
    if (sessionView())
        txt = state == 0 ? "Session view (analysis only). This Reveal itself: " + text
                         : juce::String("Session view: analysis only, nothing here changes audio. The buttons in the conflict list set the Reveal on the masking track.");
    if (proc.suggestionState() != 0)
        txt = proc.suggestionText() + (sessionView() ? juce::String() : "  Now: " + text);
    g.drawText(txt, t, juce::Justification::centredLeft, true);
}

void RevealEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Reveal", kSignature);
    drawPanel(g, unmaskPanel.toFloat());
    if (proc.role() == maskcore::bus::Role::Track) { drawTrackRole(g, trackInfo); }
    else { drawPanel(g, side.toFloat()); drawSession(g, sessionArea); }
    drawStatusBar(g, status);
    if (proc.role() == maskcore::bus::Role::Analyzer) drawReadouts(g, readArea);
    drawBanner(g, banner);
    g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
    g.drawText(juce::String(proc.getLatencySamples()) + " smp", status.reduced(12, 0).removeFromRight(70), juce::Justification::centredRight);
}

void RevealEditor::resized() {
    if (!restoring) { proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr); }
    calPanel.setBounds(getLocalBounds().withTrimmedTop(48));
    auto r = getLocalBounds();
    header = r.removeFromTop(48);
    {
        auto h = header.reduced(12, 9);
        headerCtl.setBounds(h.removeFromRight(headerCtl.preferredWidth()));
        h.removeFromLeft(250);
        cutB.setBounds(h.removeFromLeft(104)); liftB.setBounds(h.removeFromLeft(104)); h.removeFromLeft(18);
        trackB.setBounds(h.removeFromLeft(70)); analyzerB.setBounds(h.removeFromLeft(90));
    }
    status = r.removeFromBottom(32);
    {
        auto s = status.reduced(10, 4);
        nameL.setBounds(s.removeFromLeft(36)); s.removeFromLeft(4); nameEdit.setBounds(s.removeFromLeft(104)); s.removeFromLeft(4);
        priorityBox.setBounds(s.removeFromLeft(118)); s.removeFromLeft(10);
        analysisL.setBounds(s.removeFromLeft(44)); s.removeFromLeft(4); analysisBox.setBounds(s.removeFromLeft(96)); s.removeFromLeft(10);
        axisL.setBounds(s.removeFromLeft(28)); s.removeFromLeft(4);
        erbB.setBounds(s.removeFromLeft(44)); barkB.setBounds(s.removeFromLeft(50)); hzB.setBounds(s.removeFromLeft(38)); s.removeFromLeft(10);
        viewScB.setBounds(s.removeFromLeft(80)); viewSessB.setBounds(s.removeFromLeft(68)); s.removeFromLeft(10);
        groupL.setBounds(s.removeFromLeft(38)); s.removeFromLeft(4); groupEdit.setBounds(s.removeFromLeft(84)); s.removeFromLeft(8);
        offsetL.setBounds(s.removeFromLeft(42)); s.removeFromLeft(4); offsetEdit.setBounds(s.removeFromLeft(44));
    }
    r.reduce(10, 8);
    const bool analyzerRole = proc.role() == maskcore::bus::Role::Analyzer;
    if (analyzerRole) { side = r.removeFromLeft(260); r.removeFromLeft(10); } else side = {};
    {
        auto sp = side.reduced(12, 10);
        calTitle.setBounds(sp.removeFromTop(16)); sp.removeFromTop(2);
        { auto row = sp.removeFromTop(24); monB.setBounds(row.removeFromLeft(row.getWidth() / 2)); hpB.setBounds(row); } sp.removeFromTop(6);
        levelBox.setBounds(sp.removeFromTop(24)); sp.removeFromTop(2);
        { auto kr = sp.removeFromTop(96).withSizeKeepingCentre(120, 96); calKnob.setBounds(kr); calHpKnob.setBounds(kr); }
        calHelp.setBounds(sp.removeFromTop(30)); sp.removeFromTop(4);
        { auto row = sp.removeFromTop(24); psyB.setBounds(row.removeFromLeft(row.getWidth() * 3 / 5)); lvlB.setBounds(row); } sp.removeFromTop(6);
        calibrateB.setBounds(sp.removeFromTop(24)); sp.removeFromTop(8);
        readTitle.setBounds(sp.removeFromTop(16)); sp.removeFromTop(4);
        readArea = sp.removeFromTop(juce::jmin(sp.getHeight(), 200));
        sessionTitle.setBounds(sp.removeFromTop(16)); sp.removeFromTop(2);
        if (sessionView()) {
            auto row = sp.removeFromTop(24); targetL.setBounds(row.removeFromLeft(50)); targetBox.setBounds(row); sp.removeFromTop(4);
            row = sp.removeFromTop(24); maskerL.setBounds(row.removeFromLeft(50)); maskerBox.setBounds(row); sp.removeFromTop(6);
        }
        sessionArea = sp;
    }
    unmaskPanel = r.removeFromBottom(juce::jlimit(170, 220, r.getHeight() / 4)); r.removeFromBottom(8);
    {
        auto u = unmaskPanel.reduced(10, 8);
        unmaskTitle.setBounds(u.removeFromTop(14).removeFromLeft(80));
        gainView.setBounds(u.removeFromRight(juce::jlimit(230, 420, u.getWidth() - 620))); u.removeFromRight(8);
        auto sel = u.removeFromRight(150);
        for (auto [l, c] : { std::pair { &applyL, &applyBox }, std::pair { &engineL, &engineBox }, std::pair { &listenL, &listenBox } }) {
            l->setBounds(sel.removeFromTop(14)); c->setBounds(sel.removeFromTop(24)); sel.removeFromTop(6);
        }
        u.removeFromRight(8);
        const int heroW = juce::jmin(u.getHeight() + 10, 104);
        layoutKnob(knobs[rp::kAmount], u.removeFromLeft(heroW));
        layoutKnob(knobs[rp::kSensitivity], u.removeFromLeft(heroW - 12));
        const int cw = u.getWidth() / 4, rh = u.getHeight() / 2;
        auto top = u.removeFromTop(rh), bot = u;
        for (auto& id : { rp::kAttack, rp::kMaxCut, rp::kFreqLo, rp::kMix }) layoutKnob(knobs[id], top.removeFromLeft(cw));
        for (auto& id : { rp::kRelease, rp::kMaxLift, rp::kFreqHi, rp::kOutput }) layoutKnob(knobs[id], bot.removeFromLeft(cw));
    }
    banner = r.removeFromTop(26); r.removeFromTop(6);
    undoLowerB.setBounds(banner.withTrimmedLeft(banner.getWidth() - 104).reduced(3, 3));
    trackInfo = r;   // Track role: info panel instead of the analyzer views
    const int gh = int(r.getHeight() * 0.58);
    graph.setBounds(r.removeFromTop(gh)); r.removeFromTop(8);
    if (sessionView()) {
        auto bot = r;
        conflicts.setBounds(bot.removeFromRight(int(bot.getWidth() * 0.52))); bot.removeFromRight(8);
        matrix.setBounds(bot.removeFromRight(juce::jmin(220, int(bot.getWidth() * 0.5)))); bot.removeFromRight(8);
        r = bot;
    }
    heat.setBounds(r);
}
