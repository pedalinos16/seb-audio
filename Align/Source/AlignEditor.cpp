#include "AlignEditor.h"
#include "AlignFormat.h"
#include "ara/AlignARA.h"

using namespace peq::ui;
namespace ap = align::params;

static const juce::Colour kSignature { 0xffe86bd8 };   // Align signature colour (design 2)

// ------------------------------------------------------------------------------------------------ dub list
namespace align::ui {
DubList::DubList(AlignProcessor& p) : juce::ListBox("Dubs"), proc(p) {
    setModel(this); setRowHeight(34);
    setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::ListBox::outlineColourId, colours::grid);
    setOutlineThickness(1);
}
void DubList::refresh() { rows = proc.session.dubs(); updateContent(); repaint(); }
int DubList::getNumRows() { return int(rows.size()); }
void DubList::selectedRowsChanged(int r) { if (r >= 0 && r < int(rows.size())) proc.selectDub(rows[size_t(r)].id); }
void DubList::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool sel) {
    if (row < 0 || row >= int(rows.size())) return;
    const auto& d = rows[size_t(row)];
    if (sel || d.id == proc.selectedDub()) { g.setColour(signature.withAlpha(0.16f)); g.fillRoundedRectangle(1, 1, float(w - 2), float(h - 2), 4); }
    g.setColour(colours::curve); g.setFont(juce::FontOptions(12.5f));
    g.drawText(d.name, 8, 2, w - 16, 16, juce::Justification::centredLeft, true);
    using S = DubItem::State;
    juce::String st; juce::Colour c = colours::gridText;
    switch (d.state) {
        case S::Waiting: st = d.result ? "queued" : "not processed"; break;
        case S::Running: st = "aligning " + juce::String(fmt::percent(100.0 * d.progress)); c = signature; break;
        case S::Done: st = "aligned, mean shift " + juce::String(fmt::ms(d.result ? [&] {
                double s = 0; for (size_t i = 0; i < d.result->map.dubFrame.size(); ++i) s += std::fabs(d.result->map.dubFrame[i] - double(i));
                return s / double(std::max<size_t>(1, d.result->map.dubFrame.size())) * d.result->map.hopSec * 1000.0; }() : 0.0));
            c = juce::Colour(0xff8be37a); break;
        case S::Stale: st = "settings changed - press Process"; c = colours::reference; break;
        case S::Failed: st = "error: " + d.error; c = colours::reduction; break;
        case S::Cancelled: st = "cancelled"; break;
    }
    g.setColour(c); g.setFont(juce::FontOptions(10.5f));
    g.drawText(st, 8, 17, w - 16, 14, juce::Justification::centredLeft, true);
    if (d.state == S::Running) {
        g.setColour(colours::grid); g.fillRect(8, h - 3, w - 16, 2);
        g.setColour(signature); g.fillRect(8, h - 3, int(float(w - 16) * d.progress), 2);
    }
}
// ---- ARA region list ----
RegionList::RegionList(AlignProcessor& p) : juce::ListBox("Regions"), proc(p) {
    setModel(this); setRowHeight(34);
    setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::ListBox::outlineColourId, colours::grid);
    setOutlineThickness(1);
}
void RegionList::refresh() {
    auto* dc = proc.araController();
    noGuideTrack = dc == nullptr || dc->guideTrackNames().isEmpty();
    std::vector<Row> next;
    int i = 0;
    for (auto* r : proc.araRegions()) {
        const char* nm = r->getName();
        Row row { r, r->ctl, nm ? juce::String(juce::CharPointer_UTF8(nm)) : juce::String("Region " + juce::String(++i)),
                  r->mod()->role == align::ara::Role::Guide };
        if (auto res = r->result(); res && !res->plain && res->result) {
            const auto& m = res->result->map; double sum = 0, mx = 0;
            for (size_t q = 0; q < m.dubFrame.size(); ++q) { const double o = std::fabs(m.dubFrame[q] - double(q)) * m.hopSec * 1000.0; sum += o; mx = std::max(mx, o); }
            row.meanShiftMs = sum / double(std::max<size_t>(1, m.dubFrame.size())); row.maxShiftMs = mx;
        }
        next.push_back(row);
    }
    rows = std::move(next);
    updateContent(); repaint();
}
int RegionList::getNumRows() { return int(rows.size()); }
void RegionList::selectedRowsChanged(int r) { selected = (r >= 0 && r < int(rows.size())) ? rows[size_t(r)].ptr : nullptr; }
align::ara::Region* RegionList::selectedRegion() const {
    const auto live = proc.araRegions();   // only return regions that still exist
    for (auto* r : live) if (r == selected) return r;
    return live.empty() ? nullptr : live.front();
}
void RegionList::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool sel) {
    if (row < 0 || row >= int(rows.size())) return;
    const auto& r = rows[size_t(row)];
    if (sel) { g.setColour(signature.withAlpha(0.16f)); g.fillRoundedRectangle(1, 1, float(w - 2), float(h - 2), 4); }
    g.setColour(colours::curve); g.setFont(juce::FontOptions(12.5f));
    g.drawText(r.name, 8, 2, w - 16, 16, juce::Justification::centredLeft, true);
    using S = align::ara::Region::State;
    juce::String st; juce::Colour c = colours::gridText;
    if (r.guide) { st = "guide (plays unchanged)"; c = colours::reference; }
    else switch (r.ctl->state.load()) {
        case S::Idle: st = "waiting"; break;
        case S::NoGuide: st = noGuideTrack ? "no track is set to GUIDE yet - plays unchanged" : "no guide region overlaps - plays unchanged";
            c = colours::reference; break;
        case S::Queued: st = "queued"; break;
        case S::Running: st = "aligning " + juce::String(fmt::percent(100.0 * r.ctl->progress.load())); c = signature; break;
        case S::Done: st = r.meanShiftMs >= 0 ? "aligned - shift mean " + juce::String(fmt::ms(r.meanShiftMs)) + ", max " + juce::String(fmt::ms(r.maxShiftMs))
                                              : juce::String("aligned");
            c = juce::Colour(0xff8be37a); break;
        case S::Failed: { std::lock_guard<std::mutex> l(r.ctl->m); st = "error: " + r.ctl->error; } c = colours::reduction; break;
    }
    g.setColour(c); g.setFont(juce::FontOptions(10.5f));
    g.drawText(st, 8, 17, w - 16, 14, juce::Justification::centredLeft, true);
}
} // namespace align::ui

