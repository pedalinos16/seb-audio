#include "HoursEditor.h"

using namespace peq::ui;
namespace {
juce::String hms(double s) { return juce::String(hours::formatHms(s)); }
juce::String dateOf(double ut) { return juce::Time(juce::int64(ut * 1000)).formatted("%Y-%m-%d"); }
juce::String timeOf(double ut) { return juce::Time(juce::int64(ut * 1000)).formatted("%H:%M"); }
double dayStart(double ut) { auto t = juce::Time(juce::int64(ut * 1000)); return juce::Time(t.getYear(), t.getMonth(), t.getDayOfMonth(), 0, 0).toMilliseconds() / 1000.0; }
double weekStart(double ut) { const auto t = juce::Time(juce::int64(ut * 1000)); const int dow = (t.getDayOfWeek() + 6) % 7; return dayStart(ut) - dow * 86400.0; }
enum Col { cDate = 1, cStart, cEnd, cDur, cTask, cWho, cNote };
}

HoursEditor::HoursEditor(HoursProcessor& p) : AudioProcessorEditor(p), proc(p), headerCtl(p.apvts, p.undo, p.uiState, "bypass", kSignature, false) {
    lnf.signature = kSignature;
    setLookAndFeel(&lnf);
    addAndMakeVisible(headerCtl);
    pauseB.setClickingTogglesState(true); pauseB.setColour(juce::TextButton::buttonOnColourId, colours::reduction);
    pauseB.onClick = [this] { proc.tracker.paused = pauseB.getToggleState(); };
    pauseB.setTooltip("Stop counting time until you click again (e.g. during a break or a call)");
    minusB.onClick = [this] { proc.tracker.addManual(proc.clock(), -300); proc.writeJournal(); };
    plusB.onClick = [this] { proc.tracker.addManual(proc.clock(), 300); proc.writeJournal(); };
    minusB.setTooltip("Correct the time: remove 5 minutes from the current task"); plusB.setTooltip("Add 5 minutes to the current task (e.g. work done away from the DAW)");
    for (int t = 0; t < hours::kNumTasks; ++t) {
        auto* b = taskB.add(new juce::TextButton(proc.taskNames[t]));
        b->setRadioGroupId(77); b->setClickingTogglesState(true);
        b->onClick = [this, t] { proc.tracker.task = t; };
        b->setTooltip("Click: work on this task from now on. Right-click: rename");
        b->addMouseListener(this, false);
        addAndMakeVisible(b);
    }
    std::initializer_list<juce::TextButton*> tb { taskB[0], taskB[1], taskB[2], taskB[3], taskB[4], taskB[5] };
    makeSegmented(tb, kSignature);
    bgB.setClickingTogglesState(true); bgB.setColour(juce::TextButton::buttonOnColourId, kSignature);
    bgB.setTooltip("Also count while another application is in front (otherwise only playback counts then)");
    bgB.onClick = [this] { proc.tracker.countInBackground = bgB.getToggleState(); };
    idleBox.addItemList({ "1 min", "2 min", "3 min", "5 min", "10 min", "20 min" }, 1);
    idleBox.onChange = [this] { const int m[] = { 1, 2, 3, 5, 10, 20 }; proc.tracker.idleThreshold = 60.0 * m[idleBox.getSelectedItemIndex()]; };
    idleBox.setTooltip("Stop counting after this long without mouse or keyboard input (playback always counts)");
    csvB.onClick = [this] { exportFile(".csv", csv()); };
    csvB.setTooltip("Save the complete log as a CSV file (semicolon-separated) for a spreadsheet or invoice");
    copyB.setTooltip("Copy a short text summary (project, total time, amount, time per task) to the clipboard");
    reportB.onClick = [this] { exportFile(".html", htmlReport()); };
    reportB.setTooltip("HTML report (open it in a browser and print to PDF)");
    copyB.onClick = [this] { juce::SystemClipboard::copyTextToClipboard(summary()); };
    for (auto* b : { &pauseB, &minusB, &plusB, &bgB, &csvB, &reportB, &copyB }) addAndMakeVisible(b);
    addAndMakeVisible(idleBox);
    for (auto [l, t] : { std::pair { &nameL, "PROJECT" }, std::pair { &whoL, "PERSON" }, std::pair { &rateL, "HOURLY RATE" }, std::pair { &budgetL, "BUDGET (HOURS)" },
                         std::pair { &tasksL, "TASK" }, std::pair { &logL, "LOG" } }) { styleCaption(*l, t, 10.5f); l->setJustificationType(juce::Justification::centredLeft); addAndMakeVisible(l); }
    idleL.setText("Idle after", juce::dontSendNotification); idleL.setFont(juce::FontOptions(11.5f)); idleL.setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
    idleL.setJustificationType(juce::Justification::centredRight); addAndMakeVisible(idleL);
    for (auto* e : { &nameE, &whoE, &rateE, &currencyE, &budgetE }) {
        e->setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff15181d)); e->setColour(juce::TextEditor::outlineColourId, juce::Colours::white.withAlpha(0.08f));
        e->setColour(juce::TextEditor::textColourId, colours::curve); e->setFont(juce::FontOptions(13.0f)); e->setIndents(8, 5);
        e->onReturnKey = [this] { applySettings(); }; e->onFocusLost = [this] { applySettings(); };
        addAndMakeVisible(e);
    }
    rateE.setInputRestrictions(10, "0123456789.,"); budgetE.setInputRestrictions(8, "0123456789.,"); currencyE.setInputRestrictions(4);
    nameE.setText(proc.projectName, false); whoE.setText(proc.tracker.who, false); currencyE.setText(proc.currency, false);
    rateE.setText(proc.rate > 0 ? juce::String(proc.rate, 2) : "", false); budgetE.setText(proc.budgetHours > 0 ? juce::String(proc.budgetHours, 1) : "", false);
    nameE.setTooltip("Project name, used in the display, the report and the export file names");
    whoE.setTooltip("Who is working now; stored with each new log entry");
    rateE.setTooltip("Hourly rate; when set, the time is also shown as an amount");
    currencyE.setTooltip("Currency shown after amounts (up to 4 characters)");
    budgetE.setTooltip("Planned hours for the project; a bar shows how much of the budget is used");
    rateE.setTextToShowWhenEmpty("0", colours::gridText); budgetE.setTextToShowWhenEmpty("none", colours::gridText);
    // log table
    auto& h = table.getHeader();
    for (auto [id, n, w] : { std::tuple { cDate, "Date", 90 }, std::tuple { cStart, "Start", 56 }, std::tuple { cEnd, "End", 56 }, std::tuple { cDur, "Duration", 80 },
                             std::tuple { cTask, "Task", 110 }, std::tuple { cWho, "Person", 120 }, std::tuple { cNote, "Note (double-click to edit)", 330 } })
        h.addColumn(n, id, w, 40, 800, juce::TableHeaderComponent::notSortable);
    h.setStretchToFitActive(true);
    table.setColour(juce::ListBox::backgroundColourId, juce::Colour(0xff121419)); table.setRowHeight(22);
    h.setColour(juce::TableHeaderComponent::backgroundColourId, juce::Colour(0xff1c2029)); h.setColour(juce::TableHeaderComponent::textColourId, colours::gridText.brighter(0.3f));
    h.setColour(juce::TableHeaderComponent::outlineColourId, juce::Colours::transparentBlack);
    table.setTooltip("Every counted stretch of time, newest first. Double-click a row to add or edit its note");
    addAndMakeVisible(table);
    setResizable(true, true); setResizeLimits(900, 600, 2000, 1400);
    setSize(int(p.uiState.getProperty("width", 1000)), int(p.uiState.getProperty("height", 660)));
    timerCallback(); startTimerHz(2);
}

