#include "HoursProcessor.h"
#include "HoursEditor.h"
#include "Activity.h"
#include <map>

namespace {
// one counting instance per project per process (duplicated tracks would otherwise double-count)
std::map<juce::String, HoursProcessor*>& leaders() { static std::map<juce::String, HoursProcessor*> m; return m; }
}

static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { "bypass", 1 }, "Bypass", false));
    return l;
}

HoursProcessor::HoursProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undo, "PARAMS", layout()) {
    projectId = juce::Uuid().toString();
    tracker.who = juce::SystemStats::getFullUserName().isNotEmpty() ? juce::SystemStats::getFullUserName().toStdString() : juce::SystemStats::getLogonName().toStdString();
    uiState.setProperty("width", 1000, nullptr); uiState.setProperty("height", 640, nullptr);
    inputs = [this] {
        hours::Inputs in;
        in.foreground = juce::Process::isForegroundProcess();
        in.idleSeconds = hours::secondsSinceLastInput();
        in.playing = playing.load() && juce::Time::currentTimeMillis() - lastBlockMs.load() < 1500;
        return in;
    };
    registerInstance();
    startTimer(1000);
}

HoursProcessor::~HoursProcessor() {
    stopTimer();
    writeJournal();
    auto& m = leaders(); for (auto it = m.begin(); it != m.end();) it = it->second == this ? m.erase(it) : std::next(it);
}

bool HoursProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void HoursProcessor::notePlayhead() noexcept {   // the only work on the audio thread
    bool p = false;
    if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) p = pos->getIsPlaying() || pos->getIsRecording();
    playing.store(p, std::memory_order_relaxed);
    lastBlockMs.store(juce::Time::currentTimeMillis(), std::memory_order_relaxed);
}

void HoursProcessor::registerInstance() {
    auto& m = leaders(); for (auto it = m.begin(); it != m.end();) it = it->second == this ? m.erase(it) : std::next(it);
    if (m.find(projectId) == m.end()) m[projectId] = this;
}
bool HoursProcessor::isLeader() const { auto& m = leaders(); auto it = m.find(projectId); return it == m.end() || it->second == this; }

void HoursProcessor::timerCallback() {
    if (auto& m = leaders(); m.find(projectId) == m.end()) m[projectId] = this;   // previous counting instance was removed
    tracker.tick(clock(), inputs ? inputs() : hours::Inputs {}, isLeader());
    if (++ticks % 30 == 0 && isLeader()) writeJournal();
}

// ---------------------------------------------------------------- state
juce::ValueTree HoursProcessor::toTree() const {
    juce::ValueTree t("Hours");
    t.setProperty("id", projectId, nullptr); t.setProperty("name", projectName, nullptr); t.setProperty("currency", currency, nullptr);
    t.setProperty("rate", rate, nullptr); t.setProperty("budget", budgetHours, nullptr); t.setProperty("tasks", taskNames.joinIntoString("|"), nullptr);
    t.setProperty("idle", tracker.idleThreshold, nullptr); t.setProperty("bg", tracker.countInBackground, nullptr);
    t.setProperty("task", tracker.task, nullptr); t.setProperty("paused", tracker.paused, nullptr); t.setProperty("who", juce::String(tracker.who), nullptr);
    juce::ValueTree segs("Segments");
    for (auto& g : tracker.segments) {
        juce::ValueTree s("S");
        s.setProperty("s", g.start, nullptr); s.setProperty("e", g.end, nullptr); s.setProperty("t", g.task, nullptr); s.setProperty("sec", g.seconds, nullptr);
        if (g.manual) s.setProperty("m", true, nullptr);
        if (!g.who.empty()) s.setProperty("w", juce::String(g.who), nullptr);
        if (!g.note.empty()) s.setProperty("n", juce::String(g.note), nullptr);
        segs.appendChild(s, nullptr);
    }
    t.appendChild(segs, nullptr);
    return t;
}