// ------------------------------------------------------------------------------------------------ editor
AlignEditor::LabeledKnob& AlignEditor::addKnob(const juce::String& id, const juce::String& name, juce::uint32 colour) {
    auto& lk = knobs[id];
    lk.knob = std::make_unique<align::ui::Knob>();
    lk.knob->setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(colour));
    addAndMakeVisible(*lk.knob);
    // shared knob behaviour: double-click = type a value, Alt+click = default, Shift+drag = fine, mouse wheel
    sAtt.push_back(peq::ui::attachKnob(proc.apvts, id, *lk.knob));
    lk.label = std::make_unique<juce::Label>();
    styleCaption(*lk.label, name, 11.0f);
    addAndMakeVisible(*lk.label);
    return lk;
}

AlignEditor::AlignEditor(AlignProcessor& p)
    : AudioProcessorEditor(p), proc(p), headerCtl(p.apvts, p.undo, p.uiState, ap::kBypass, kSignature, true), view(p), list(p), regionList(p) {
    lnf.signature = kSignature;
    setLookAndFeel(&lnf);
    view.signature = kSignature; list.signature = kSignature;
    addAndMakeVisible(headerCtl); addAndMakeVisible(view); addAndMakeVisible(list);
    for (auto [l, t] : { std::pair { &guideTitle, "GUIDE" }, std::pair { &dubsTitle, "DUBS" }, std::pair { &monitorL, "MONITOR" },
                         std::pair { &viewL, "SHOW DUB" }, std::pair { &exportL, "EXPORT FORMAT" },
                         std::pair { &pitchL, "PITCH ALIGNMENT" } }) { styleCaption(*l, t, 10.5f); addAndMakeVisible(l); }
    guideName.setFont(juce::FontOptions(12.5f)); guideName.setColour(juce::Label::textColourId, colours::reference);
    addAndMakeVisible(guideName);
    posL.setFont(juce::FontOptions(13.0f)); posL.setColour(juce::Label::textColourId, colours::curve); posL.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(posL);

    auto& flex = addKnob(ap::kFlex, "FLEXIBILITY", kSignature.getARGB());
    flex.knob->getProperties().set("hero", true); flex.knob->getProperties().set("minText", "loose"); flex.knob->getProperties().set("maxText", "tight");
    flex.knob->setTooltip("Flexibility: low = only large timing errors are corrected, high = the dub follows the guide tightly");
    addKnob(ap::kMaxShift, "MAX SHIFT", 0xffffb44d).knob->setTooltip("No point of the dub moves further than this");
    addKnob(ap::kTransient, "TRANSIENT PROTECT", 0xff7ee081).knob->setTooltip("Keeps consonant onsets sharp; the stretching goes into vowels and sustains");
    {   // playback volume: global setting -> status bar (horizontal)
        auto& v = addKnob(ap::kVolume, "VOLUME", 0xff8fb8ff);
        v.knob->setSliderStyle(juce::Slider::LinearHorizontal);
        v.knob->setTextBoxStyle(juce::Slider::TextBoxRight, false, 62, 18);
        v.knob->setColour(juce::Slider::trackColourId, juce::Colour(0xff8fb8ff));
    }
    addKnob(ap::kPitchAmount, "AMOUNT", 0xffd98cff).knob->setTooltip("How far the dub's pitch is moved towards the guide");
    addKnob(ap::kLevel, "LEVEL MATCH", 0xff8fb8ff).knob->setTooltip("Follow the guide's loudness contour (0 % = off)");
    makeSegmented({ &pitchB[0], &pitchB[1], &pitchB[2] }, kSignature);
    pitchB[0].setTooltip("No pitch alignment (timing only)");
    pitchB[1].setTooltip("Contour: the dub follows the guide's pitch including vibrato and inflections");
    pitchB[2].setTooltip("Notes: the dub's note pitch follows the guide, the dub keeps its own vibrato");
    for (int i = 0; i < 3; ++i) {
        pitchB[i].onClick = [this, i] {
            auto* prm = proc.apvts.getParameter(ap::kPitchMode); proc.undo.beginNewTransaction();
            prm->beginChangeGesture(); prm->setValueNotifyingHost(prm->convertTo0to1(float(i))); prm->endChangeGesture();
            view.repaint();
        };
        addAndMakeVisible(pitchB[i]);
    }

    loadGuideB.onClick = [this] { chooseGuide(); };
    addB.onClick = [this] { chooseDubs(); };
    removeB.onClick = [this] { if (proc.selectedDub() > 0) proc.session.removeDub(proc.selectedDub()); };
    processB.onClick = [this] { proc.processAll(); };
    cancelB.onClick = [this] { proc.session.cancel(); };
    exportB.onClick = [this] { exportSelected(false); };
    exportAllB.onClick = [this] { exportSelected(true); };
    processB.setColour(juce::TextButton::buttonColourId, kSignature.withAlpha(0.35f));
    processB.setTooltip("Align all new dubs and those whose settings changed (background, cancel any time)");
    for (auto* b : { &loadGuideB, &addB, &removeB, &processB, &cancelB, &exportB, &exportAllB, &fitB, &playB }) addAndMakeVisible(b);
    makeSegmented({ &beforeB, &afterB }, kSignature);
    beforeB.onClick = [this] { view.showAfter = false; proc.uiState.setProperty("showAfter", false, nullptr); updateControls(); view.repaint(); };
    afterB.onClick = [this] { view.showAfter = true; proc.uiState.setProperty("showAfter", true, nullptr); updateControls(); view.repaint(); };
    addAndMakeVisible(beforeB); addAndMakeVisible(afterB);
    view.showAfter = bool(proc.uiState.getProperty("showAfter", true));
    fitB.onClick = [this] { view.zoomToFit(); };
    playB.setClickingTogglesState(false);
    playB.onClick = [this] { if (proc.isPlaying()) proc.stop(); else proc.play(); };
    makeSegmented({ &monB[0], &monB[1], &monB[2], &monB[3] }, kSignature);
    for (int i = 0; i < 4; ++i) {
        monB[i].onClick = [this, i] {
            auto* prm = proc.apvts.getParameter(ap::kMonitor); proc.undo.beginNewTransaction();
            prm->beginChangeGesture(); prm->setValueNotifyingHost(prm->convertTo0to1(float(i))); prm->endChangeGesture();
        };
        addAndMakeVisible(monB[i]);
    }
    exportFormat.addItemList({ "24-bit PCM", "32-bit float" }, 1);
    exportFormat.setSelectedId(int(proc.uiState.getProperty("exportBits", 24)) == 32 ? 2 : 1, juce::dontSendNotification);
    exportFormat.onChange = [this] { proc.uiState.setProperty("exportBits", exportFormat.getSelectedId() == 2 ? 32 : 24, nullptr); };
    addAndMakeVisible(exportFormat);

    // ---- ARA mode controls ----
    regionList.signature = kSignature;
    for (auto [l, t] : { std::pair { &roleL, "THIS TRACK IS THE" }, std::pair { &guideTrackL, "ALIGN TO GUIDE TRACK" }, std::pair { &regionsL, "REGIONS ON THIS TRACK" } }) {
        styleCaption(*l, t, 10.5f); addChildComponent(l);
    }
    araHint.setFont(juce::FontOptions(11.5f)); araHint.setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
    araHint.setJustificationType(juce::Justification::topLeft);
    araHint.setText("Insert Align on the guide track (GUIDE) and on every dub track (DUB). Dub regions are aligned to the "
                    "guide regions they overlap and play back aligned; moving a region or changing a setting re-aligns it.",
                    juce::dontSendNotification);
    addChildComponent(araHint);
    makeSegmented({ &roleGuideB, &roleDubB }, kSignature);
    roleGuideB.onClick = [this] { if (xferLayout) proc.setTransferRole(1); else proc.setAraRole(1); updateControls(); };
    roleDubB.onClick = [this] { if (xferLayout) proc.setTransferRole(0); else proc.setAraRole(0); updateControls(); };
    recB.onClick = [this] { proc.clearRecording(); updateControls(); };
    recB.setTooltip("Forget what this track has recorded; it records again the next time the host plays");
    addChildComponent(recB);
    xExportB.onClick = [this] { exportTransfer(); };
    xExportB.makeFile = [this] { return proc.exportForDrag(); };
    xExportB.setTooltip("Click: save the aligned dub as a WAV file. Drag: drop it into the arrangement. It starts at the project start - "
                        "place it there, then the original region and this plug-in can go");
    addChildComponent(xExportB);
    guideTrackBox.onChange = [this] {
        const int id = guideTrackBox.getSelectedId();
        proc.setAraGuideTrack(id <= 1 ? juce::String() : guideTrackBox.getItemText(id - 1));
    };
    for (juce::Component* c : { (juce::Component*) &roleGuideB, (juce::Component*) &roleDubB, (juce::Component*) &guideTrackBox, (juce::Component*) &regionList })
        addChildComponent(c);

    // help texts (shown by the shared hover help)
    loadGuideB.setTooltip("Load the guide recording (WAV, AIFF, FLAC) that the dubs are aligned to. You can also drop a file on the window.");
    addB.setTooltip("Add one or more dub recordings (doubles, backing vocals, ADR) to align to the guide");
    removeB.setTooltip("Remove the selected dub from the list (files on disk stay untouched)");
    cancelB.setTooltip("Stop the background alignment; finished dubs are kept");
    exportB.setTooltip("Write the selected aligned dub as <dub>_aligned.wav into a folder you choose (guide length, format in the status bar)");
    exportAllB.setTooltip("Write every aligned dub as <dub>_aligned.wav into a folder you choose");
    exportFormat.setTooltip("Bit depth of exported files: 24-bit or 32-bit float");
    beforeB.setTooltip("Show the dub as recorded (before alignment) over the guide");
    afterB.setTooltip("Show the aligned dub over the guide");
    fitB.setTooltip("Zoom the display to the whole recording");
    playB.setTooltip("Play / stop from the playhead with the current monitor choice; click the display to move the playhead");
    monB[0].setTooltip("Hear only the guide");
    monB[1].setTooltip("Hear the selected dub as recorded (unaligned)");
    monB[2].setTooltip("Hear the selected dub after alignment");
    monB[3].setTooltip("Hear guide and aligned dub together to judge the timing");
    roleGuideB.setTooltip("This track is the guide: the other Align instances align their dubs to it");
    roleDubB.setTooltip("This track is a dub: its regions are aligned to the guide regions they overlap");
    guideTrackBox.setTooltip("Which guide track this dub follows (any guide track: every track set to GUIDE)");
    knobs[ap::kVolume].knob->setTooltip("Playback level of the monitor (does not change the exported files)");

    proc.onSessionChange = [this] { list.refresh(); updateControls(); view.repaint(); };
    list.refresh();
    addMouseListener(this, true);
    setResizable(true, true); setResizeLimits(1180, 640, 2600, 1600);
    setSize(juce::jlimit(1180, 2600, int(proc.uiState.getProperty("width", 1280))), juce::jlimit(640, 1600, int(proc.uiState.getProperty("height", 760))));
    updateControls();
    startTimerHz(15);
}