HoursEditor::~HoursEditor() { for (auto* b : taskB) b->removeMouseListener(this); setLookAndFeel(nullptr); }

void HoursEditor::mouseDown(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu()) return;
    for (int t = 0; t < taskB.size(); ++t) if (e.eventComponent == taskB[t]) renameTask(t);
}

void HoursEditor::applySettings() {
    proc.projectName = nameE.getText().trim().isEmpty() ? juce::String("Untitled project") : nameE.getText().trim();
    proc.tracker.who = whoE.getText().trim().toStdString();
    proc.currency = currencyE.getText().trim();
    proc.rate = rateE.getText().replaceCharacter(',', '.').getDoubleValue();
    proc.budgetHours = budgetE.getText().replaceCharacter(',', '.').getDoubleValue();
    repaint();
}

void HoursEditor::timerCallback() {
    auto& t = proc.tracker;
    pauseB.setToggleState(t.paused, juce::dontSendNotification); pauseB.setButtonText(t.paused ? "RESUME" : "PAUSE");
    bgB.setToggleState(t.countInBackground, juce::dontSendNotification);
    const int m[] = { 1, 2, 3, 5, 10, 20 }; int idx = 2; for (int i = 0; i < 6; ++i) if (std::abs(t.idleThreshold - 60.0 * m[i]) < 1) idx = i;
    idleBox.setSelectedItemIndex(idx, juce::dontSendNotification);
    for (int i = 0; i < hours::kNumTasks; ++i) {
        taskB[i]->setToggleState(t.task == i, juce::dontSendNotification);
        taskB[i]->setButtonText(proc.taskNames[i].toUpperCase() + "\n" + hms(t.taskTotal(i)));
    }
    if (int(t.segments.size()) != lastRows) { lastRows = int(t.segments.size()); table.updateContent(); }
    else table.repaint();
    repaint(clockPanel); repaint(statsPanel);
}

void HoursEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Hours", kSignature);
    for (auto* r : { &clockPanel, &statsPanel, &setPanel, &taskPanel, &logPanel }) drawPanel(g, r->toFloat());
    drawStatusBar(g, status);
    auto& t = proc.tracker; const double now = proc.clock();
    // big clock
    auto c = clockArea.toFloat();
    g.setColour(colours::gridText.brighter(0.25f)); g.setFont(juce::FontOptions(10.5f, juce::Font::bold).withKerningFactor(0.12f));
    g.drawText(juce::String::fromUTF8("PROJECT TIME  ·  ") + proc.projectName.toUpperCase(), c.removeFromTop(16), juce::Justification::centredLeft);
    const auto big = c.removeFromTop(c.getHeight() * 0.55f);
    const juce::String clock = hms(t.total());
    g.setFont(juce::FontOptions(juce::jmin(84.0f, big.getHeight() * 0.9f), juce::Font::bold).withKerningFactor(0.02f));
    g.setColour(kSignature.withAlpha(0.25f)); g.drawText(clock, big.translated(0, 2), juce::Justification::centredLeft);
    g.setGradientFill(juce::ColourGradient(juce::Colours::white, 0, big.getY(), kSignature.brighter(0.2f), 0, big.getBottom(), false));
    g.drawText(clock, big, juce::Justification::centredLeft);
    g.setColour(colours::gridText.brighter(0.3f)); g.setFont(juce::FontOptions(14.0f));
    juce::String sub = juce::String(hours::formatDecimalHours(t.total()));
    if (proc.rate > 0) sub << juce::String::fromUTF8("   ·   ") << juce::String(t.total() / 3600.0 * proc.rate, 2) << " " << proc.currency;
    g.drawText(sub, c.removeFromTop(22), juce::Justification::centredLeft);
    // status LED + text
    auto st = c.removeFromTop(26).toFloat();
    juce::Colour lc; juce::String txt;
    switch (t.status()) {
        case hours::Status::Counting: lc = juce::Colour(0xff7ee081); txt = juce::String::fromUTF8("Counting  ·  ") + proc.taskNames[t.task]; break;
        case hours::Status::Playing: lc = juce::Colour(0xff7ee081); txt = juce::String::fromUTF8("Counting (playback)  ·  ") + proc.taskNames[t.task]; break;
        case hours::Status::Idle: lc = juce::Colour(0xffffc94d); txt = juce::String::fromUTF8("Idle – no input for ") + juce::String(int(t.idleThreshold / 60)) + " min"; break;
        case hours::Status::Background: lc = juce::Colour(0xffffc94d); txt = juce::String::fromUTF8("Not counting – another app is in front"); break;
        case hours::Status::Paused: lc = colours::reduction; txt = "Paused"; break;
        case hours::Status::OtherInstance: lc = colours::gridText; txt = "Another Hours instance in this project is counting"; break;
    }
    auto led = st.removeFromLeft(14).withSizeKeepingCentre(10, 10);
    g.setColour(lc.withAlpha(0.3f)); g.fillEllipse(led.expanded(4)); g.setColour(lc); g.fillEllipse(led);
    st.removeFromLeft(6); g.setColour(colours::curve.withAlpha(0.9f)); g.setFont(juce::FontOptions(13.0f, juce::Font::bold)); g.drawText(txt, st, juce::Justification::centredLeft);
    if (proc.recoveredSeconds > 1) {
        g.setColour(kSignature); g.setFont(juce::FontOptions(11.5f));
        g.drawText("Restored " + hms(proc.recoveredSeconds) + " counted after the last project save", c.removeFromTop(18), juce::Justification::centredLeft);
    }
    // stats
    auto s = statsArea.toFloat(); const double d0 = dayStart(now), w0 = weekStart(now);
    auto row = [&](const juce::String& k, const juce::String& v) {
        auto r = s.removeFromTop(24);
        g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(12.5f)); g.drawText(k, r, juce::Justification::centredLeft);
        g.setColour(colours::curve); g.setFont(juce::FontOptions(14.0f, juce::Font::bold)); g.drawText(v, r, juce::Justification::centredRight);
    };
    row("This session", hms(t.sessionSeconds()));
    row("Today, this project", hms(t.between(d0, d0 + 86400)));
    row("Today, all projects", hms(proc.allProjectsBetween(d0, d0 + 86400)));
    row("This week, all projects", hms(proc.allProjectsBetween(w0, w0 + 7 * 86400)));
    s.removeFromTop(8);
    if (proc.budgetHours > 0) {
        const double used = t.total() / 3600.0, frac = used / proc.budgetHours;
        g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(12.0f));
        g.drawText("Budget  " + juce::String(used, 1) + " / " + juce::String(proc.budgetHours, 1) + " h", s.removeFromTop(18), juce::Justification::centredLeft);
        auto bar = s.removeFromTop(12);
        g.setColour(juce::Colours::black.withAlpha(0.5f)); g.fillRoundedRectangle(bar, 4);
        const auto fc = frac > 1 ? colours::reduction : frac > 0.85 ? juce::Colour(0xffffc94d) : kSignature;
        g.setGradientFill(juce::ColourGradient(fc.brighter(0.3f), 0, bar.getY(), fc.darker(0.3f), 0, bar.getBottom(), false));
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * float(juce::jlimit(0.0, 1.0, frac))), 4);
        if (proc.rate > 0) { g.setColour(colours::gridText); g.drawText("Budget value " + juce::String(proc.budgetHours * proc.rate, 2) + " " + proc.currency, s.removeFromTop(18), juce::Justification::centredLeft); }
    }
}

