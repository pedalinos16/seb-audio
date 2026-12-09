#include "AssistPanel.h"
#include "PeqLookAndFeel.h"
#include "../PluginProcessor.h"

namespace peq::ui {
namespace {
const juce::Colour kGhost { 0xffe8e2a0 };   // same colour as the ghost bands in the graph

BandParams toBand(const assist::Suggestion& s) {
    BandParams p;
    p.type = BandType(int(s.kind)); p.freq = s.freq; p.gainDb = s.gainDb; p.q = s.q; p.slopeDbPerOct = s.slopeDbPerOct;
    return p;
}
juce::String valuesText(const assist::Suggestion& s) {
    juce::String t = params::kTypeNames[int(s.kind)] + "  " + params::freqToText(s.freq);
    if (s.kind != assist::SuggestionKind::LowCut) t << "  " << params::gainToText(s.gainDb);
    if (s.kind == assist::SuggestionKind::Bell) t << "  Q " << params::qToText(s.q);
    if (s.kind == assist::SuggestionKind::LowCut) t << "  " << juce::String(s.slopeDbPerOct) << " dB/oct";
    return t;
}
} // namespace

// ---------------------------------------------------------------- row
SuggestionRow::SuggestionRow() {
    add.setTooltip("Add this proposal as a new band (it then behaves like any other band)");
    add.onClick = [this] { if (onAdd) onAdd(); };
    addAndMakeVisible(add);
}

void SuggestionRow::set(int n, const assist::Suggestion& sg, int appliedB) {
    number = n; s = sg; applied = appliedB;
    add.setButtonText(applied >= 0 ? "BAND " + juce::String(applied + 1) : juce::String("ADD"));
    add.setEnabled(applied < 0);
    setTooltip(juce::String(s.title) + ": " + juce::String(s.reason));
    repaint();
}

int SuggestionRow::preferredHeight(int) const { return 22 + 15 + 14 * reasonLines + 6; }

void SuggestionRow::resized() { add.setBounds(getWidth() - 62, 2, 62, 20); }

void SuggestionRow::paint(juce::Graphics& g) {
    const bool done = applied >= 0;
    auto r = getLocalBounds();
    if (isMouseOver(true)) { g.setColour(juce::Colours::white.withAlpha(0.04f)); g.fillRoundedRectangle(r.toFloat(), 5.0f); }
    auto top = r.removeFromTop(22).withTrimmedRight(68);
    auto chip = top.removeFromLeft(20).withSizeKeepingCentre(18, 18).toFloat();
    g.setColour(kGhost.withAlpha(done ? 0.3f : 0.9f)); g.drawEllipse(chip.reduced(0.7f), 1.3f);
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold)); g.drawText(juce::String(number), chip, juce::Justification::centred);
    top.removeFromLeft(6);
    g.setColour(colours::curve.withAlpha(done ? 0.45f : 1.0f)); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawText(juce::String(s.title), top, juce::Justification::centredLeft, true);
    auto body = r.withTrimmedLeft(26);
    g.setColour(colours::curve.withAlpha(done ? 0.4f : 0.85f)); g.setFont(juce::FontOptions(11.5f));
    g.drawText(valuesText(s), body.removeFromTop(15), juce::Justification::centredLeft, true);
    if (reasonLines > 0) {
        g.setColour(colours::gridText.brighter(done ? -0.1f : 0.15f)); g.setFont(juce::FontOptions(11.0f));
        g.drawFittedText(s.reason, body.removeFromTop(14 * reasonLines), juce::Justification::topLeft, reasonLines, 1.0f);
    }
}