AlignEditor::~AlignEditor() { proc.onSessionChange = nullptr; removeMouseListener(this); setLookAndFeel(nullptr); }
void AlignEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

void AlignEditor::filesDropped(const juce::StringArray& files, int, int) {
    juce::StringArray errs;
    for (const auto& f : files) {
        const juce::File file(f);
        const auto e = proc.session.guide().audio ? proc.session.addDub(file) : proc.session.setGuide(file);
        if (e.isNotEmpty()) errs.add(e);
    }
    if (bool(proc.uiState.getProperty("autoProcess", true))) proc.processAll();
    if (!errs.isEmpty()) { status = errs.joinIntoString("; "); infoStatus = false; }
}

void AlignEditor::chooseGuide() {
    chooser = std::make_unique<juce::FileChooser>("Choose the guide", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& c) {
        if (c.getResult().existsAsFile()) { status = proc.session.setGuide(c.getResult()); infoStatus = status.isEmpty(); proc.processAll(); }
    });
}
void AlignEditor::chooseDubs() {
    chooser = std::make_unique<juce::FileChooser>("Choose one or more dubs", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
        [this](const juce::FileChooser& c) {
            juce::StringArray errs;
            for (const auto& f : c.getResults()) { const auto e = proc.session.addDub(f); if (e.isNotEmpty()) errs.add(e); }
            status = errs.joinIntoString("; "); infoStatus = errs.isEmpty();
            proc.processAll();
        });
}
void AlignEditor::exportSelected(bool all) {
    chooser = std::make_unique<juce::FileChooser>("Export aligned dubs to folder", juce::File());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this, all](const juce::FileChooser& c) {
        if (c.getResult() == juce::File()) return;
        juce::String err;
        const int n = proc.session.exportAligned(c.getResult(), int(proc.uiState.getProperty("exportBits", 24)), err, all ? -1 : proc.selectedDub());
        infoStatus = false;
        status = err.isNotEmpty() ? "export error: " + err : "exported " + juce::String(n) + " file" + (n == 1 ? "" : "s") + " to " + c.getResult().getFullPathName();
    });
}