void HoursEditor::resized() {
    proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr);
    auto r = getLocalBounds();
    header = r.removeFromTop(48);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    status = r.removeFromBottom(32);
    {
        auto sb = status.reduced(10, 4);
        idleL.setBounds(sb.removeFromLeft(64)); sb.removeFromLeft(4); idleBox.setBounds(sb.removeFromLeft(80)); sb.removeFromLeft(10);
        bgB.setBounds(sb.removeFromLeft(178));
        copyB.setBounds(sb.removeFromRight(130)); sb.removeFromRight(6); reportB.setBounds(sb.removeFromRight(130)); sb.removeFromRight(6); csvB.setBounds(sb.removeFromRight(110));
    }
    r.reduce(10, 8);
    auto top = r.removeFromTop(juce::jlimit(210, 260, r.getHeight() / 2 - 40)); r.removeFromTop(10);
    setPanel = top.removeFromRight(250); top.removeFromRight(10);
    statsPanel = top.removeFromRight(280); top.removeFromRight(10);
    clockPanel = top;
    {
        auto a = clockPanel.reduced(16, 12);
        auto btn = a.removeFromBottom(30);
        pauseB.setBounds(btn.removeFromLeft(110)); btn.removeFromLeft(10); minusB.setBounds(btn.removeFromLeft(80)); btn.removeFromLeft(6); plusB.setBounds(btn.removeFromLeft(80));
        a.removeFromBottom(6); clockArea = a;
    }
    statsArea = statsPanel.reduced(16, 14);
    {
        auto a = setPanel.reduced(14, 10);
        auto field = [&](juce::Label& l, juce::Component& e) { l.setBounds(a.removeFromTop(15)); e.setBounds(a.removeFromTop(26)); a.removeFromTop(6); };
        field(nameL, nameE); field(whoL, whoE);
        rateL.setBounds(a.removeFromTop(15)); { auto rr = a.removeFromTop(26); currencyE.setBounds(rr.removeFromRight(60)); rr.removeFromRight(6); rateE.setBounds(rr); } a.removeFromTop(6);
        field(budgetL, budgetE);
    }
    taskPanel = r.removeFromTop(74); r.removeFromTop(10);
    {
        auto a = taskPanel.reduced(14, 8);
        tasksL.setBounds(a.removeFromTop(14)); a.removeFromTop(2);
        const int w = a.getWidth() / hours::kNumTasks;
        for (int i = 0; i < hours::kNumTasks; ++i) taskB[i]->setBounds(i == hours::kNumTasks - 1 ? a : a.removeFromLeft(w));
    }
    logPanel = r;
    { auto a = logPanel.reduced(12, 8); logL.setBounds(a.removeFromTop(16)); a.removeFromTop(4); table.setBounds(a); }
}