// ---------------------------------------------------------------- panel
AssistPanel::AssistPanel(PeqProcessor& p, EqCurveView& c) : proc(p), curve(c) {
    for (int t = 0; t < int(assist::SourceType::Count); ++t) source.addItem(assist::sourceName(assist::SourceType(t)), t + 1);
    source.setSelectedId(int(proc.uiState.getProperty("assistSource", 0)) + 1, juce::dontSendNotification);
    auto tip = [this] {   // the question, and what the current choice does
        source.setTooltip("What is on this track? " + juce::String(assist::sourceHint(assist::SourceType(source.getSelectedId() - 1))));
    };
    tip();
    source.onChange = [this, tip] { proc.uiState.setProperty("assistSource", source.getSelectedId() - 1, nullptr); tip(); reanalyse(); };
    learnB.setTooltip("Start playback, then click LEARN: Equal listens to about 12 s of the input (before the EQ; silence is "
                      "skipped) and proposes a starting EQ. Click again to stop early");
    learnB.onClick = [this] { if (learning) stopLearning(learner.ready()); else startLearning(); };
    addAll.setTooltip("Add all remaining proposals as bands (one undo step)");
    addAll.onClick = [this] {
        proc.undo.beginNewTransaction();
        for (size_t i = 0; i < suggestions.size(); ++i) if (appliedBand[i] < 0) addSuggestion(int(i));
    };
    clearB.setTooltip("Forget the proposals (bands already added stay)");
    clearB.onClick = [this] { suggestions.clear(); appliedBand.clear(); learner.reset(); status.clear(); refreshRows(); };
    for (auto* b : { &learnB, &addAll, &clearB }) b->setColour(juce::TextButton::buttonOnColourId, kGhost.withAlpha(0.45f));
    learnB.setClickingTogglesState(false);
    for (auto* comp : { (juce::Component*) &source, (juce::Component*) &learnB, (juce::Component*) &addAll, (juce::Component*) &clearB,
                        (juce::Component*) &list })
        addAndMakeVisible(comp);
    pullBuf.resize(8192);
    learner.prepare(proc.currentRate.load());
    refreshRows();
}

AssistPanel::~AssistPanel() { proc.assistActive = false; curve.setGhosts({}); }

void AssistPanel::visibilityChanged() {
    if (!isVisible()) { if (learning) stopLearning(false); curve.setGhosts({}); }
    else updateGhosts();
}

void AssistPanel::startLearning() {
    float dummy[1024]; while (proc.assistFifo.pull(dummy, 1024) > 0) {}   // drop stale samples
    learner.prepare(proc.currentRate.load());
    suggestions.clear(); appliedBand.clear(); refreshRows();
    learning = true; proc.assistActive = true;
    learnB.setButtonText("STOP"); learnB.setToggleState(true, juce::dontSendNotification);
    startTimerHz(20);
}

void AssistPanel::stopLearning(bool analyseResult) {
    learning = false; proc.assistActive = false; stopTimer();
    learnB.setButtonText("LEARN"); learnB.setToggleState(false, juce::dontSendNotification);
    if (analyseResult) reanalyse();
    else { status = "Stopped: not enough audio yet (play the track while learning)"; learner.reset(); refreshRows(); }
}

void AssistPanel::learnFromForTest(const float* x, int n, double rate) {
    learner.prepare(rate); learner.push(x, n); reanalyse();
}

void AssistPanel::timerCallback() {
    if (!learning) return;
    int got;
    while ((got = proc.assistFifo.pull(pullBuf.data(), int(pullBuf.size()))) > 0) learner.push(pullBuf.data(), got);
    status = learner.activeSeconds() < 0.05 ? juce::String("Waiting for audio: start playback")
                                            : "Listening " + juce::String(int(learner.progress() * 100.0f)) + " %";
    if (learner.progress() >= 1.0f) stopLearning(true);
    repaint(statusArea());
}

void AssistPanel::reanalyse() {
    if (learner.activeSeconds() <= 0.0) { refreshRows(); return; }
    suggestions = learner.analyse(assist::SourceType(source.getSelectedId() - 1));
    appliedBand.assign(suggestions.size(), -1);
    status = suggestions.empty() ? juce::String("Nothing stands out: the balance looks fine for this source")
                                 : juce::String(int(suggestions.size())) + (suggestions.size() == 1 ? " proposal" : " proposals");
    refreshRows();
}

void AssistPanel::addSuggestion(int i) {
    if (i < 0 || i >= int(suggestions.size()) || appliedBand[size_t(i)] >= 0) return;
    const int b = curve.addBand(toBand(suggestions[size_t(i)]));
    if (b < 0) { status = "All 24 bands are in use"; repaint(); return; }
    appliedBand[size_t(i)] = b;
    refreshRows();
}