void AlignEditor::updateControls() {
    const auto g = proc.session.guide();
    const auto dubs = proc.session.dubs();
    const bool busy = proc.session.isBusy();
    bool anyDone = false, selDone = false, anyTodo = false;
    for (const auto& d : dubs) {
        anyDone |= d.state == align::DubItem::State::Done;
        selDone |= d.state == align::DubItem::State::Done && d.id == proc.selectedDub();
        anyTodo |= d.state != align::DubItem::State::Done;
    }
    guideName.setText(g.audio ? g.name + (g.analysed ? "" : g.error.isNotEmpty() ? "  (error)" : "  (analysing " + juce::String(align::fmt::percent(100 * g.progress)) + ")")
                              : "no guide loaded", juce::dontSendNotification);
    processB.setEnabled(g.audio != nullptr && !dubs.empty() && anyTodo);
    cancelB.setEnabled(busy);
    removeB.setEnabled(!dubs.empty());
    exportB.setEnabled(selDone && !busy);
    exportAllB.setEnabled(anyDone && !busy);
    bool araAligned = false;
    if (araLayout) if (auto* r = regionList.selectedRegion()) if (auto res = r->result()) araAligned = !res->plain;
    afterB.setEnabled(araLayout ? araAligned : anyDone);
    beforeB.setToggleState(!view.showAfter, juce::dontSendNotification); afterB.setToggleState(view.showAfter, juce::dontSendNotification);
    const int mon = int(proc.apvts.getRawParameterValue(ap::kMonitor)->load());
    for (int i = 0; i < 4; ++i) monB[i].setToggleState(i == mon, juce::dontSendNotification);
    const bool haveAligned = anyDone;
    monB[2].setEnabled(haveAligned); monB[3].setEnabled(haveAligned);
    playB.setEnabled(g.audio != nullptr || !dubs.empty());
    playB.setButtonText(proc.isPlaying() ? "STOP" : "PLAY");
    const int pm = int(proc.apvts.getRawParameterValue(ap::kPitchMode)->load());
    for (int i = 0; i < 3; ++i) pitchB[i].setToggleState(i == pm, juce::dontSendNotification);
    // inactive in the current mode -> greyed out
    knobs[ap::kPitchAmount].knob->setEnabled(pm != 0);
    knobs[ap::kPitchAmount].label->setAlpha(pm != 0 ? 1.0f : 0.4f);
    // guide track (Transfer or ARA): the settings are those of each dub track -> greyed out here
    const bool guideWindow = (xferLayout && proc.transferRole() == 1) || (araLayout && proc.araRole() == 1);
    if (guideWindow != guideSettingsOff) { guideSettingsOff = guideWindow; repaint(knobPanel); }
    if (guideWindow) {
        for (auto& [id, lk] : knobs) if (id != ap::kVolume) { lk.knob->setEnabled(false); lk.label->setAlpha(0.4f); }
        for (auto& b : pitchB) b.setEnabled(false);
        pitchL.setAlpha(0.4f);
    } else {
        for (auto& [id, lk] : knobs)
            if (id != ap::kVolume && id != ap::kPitchAmount) { lk.knob->setEnabled(true); lk.label->setAlpha(1.0f); }
        for (auto& b : pitchB) b.setEnabled(true);
        pitchL.setAlpha(1.0f);
    }
    if (infoStatus && !araLayout) {
        int done = 0; for (const auto& d : dubs) done += d.state == align::DubItem::State::Done;
        status = (g.audio ? juce::String(align::fmt::hz(g.audio->rate)) + ", " + juce::String(align::fmt::clock(double(g.audio->frames()) / g.audio->rate)) : juce::String("no guide"))
               + "  -  " + juce::String(int(dubs.size())) + " dub" + (dubs.size() == 1 ? "" : "s") + ", " + juce::String(done) + " aligned"
               + (busy ? "  -  working" : "");
    }
}