// ---------------------------------------------------------------- log table (newest first)
const hours::Segment* HoursEditor::rowSeg(int row) const {
    const auto& v = proc.tracker.segments; const int i = int(v.size()) - 1 - row;
    return i >= 0 && i < int(v.size()) ? &v[size_t(i)] : nullptr;
}
int HoursEditor::getNumRows() { return int(proc.tracker.segments.size()); }
void HoursEditor::paintRowBackground(juce::Graphics& g, int row, int, int, bool selected) {
    g.fillAll(selected ? kSignature.withAlpha(0.15f) : (row % 2 ? juce::Colour(0xff15181d) : juce::Colour(0xff121419)));
}
void HoursEditor::paintCell(juce::Graphics& g, int row, int col, int w, int h, bool) {
    const auto* s = rowSeg(row); if (!s) return;
    juce::String t;
    switch (col) {
        case cDate: t = dateOf(s->start); break; case cStart: t = s->manual ? "" : timeOf(s->start); break; case cEnd: t = s->manual ? "" : timeOf(s->end); break;
        case cDur: t = hms(s->seconds); break; case cTask: t = proc.taskNames[juce::jlimit(0, hours::kNumTasks - 1, s->task)]; break;
        case cWho: t = juce::String(s->who); break; case cNote: t = juce::String(s->note); break; default: break;
    }
    g.setColour(s->manual && col == cDur ? kSignature : colours::curve.withAlpha(0.9f)); g.setFont(juce::FontOptions(12.5f));
    g.drawText(t, 6, 0, w - 8, h, col == cDur ? juce::Justification::centredRight : juce::Justification::centredLeft, true);
}
void HoursEditor::cellDoubleClicked(int row, int, const juce::MouseEvent&) {
    const int i = int(proc.tracker.segments.size()) - 1 - row; if (i >= 0) editNote(i);
}

void HoursEditor::editNote(int i) {
    auto* w = new juce::AlertWindow("Note", "Note for this entry", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor("n", juce::String(proc.tracker.segments[size_t(i)].note));
    w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey)); w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<HoursEditor> safe(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe, w, i](int r) {
        if (safe && r == 1 && i < int(safe->proc.tracker.segments.size())) { safe->proc.tracker.segments[size_t(i)].note = w->getTextEditorContents("n").toStdString(); safe->table.repaint(); }
    }), true);
}

void HoursEditor::renameTask(int t) {
    auto* w = new juce::AlertWindow("Rename task", "Name for this task", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor("n", proc.taskNames[t]);
    w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey)); w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<HoursEditor> safe(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe, w, t](int r) {
        if (safe && r == 1) { const auto n = w->getTextEditorContents("n").trim().replaceCharacter('|', '/'); if (n.isNotEmpty()) safe->proc.taskNames.set(t, n); }
    }), true);
}