static std::vector<hours::Segment> segmentsOf(const juce::ValueTree& t) {
    std::vector<hours::Segment> v;
    for (auto s : t.getChildWithName("Segments")) {
        hours::Segment g; g.start = s["s"]; g.end = s["e"]; g.task = s["t"]; g.seconds = s["sec"]; g.manual = bool(s.getProperty("m", false));
        g.who = s.getProperty("w", "").toString().toStdString(); g.note = s.getProperty("n", "").toString().toStdString(); v.push_back(g);
    }
    return v;
}

void HoursProcessor::fromTree(const juce::ValueTree& t) {
    projectId = t.getProperty("id", projectId).toString(); projectName = t.getProperty("name", projectName).toString();
    currency = t.getProperty("currency", currency).toString(); rate = t.getProperty("rate", rate); budgetHours = t.getProperty("budget", budgetHours);
    auto tn = juce::StringArray::fromTokens(t.getProperty("tasks", taskNames.joinIntoString("|")).toString(), "|", ""); if (tn.size() == hours::kNumTasks) taskNames = tn;
    tracker.idleThreshold = t.getProperty("idle", tracker.idleThreshold); tracker.countInBackground = t.getProperty("bg", tracker.countInBackground);
    tracker.task = juce::jlimit(0, hours::kNumTasks - 1, int(t.getProperty("task", 0))); tracker.paused = t.getProperty("paused", false);
    tracker.segments = segmentsOf(t);
    tracker.resetClock();
}

void HoursProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("HoursState"); root.setProperty("version", 1, nullptr);
    root.addChild(apvts.copyState(), -1, nullptr); root.addChild(uiState.createCopy(), -1, nullptr); root.addChild(toTree(), -1, nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
    writeJournal();
}

void HoursProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size); if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml); if (!root.hasType("HoursState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
    if (auto h = root.getChildWithName("Hours"); h.isValid()) fromTree(h);
    registerInstance();
    // recovery: the journal holds everything counted, including time after the last project save
    recoveredSeconds = 0;
    if (auto jx = juce::XmlDocument::parse(journalDir().getChildFile(projectId + ".xml"))) {
        const auto j = juce::ValueTree::fromXml(*jx); const auto js = segmentsOf(j); const auto& ss = tracker.segments;
        bool prefix = js.size() >= ss.size();
        for (size_t i = 0; prefix && i < ss.size(); ++i) prefix = std::abs(js[i].start - ss[i].start) < 1.0 && js[i].task == ss[i].task;
        double jt = 0; for (auto& g : js) jt += g.seconds;
        if (prefix && jt > tracker.total() + 1.0) { recoveredSeconds = jt - tracker.total(); tracker.segments = js; }
    }
}

// ---------------------------------------------------------------- journal
juce::File HoursProcessor::journalDir() {
    if (auto* env = std::getenv("HOURS_JOURNAL_DIR")) return juce::File(env);
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Seb Audio").getChildFile("Hours");
}

void HoursProcessor::writeJournal() const {
    if (tracker.segments.empty() || !isLeader()) return;   // a duplicate instance must not overwrite the journal
    const auto dir = journalDir(); dir.createDirectory();
    auto t = toTree(); t.setProperty("saved", nowUnix(), nullptr);
    if (auto xml = t.createXml()) xml->writeTo(dir.getChildFile(projectId + ".xml"));
}

double HoursProcessor::allProjectsBetween(double from, double to) const {
    double sum = 0;
    for (const auto& f : journalDir().findChildFiles(juce::File::findFiles, false, "*.xml")) {
        if (f.getFileNameWithoutExtension() == projectId) continue;   // this project: live values below
        if (auto x = juce::XmlDocument::parse(f)) for (auto& g : segmentsOf(juce::ValueTree::fromXml(*x))) if (g.end >= from && g.end < to) sum += g.seconds;
    }
    return sum + tracker.between(from, to);
}

juce::AudioProcessorEditor* HoursProcessor::createEditor() { return new HoursEditor(*this); }
#ifndef HOURS_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new HoursProcessor(); }
#endif