void AlignEditor::setAraLayout(bool on) {
    araLayout = on;
    for (juce::Component* c : { (juce::Component*) &loadGuideB, (juce::Component*) &addB, (juce::Component*) &removeB, (juce::Component*) &processB,
                                (juce::Component*) &cancelB, (juce::Component*) &exportB, (juce::Component*) &exportAllB, (juce::Component*) &list,
                                (juce::Component*) &guideTitle, (juce::Component*) &guideName, (juce::Component*) &dubsTitle, (juce::Component*) &playB,
                                (juce::Component*) &posL, (juce::Component*) &monitorL, (juce::Component*) &exportFormat, (juce::Component*) &exportL,
                                (juce::Component*) &monB[0], (juce::Component*) &monB[1], (juce::Component*) &monB[2], (juce::Component*) &monB[3] })
        c->setVisible(!on);
    knobs[ap::kVolume].knob->setVisible(!on); knobs[ap::kVolume].label->setVisible(!on);
    for (juce::Component* c : { (juce::Component*) &roleL, (juce::Component*) &guideTrackL, (juce::Component*) &regionsL, (juce::Component*) &araHint,
                                (juce::Component*) &roleGuideB, (juce::Component*) &roleDubB, (juce::Component*) &guideTrackBox, (juce::Component*) &regionList })
        c->setVisible(on);
    if (on) {
        view.source = [this] {
            align::ui::ViewData v;
            v.emptyText = regionList.getNumRows() == 0
                ? "No region of this track found yet. Click a region of this track in the Logic arrange window (Align in the first slot)."
                : "Choose GUIDE or DUB for this track. Dub regions show their alignment here.";
            auto* r = regionList.selectedRegion();
            if (!r) return v;
            const double start = r->getStartInPlaybackTime();
            v.length = r->getDurationInPlaybackTime();
            v.position = proc.hostPositionSeconds() - start;
            if (auto res = r->result()) {
                v.hasDub = true; v.guidePeaks = res->guidePeaks; v.dubPeaks = res->dubPeaks; v.alignedPeaks = res->alignedPeaks;
                v.result = res->result; v.guideFeatures = res->guideFeatures; v.guidePitch = res->guidePitch;
                v.guideName = "guide (song time)"; v.dubName = "this region";
            }
            v.anchors = r->mod()->params.anchors; v.maxShiftMs = r->mod()->params.maxShiftMs;
            v.canEditAnchors = r->mod()->role == align::ara::Role::Dub && r->result() && !r->result()->plain;
            if (auto* dc = proc.araController()) v.changeCount = dc->changeCount.load() + int(v.anchors.size()) * 7919;
            return v;
        };
        view.onAnchorsChanged = [this](std::vector<align::Anchor> a) {
            if (auto* r = regionList.selectedRegion()) {
                r->mod()->params.anchors = std::move(a);
                if (auto* dc = proc.araController()) dc->updateNow();
                view.repaint();
            }
        };
        view.onSeek = nullptr;   // the host owns the transport
    }
    resized();
}