// ---------------------------------------------------------------- export
juce::String HoursEditor::csv() const {
    juce::String o = "date;start;end;seconds;hours;task;person;note;manual\n";
    auto q = [](juce::String s) { return "\"" + s.replace("\"", "\"\"") + "\""; };
    for (auto& s : proc.tracker.segments)
        o << dateOf(s.start) << ";" << timeOf(s.start) << ";" << timeOf(s.end) << ";" << juce::String(s.seconds, 0) << ";" << juce::String(s.seconds / 3600.0, 3) << ";"
          << q(proc.taskNames[juce::jlimit(0, hours::kNumTasks - 1, s.task)]) << ";" << q(juce::String(s.who)) << ";" << q(juce::String(s.note)) << ";" << (s.manual ? "yes" : "") << "\n";
    return o;
}

juce::String HoursEditor::summary() const {
    auto& t = proc.tracker;
    juce::String o; o << proc.projectName << "\nTotal: " << hms(t.total()) << " (" << hours::formatDecimalHours(t.total()) << ")";
    if (proc.rate > 0) o << " = " << juce::String(t.total() / 3600.0 * proc.rate, 2) << " " << proc.currency;
    o << "\n";
    for (int i = 0; i < hours::kNumTasks; ++i) if (std::abs(t.taskTotal(i)) > 0.5) o << "  " << proc.taskNames[i] << ": " << hms(t.taskTotal(i)) << "\n";
    return o;
}

juce::String HoursEditor::htmlReport() const {
    auto& t = proc.tracker; auto e = [](juce::String s) { return s.replace("&", "&amp;").replace("<", "&lt;"); };
    juce::String o = "<!doctype html><meta charset=utf-8><title>" + e(proc.projectName) + juce::String::fromUTF8(" – time report</title>") +
                     "<style>body{font-family:-apple-system,Helvetica,Arial,sans-serif;max-width:900px;margin:30px auto;color:#1b1f27}"
                     "table{border-collapse:collapse;width:100%}td,th{border-bottom:1px solid #ddd;padding:4px 8px;text-align:left}th{background:#f3f5f8}"
                     ".r{text-align:right}</style><h1>" + e(proc.projectName) + "</h1><p>Report " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M") + "</p>";
    o << "<h2>Total " << hms(t.total()) << " (" << hours::formatDecimalHours(t.total()) << ")";
    if (proc.rate > 0) o << juce::String::fromUTF8(" · ") << juce::String(t.total() / 3600.0 * proc.rate, 2) << " " << e(proc.currency);
    o << "</h2><table><tr><th>Task</th><th class=r>Time</th><th class=r>Hours</th>" << (proc.rate > 0 ? "<th class=r>Amount</th>" : "") << "</tr>";
    for (int i = 0; i < hours::kNumTasks; ++i) {
        const double s = t.taskTotal(i); if (std::abs(s) < 0.5) continue;
        o << "<tr><td>" << e(proc.taskNames[i]) << "</td><td class=r>" << hms(s) << "</td><td class=r>" << juce::String(s / 3600.0, 2) << "</td>";
        if (proc.rate > 0) o << "<td class=r>" << juce::String(s / 3600.0 * proc.rate, 2) << " " << e(proc.currency) << "</td>";
        o << "</tr>";
    }
    o << "</table><h2>Log</h2><table><tr><th>Date</th><th>Start</th><th>End</th><th class=r>Duration</th><th>Task</th><th>Person</th><th>Note</th></tr>";
    for (auto& s : t.segments)
        o << "<tr><td>" << dateOf(s.start) << "</td><td>" << (s.manual ? "" : timeOf(s.start)) << "</td><td>" << (s.manual ? "" : timeOf(s.end)) << "</td><td class=r>" << hms(s.seconds)
          << "</td><td>" << e(proc.taskNames[juce::jlimit(0, hours::kNumTasks - 1, s.task)]) << "</td><td>" << e(juce::String(s.who)) << "</td><td>" << e(juce::String(s.note)) << "</td></tr>";
    o << "</table><p style='color:#888;font-size:12px'>Hours by Seb Audio</p>";
    return o;
}

void HoursEditor::exportFile(const juce::String& ext, const juce::String& content) {
    const auto name = juce::File::createLegalFileName(proc.projectName + " - hours" + ext);
    chooser = std::make_unique<juce::FileChooser>("Export", juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile(name), "*" + ext);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                         [content](const juce::FileChooser& fc) { if (auto f = fc.getResult(); f != juce::File()) f.replaceWithText(content); });
}