void AssistPanel::refreshRows() {
    rows.clear();
    for (size_t i = 0; i < suggestions.size(); ++i) {
        auto* r = rows.add(new SuggestionRow());
        r->set(int(i) + 1, suggestions[i], appliedBand[i]);
        r->onHover = [this](int n) { curve.setGhostHighlight(n); };
        r->onAdd = [this, i] { proc.undo.beginNewTransaction(); addSuggestion(int(i)); };
        list.addRow(*r);
    }
    const bool any = std::any_of(appliedBand.begin(), appliedBand.end(), [](int b) { return b < 0; });
    addAll.setEnabled(any); clearB.setEnabled(!suggestions.empty());
    updateGhosts();
    resized(); repaint();
}

void AssistPanel::updateGhosts() {
    std::vector<EqCurveView::Ghost> g;
    if (isVisible())
        for (size_t i = 0; i < suggestions.size(); ++i) if (appliedBand[i] < 0) g.push_back({ toBand(suggestions[i]), int(i) + 1 });
    curve.setGhosts(std::move(g));
}

juce::Rectangle<int> AssistPanel::statusArea() const { return { 104, 64, getWidth() - 114, 26 }; }

void AssistPanel::resized() {
    auto r = getLocalBounds().reduced(10, 8);
    r.removeFromTop(24);                                   // title
    source.setBounds(r.removeFromTop(26)); r.removeFromTop(6);
    learnB.setBounds(r.removeFromTop(26).removeFromLeft(88)); r.removeFromTop(6);
    if (!suggestions.empty() && learner.lastMismatchDb() > assist::Learner::kMismatchWarnDb) r.removeFromTop(34);   // warning text
    footArea = r.removeFromBottom(58);
    { auto f = footArea.removeFromTop(26); addAll.setBounds(f.removeFromLeft(90)); f.removeFromLeft(6); clearB.setBounds(f.removeFromLeft(70)); }
    listArea = r;
    list.setBounds(r);   // scrolls when the proposals do not fit (AssistList.h)
    list.layout(rows, [w = r.getWidth()](const SuggestionRow& row) { return row.preferredHeight(w); });
}

void AssistPanel::paint(juce::Graphics& g) {
    drawPanel(g, getLocalBounds().toFloat().reduced(0.5f), 8.0f);
    auto r = getLocalBounds().reduced(10, 8);
    g.setColour(kGhost); g.setFont(juce::FontOptions(11.5f, juce::Font::bold).withKerningFactor(0.14f));
    g.drawText("MIXING ASSIST", r.removeFromTop(20), juce::Justification::centredLeft);
    // status / progress next to LEARN
    const auto sa = statusArea();
    if (learning) {
        const auto bar = sa.toFloat().withSizeKeepingCentre(float(sa.getWidth()), 18.0f);
        g.setColour(juce::Colours::black.withAlpha(0.35f)); g.fillRoundedRectangle(bar, 4.0f);
        g.setColour(kGhost.withAlpha(0.35f)); g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * learner.progress()), 4.0f);
    }
    g.setColour(colours::curve.withAlpha(0.85f)); g.setFont(juce::FontOptions(11.5f));
    g.drawText(status.isEmpty() ? juce::String("Play the track, then LEARN") : status, sa.reduced(6, 0), juce::Justification::centredLeft, true);
    if (!suggestions.empty() && learner.lastMismatchDb() > assist::Learner::kMismatchWarnDb) {
        g.setColour(juce::Colour(0xffffc94d)); g.setFont(juce::FontOptions(11.0f));
        g.drawFittedText("This does not sound like a typical " + source.getText() + ". Is the source type right?",
                         juce::Rectangle<int>(10, 96, getWidth() - 20, 32), juce::Justification::topLeft, 2, 1.0f);
    }
    if (suggestions.empty() && !learning) {
        g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
        g.drawFittedText("1. Choose what is on this track.\n2. Start playback and click LEARN.\n3. Proposals appear here and as dashed "
                         "bands in the graph. Add the ones you like, then fine-tune by ear.",
                         listArea.reduced(2, 4), juce::Justification::topLeft, 6, 1.0f);
    }
    g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.5f));
    g.drawFittedText("Starting points from the input signal, not a finished EQ. Trust your ears.",
                     footArea.withTrimmedTop(4), juce::Justification::topLeft, 2, 1.0f);
}
} // namespace peq::ui