void AlignEditor::exportTransfer() {
    chooser = std::make_unique<juce::FileChooser>("Save the aligned dub",
        juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile(proc.exportName() + ".wav"), "*.wav");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this](const juce::FileChooser& c) {
        const auto f = c.getResult();
        if (f == juce::File()) return;
        const auto e = proc.exportAligned(f.withFileExtension("wav"));
        status = e.isEmpty() ? "saved " + f.withFileExtension("wav").getFullPathName() + " - place it at the project start" : e;
        infoStatus = false; repaint(statusBar);
    });
}

void AlignEditor::setTransferLayout(bool on) {
    xferLayout = on; lastXferRole = -1;
    for (juce::Component* c : { (juce::Component*) &loadGuideB, (juce::Component*) &addB, (juce::Component*) &removeB, (juce::Component*) &processB,
                                (juce::Component*) &cancelB, (juce::Component*) &exportB, (juce::Component*) &exportAllB, (juce::Component*) &list,
                                (juce::Component*) &guideTitle, (juce::Component*) &guideName, (juce::Component*) &dubsTitle, (juce::Component*) &playB,
                                (juce::Component*) &monitorL, (juce::Component*) &exportFormat, (juce::Component*) &exportL,
                                (juce::Component*) &monB[0], (juce::Component*) &monB[1], (juce::Component*) &monB[2], (juce::Component*) &monB[3] })
        c->setVisible(!on);
    knobs[ap::kVolume].knob->setVisible(!on); knobs[ap::kVolume].label->setVisible(!on);
    for (juce::Component* c : { (juce::Component*) &roleL, (juce::Component*) &araHint, (juce::Component*) &roleGuideB, (juce::Component*) &roleDubB,
                                (juce::Component*) &recB })
        c->setVisible(on);
    if (!on) for (juce::Component* c : { (juce::Component*) &xExportB, (juce::Component*) &guideTrackL, (juce::Component*) &guideTrackBox }) c->setVisible(false);
    if (on) {
        roleL.setText("THIS TRACK IS THE", juce::dontSendNotification);
        view.onSeek = nullptr;   // the host owns the transport
    }
    resized();
}

bool AlignEditor::pitchAmountActive() const { return knobs.at(ap::kPitchAmount).knob->isEnabled(); }

void AlignEditor::timerCallback() {
    if (proc.araMode() != araLayout) setAraLayout(proc.araMode());
    if (!araLayout && proc.transferMode() != xferLayout) setTransferLayout(proc.transferMode());
    if (xferLayout) {
        const int role = proc.transferRole();
        roleGuideB.setToggleState(role == 1, juce::dontSendNotification);
        roleDubB.setToggleState(role == 0, juce::dontSendNotification);
        if (role != lastXferRole) {
            lastXferRole = role;
            for (juce::Component* c : { (juce::Component*) &xExportB, (juce::Component*) &guideTrackL, (juce::Component*) &guideTrackBox }) c->setVisible(role == 0);
            guideTrackL.setAlpha(1.0f); guideTrackBox.setEnabled(true);
            resized();
        }
        recB.setEnabled(proc.captureSeconds() > 0.0);
        xExportB.setEnabled(proc.shownResult() != nullptr);
        if (role == 0) {   // which guide track (several guides in one project)
            const auto names = AlignProcessor::transferGuideNames();
            if (names != lastXferGuides) {
                lastXferGuides = names;
                guideTrackBox.clear(juce::dontSendNotification);
                guideTrackBox.addItem("any guide track", 1);
                for (int i = 0; i < names.size(); ++i) guideTrackBox.addItem(names[i], i + 2);
            }
            const auto cur = proc.araGuideTrack();
            const int idx = cur.isEmpty() ? 1 : names.indexOf(cur) + 2;
            guideTrackBox.setSelectedId(idx >= 1 ? idx : 1, juce::dontSendNotification);
        }
        const auto dubs = proc.session.dubs();
        juce::String st = proc.transferStatus();
        if (role == 0 && !dubs.empty()) {
            const auto& d = dubs.front();
            if (d.state == align::DubItem::State::Done) st = juce::String("aligned - the dub plays aligned");
            else if (d.state == align::DubItem::State::Failed) st = "error: " + d.error;
            else if (d.state == align::DubItem::State::Running || d.state == align::DubItem::State::Waiting)
                st = "aligning " + juce::String(align::fmt::percent(100 * d.progress)) + " ... (the previous alignment keeps playing)";
            double off = 0;
            if (d.state == align::DubItem::State::Done && proc.constantOffset(off))
                st += "\n\nThe dub was shifted evenly by " + juce::String(juce::roundToInt(std::fabs(off))) + " ms (" + (off > 0 ? "late" : "early")
                    + "). If a plug-in with latency sits before Align on the guide or this track, move Align to the first insert slot.";
        }
        if (proc.varispeedDetected())
            st = "Varispeed: what plays at another speed is not recorded - play at normal speed.\n\n" + st;
        if (role == 1) {   // guide: overview of the dub tracks
            const auto lines = proc.transferOverview();
            st += (st.isEmpty() ? "" : "\n\n") + (lines.isEmpty() ? juce::String("No dub tracks yet: insert Align on the dub tracks.")
                                                                      : "Dub tracks:\n" + lines.joinIntoString("\n"));
        }
        araHint.setText(juce::String(role == 1 ? "Guide track: play the song - Align records it automatically. "
                                               : "Dub track: play the song; after you stop, this track aligns itself to the guide. ")
                        + "Edits are picked up the next time you play that passage."
                        + "\nRecorded: " + juce::String(proc.captureSeconds(), 1) + " s (first 10 minutes; hatched = not played yet)"
                        + "\n\n" + st, juce::dontSendNotification);
    }
    if (araLayout) {
        auto* dc = proc.araController();
        const int ch = dc ? dc->changeCount.load() : 0;
        regionList.refresh();
        if (ch != lastAraChange) { lastAraChange = ch; view.repaint(); }
        const int role = proc.araRole();
        roleGuideB.setToggleState(role == 1, juce::dontSendNotification); roleDubB.setToggleState(role == 0, juce::dontSendNotification);
        const auto names = dc ? dc->guideTrackNames() : juce::StringArray();
        if (names != lastGuideNames) {
            lastGuideNames = names;
            guideTrackBox.clear(juce::dontSendNotification);
            guideTrackBox.addItem("any guide track", 1);
            for (int i = 0; i < names.size(); ++i) guideTrackBox.addItem(names[i], i + 2);
        }
        const auto cur = proc.araGuideTrack();
        const int idx = cur.isEmpty() ? 1 : names.indexOf(cur) + 2;
        guideTrackBox.setSelectedId(idx >= 1 ? idx : 1, juce::dontSendNotification);
        guideTrackBox.setEnabled(role != 1);   // a guide track does not choose a guide
        // status bar: what the host handed over (diagnostics)
        int docRegions = 0; if (dc) docRegions = int(dc->allRegions().size());
        const int problem = (dc && juce::Time::getMillisecondCounter() - dc->lastProblemMs.load() < 3000) ? dc->lastProblem.load() : 0;
        status = "ARA: " + juce::String(int(proc.araRegions().size())) + " region(s) on this track, " + juce::String(docRegions)
               + " in the project"
               + (problem == 1 ? "  -  sample rate of the file differs from the project" : problem == 2 ? "  -  region not prepared (stop / start playback)"
                  : problem == 3 ? "  -  audio not readable yet" : "")
               + "  -  build " __DATE__ " " __TIME__;
        infoStatus = true;
        guideTrackL.setAlpha(role != 1 ? 1.0f : 0.4f);
    }
    posL.setText(juce::String(align::fmt::clock(proc.position())) + " / " + juce::String(align::fmt::clock(proc.length())), juce::dontSendNotification);
    if (proc.session.changeCount.load() != lastChange) { lastChange = proc.session.changeCount.load(); list.refresh(); }
    updateControls();
    repaint(statusBar);
}

void AlignEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Align", kSignature);
    drawPanel(g, leftPanel.toFloat()); drawPanel(g, knobPanel.toFloat());
    if (guideSettingsOff) {
        g.setColour(colours::gridText); g.setFont(juce::FontOptions(11.0f));
        g.drawText("Guide track: these settings are made on each dub track", knobPanel.reduced(14, 4).removeFromBottom(16),
                   juce::Justification::centredRight);
    }
    juce::DropShadow(juce::Colours::black.withAlpha(0.5f), 12, { 0, 3 }).drawForRectangle(g, view.getBounds());
    drawStatusBar(g, statusBar);
    g.setColour(infoStatus ? colours::gridText.brighter(0.2f) : colours::reference); g.setFont(juce::FontOptions(11.5f));
    g.drawText(status, statusBar.reduced(12, 0).withTrimmedRight(520), juce::Justification::centredLeft, true);
}

void AlignEditor::resized() {
    proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr);
    auto r = getLocalBounds();
    header = r.removeFromTop(48);
    { auto h = header.reduced(12, 9); headerCtl.setBounds(h.removeFromRight(headerCtl.preferredWidth())); }
    statusBar = r.removeFromBottom(32);
    {
        auto s = statusBar.reduced(10, 4); exportFormat.setBounds(s.removeFromRight(120)); exportL.setBounds(s.removeFromRight(110));
        s.removeFromRight(16);
        knobs[ap::kVolume].knob->setBounds(s.removeFromRight(190)); knobs[ap::kVolume].label->setBounds(s.removeFromRight(64));
    }
    r.reduce(10, 8);
    leftPanel = r.removeFromLeft(250); r.removeFromLeft(10);
    if (xferLayout) {
        auto lp = leftPanel.reduced(10, 10);
        roleL.setBounds(lp.removeFromTop(14)); lp.removeFromTop(2);
        { auto row = lp.removeFromTop(28); roleGuideB.setBounds(row.removeFromLeft(row.getWidth() / 2)); roleDubB.setBounds(row); }
        lp.removeFromTop(12);
        if (proc.transferRole() == 0) {
            guideTrackL.setBounds(lp.removeFromTop(14)); lp.removeFromTop(2); guideTrackBox.setBounds(lp.removeFromTop(26)); lp.removeFromTop(12);
        }
        recB.setBounds(lp.removeFromTop(30)); lp.removeFromTop(8);
        if (proc.transferRole() == 0) { xExportB.setBounds(lp.removeFromTop(30)); lp.removeFromTop(12); } else lp.removeFromTop(4);
        araHint.setBounds(lp);
    } else if (araLayout) {
        auto lp = leftPanel.reduced(10, 10);
        roleL.setBounds(lp.removeFromTop(14)); lp.removeFromTop(2);
        { auto row = lp.removeFromTop(28); roleGuideB.setBounds(row.removeFromLeft(row.getWidth() / 2)); roleDubB.setBounds(row); }
        lp.removeFromTop(12);
        guideTrackL.setBounds(lp.removeFromTop(14)); lp.removeFromTop(2); guideTrackBox.setBounds(lp.removeFromTop(26));
        lp.removeFromTop(12);
        regionsL.setBounds(lp.removeFromTop(14)); lp.removeFromTop(2);
        araHint.setBounds(lp.removeFromBottom(110));
        regionList.setBounds(lp);
    } else {
        auto lp = leftPanel.reduced(10, 10);
        guideTitle.setBounds(lp.removeFromTop(14)); guideName.setBounds(lp.removeFromTop(22));
        loadGuideB.setBounds(lp.removeFromTop(26)); lp.removeFromTop(14);
        dubsTitle.setBounds(lp.removeFromTop(14)); lp.removeFromTop(2);
        auto btm = lp.removeFromBottom(26);
        exportB.setBounds(btm.removeFromLeft(btm.getWidth() / 2 - 3)); btm.removeFromLeft(6); exportAllB.setBounds(btm);
        lp.removeFromBottom(6);
        btm = lp.removeFromBottom(30);
        processB.setBounds(btm.removeFromLeft(btm.getWidth() * 3 / 5 - 3)); btm.removeFromLeft(6); cancelB.setBounds(btm);
        lp.removeFromBottom(10);
        btm = lp.removeFromBottom(26);
        addB.setBounds(btm.removeFromLeft(btm.getWidth() / 2 - 3)); btm.removeFromLeft(6); removeB.setBounds(btm);
        lp.removeFromBottom(6);
        list.setBounds(lp);
    }
    knobPanel = r.removeFromBottom(juce::jlimit(140, 176, r.getHeight() / 3)); r.removeFromBottom(10);
    {
        auto k = knobPanel.reduced(12, 8);
        auto layoutKnob = [](LabeledKnob& lk, juce::Rectangle<int> c) { lk.label->setBounds(c.removeFromTop(15)); lk.knob->setBounds(c); };
        const int heroW = juce::jmin(k.getHeight() + 30, 170);
        layoutKnob(knobs[ap::kFlex], k.removeFromLeft(heroW));
        k.removeFromLeft(6);
        for (auto id : { ap::kMaxShift, ap::kTransient }) { auto c = k.removeFromLeft(104); layoutKnob(knobs[id], c.withSizeKeepingCentre(104, juce::jmin(c.getHeight(), 120))); }
        k.removeFromLeft(10);
        {   // pitch: selector (one mode at a time) + amount
            auto pc = k.removeFromLeft(220);
            pitchL.setBounds(pc.removeFromTop(15));
            auto row = pc.removeFromTop(26); const int bw = row.getWidth() / 3;
            pitchB[0].setBounds(row.removeFromLeft(bw - 10)); pitchB[1].setBounds(row.removeFromLeft(bw + 4)); pitchB[2].setBounds(row);
            pc.removeFromTop(2);
            auto kn = pc.withSizeKeepingCentre(96, pc.getHeight());
            knobs[ap::kPitchAmount].label->setBounds(kn.removeFromTop(13)); knobs[ap::kPitchAmount].knob->setBounds(kn);
        }
        k.removeFromLeft(8);
        { auto c = k.removeFromLeft(100); layoutKnob(knobs[ap::kLevel], c.withSizeKeepingCentre(100, juce::jmin(c.getHeight(), 120))); }
        k.removeFromLeft(10);
        auto right = k;
        auto col = right.withSizeKeepingCentre(right.getWidth(), 112);
        monitorL.setBounds(col.removeFromTop(14)); col.removeFromTop(4);
        auto row = col.removeFromTop(28); const int rw = row.getWidth();
        monB[0].setBounds(row.removeFromLeft(rw * 18 / 100)); monB[1].setBounds(row.removeFromLeft(rw * 14 / 100));
        monB[2].setBounds(row.removeFromLeft(rw * 24 / 100)); monB[3].setBounds(row);
        col.removeFromTop(14);
        auto tr = col.removeFromTop(30);
        if (xferLayout) posL.setBounds(right.withSizeKeepingCentre(right.getWidth(), 30));   // the host plays: only the position
        else { playB.setBounds(tr.removeFromLeft(90)); tr.removeFromLeft(10); posL.setBounds(tr); }
    }
    {
        auto top = r.removeFromTop(28);
        viewL.setBounds(top.removeFromLeft(74)); beforeB.setBounds(top.removeFromLeft(70).reduced(0, 2)); afterB.setBounds(top.removeFromLeft(70).reduced(0, 2));
        fitB.setBounds(top.removeFromRight(56).reduced(0, 2));
        r.removeFromTop(6);
    }
    view.setBounds(r);
}
