#include "DynAssistPanel.h"
#include <algorithm>
#include "PeqLookAndFeel.h"

namespace peq::ui {
namespace { const juce::Colour kAccent { 0xffe8e2a0 }; }

DynSuggestionRow::DynSuggestionRow() {
    add.setTooltip("Apply this proposal to the plug-in's controls (one undo step)");
    add.onClick = [this] { if (onAdd) onAdd(); };
    addAndMakeVisible(add);
}

void DynSuggestionRow::set(int n, const assist::DynSuggestion& s, const juce::String& v, bool isDone) {
    number = n; done = isDone; title = s.title; values = v; reason = s.reason;
    valueLines = juce::jlimit(1, 3, (values.length() + 37) / 38);   // about 38 characters per line
    add.setButtonText(done ? "DONE" : "ADD"); add.setEnabled(!done);
    setTooltip(title + ": " + values + "\n" + reason);
    repaint();
}

void DynSuggestionRow::resized() { add.setBounds(getWidth() - 62, 2, 62, 20); }

void DynSuggestionRow::paint(juce::Graphics& g) {
    auto r = getLocalBounds();
    if (isMouseOver(true)) { g.setColour(juce::Colours::white.withAlpha(0.04f)); g.fillRoundedRectangle(r.toFloat(), 5.0f); }
    auto top = r.removeFromTop(22).withTrimmedRight(68);
    auto chip = top.removeFromLeft(20).withSizeKeepingCentre(18, 18).toFloat();
    g.setColour(kAccent.withAlpha(done ? 0.3f : 0.9f)); g.drawEllipse(chip.reduced(0.7f), 1.3f);
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold)); g.drawText(juce::String(number), chip, juce::Justification::centred);
    top.removeFromLeft(6);
    g.setColour(colours::curve.withAlpha(done ? 0.45f : 1.0f)); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawText(title, top, juce::Justification::centredLeft, true);
    auto body = r.withTrimmedLeft(26);
    g.setColour(colours::curve.withAlpha(done ? 0.4f : 0.85f)); g.setFont(juce::FontOptions(11.5f));
    g.drawFittedText(values, body.removeFromTop(14 * valueLines), juce::Justification::topLeft, valueLines, 1.0f);
    if (reasonLines > 0) {
        g.setColour(colours::gridText.brighter(done ? -0.1f : 0.15f)); g.setFont(juce::FontOptions(11.0f));
        g.drawFittedText(reason, body.removeFromTop(14 * reasonLines), juce::Justification::topLeft, reasonLines, 1.0f);
    }
}

// ---------------------------------------------------------------- panel
DynAssistPanel::DynAssistPanel(const Host& host) : h(host) {
    for (int i = 0; i < assist::DynLearner::sourceCount(h.plugin); ++i) source.addItem(assist::DynLearner::sourceName(h.plugin, i), i + 1);
    source.setSelectedId(juce::jlimit(0, assist::DynLearner::sourceCount(h.plugin) - 1, int(h.uiState.getProperty("assistSource", 0))) + 1, juce::dontSendNotification);
    auto tip = [this] {   // the question, and what the current choice sets
        source.setTooltip(juce::String(assist::DynLearner::defaultSourceHint(h.plugin)) + " "
                          + juce::String(assist::DynLearner::sourceHint(h.plugin, source.getSelectedId() - 1)));
    };
    tip();
    source.onChange = [this, tip] { h.uiState.setProperty("assistSource", source.getSelectedId() - 1, nullptr); tip(); applied.clear(); reanalyse(); };
    learnB.setTooltip("Start playback, then click LEARN: the plug-in listens to about 15 s of the input (silence is skipped) and proposes "
                      "settings. Click again to stop early");
    learnB.onClick = [this] { if (learning) stopLearning(learner.ready()); else startLearning(); };
    addAll.setTooltip("Apply all remaining proposals (one undo step)");
    addAll.onClick = [this] { h.undo.beginNewTransaction(); for (size_t i = 0; i < suggestions.size(); ++i) if (!applied[i]) apply(int(i)); refreshRows(); };
    clearB.setTooltip("Forget the proposals (settings already applied stay)");
    clearB.onClick = [this] { suggestions.clear(); applied.clear(); learner.reset(); status.clear(); refreshRows(); };
    for (auto* b : { &learnB, &addAll, &clearB }) b->setColour(juce::TextButton::buttonOnColourId, kAccent.withAlpha(0.45f));
    for (auto* comp : { (juce::Component*) &source, (juce::Component*) &learnB, (juce::Component*) &addAll, (juce::Component*) &clearB,
                        (juce::Component*) &list })
        addAndMakeVisible(comp);
    pullBuf.resize(16384);
    learner.prepare(h.sampleRate.load(), h.inputChannels ? h.inputChannels() : 2);
    refreshRows();
}

DynAssistPanel::~DynAssistPanel() { h.active = false; }

void DynAssistPanel::visibilityChanged() { if (!isVisible() && learning) stopLearning(false); }

void DynAssistPanel::startLearning() {
    float dummy[1024]; while (h.fifo.pull(dummy, 1024) > 0) {}   // drop stale samples
    carry = 0;
    learner.prepare(h.sampleRate.load(), h.inputChannels ? h.inputChannels() : 2);
    suggestions.clear(); applied.clear(); refreshRows();
    learning = true; h.active = true;
    learnB.setButtonText("STOP"); learnB.setToggleState(true, juce::dontSendNotification);
    startTimerHz(20);
}

void DynAssistPanel::stopLearning(bool analyseResult) {
    learning = false; h.active = false; stopTimer();
    learnB.setButtonText("LEARN"); learnB.setToggleState(false, juce::dontSendNotification);
    if (analyseResult) reanalyse();
    else { status = "Stopped: not enough audio yet (play the track while learning)"; learner.reset(); refreshRows(); }
}

void DynAssistPanel::learnFromForTest(const float* x, int frames, double rate, int channels) {
    learner.prepare(rate, channels); learner.pushStereo(x, frames); reanalyse();
}

void DynAssistPanel::timerCallback() {
    if (!learning) return;
    for (;;) {
        int got = h.fifo.pull(pullBuf.data() + carry, int(pullBuf.size()) - 2 - carry);
        if (got <= 0) break;
        if (carry) { pullBuf[0] = carryVal; }
        const int total = got + carry, frames = total / 2;
        carry = total - frames * 2; carryVal = carry ? pullBuf[size_t(frames * 2)] : 0.0f;
        learner.pushStereo(pullBuf.data(), frames);
    }
    status = learner.activeSeconds() < 0.05 ? juce::String("Waiting for audio: start playback")
                                            : "Listening " + juce::String(int(learner.progress() * 100.0f)) + " %";
    if (learner.progress() >= 1.0f) stopLearning(true);
    repaint(statusArea());
}

void DynAssistPanel::reanalyse() {
    if (learner.activeSeconds() <= 0.0) { refreshRows(); return; }
    suggestions = learner.analyse(h.plugin, source.getSelectedId() - 1);
    applied.assign(suggestions.size(), 0);
    status = suggestions.empty() ? juce::String(learner.activeSeconds() < 2.0 ? "Too little audio: play the track while learning" : "Nothing to propose: the material looks fine for this")
                                 : juce::String(int(suggestions.size())) + (suggestions.size() == 1 ? " proposal" : " proposals");
    refreshRows();
}

juce::String DynAssistPanel::valuesText(const assist::DynSuggestion& s) const {
    juce::StringArray parts;
    for (auto& c : s.changes) {
        if (juce::String(c.id).endsWith("_on") || juce::String(c.id).endsWith("_mode") || juce::String(c.id).endsWith("_type")) continue;   // implied by the title
        if (juce::String(c.id).startsWith("cw?_")) { parts.add(juce::String(c.text)); continue; }   // Calm node: band chosen when applied
        if (auto* p = h.apvts.getParameter(c.id)) {
            const juce::String name = p->getName(24).replace("Band " + juce::String(c.id.substr(1, 1)) + " ", "");   // "Band 2 Ratio" -> "Ratio"
            parts.add(name + " " + juce::String(c.text));
        }
    }
    return parts.joinIntoString(",  ");
}

void DynAssistPanel::apply(int i) {
    if (i < 0 || i >= int(suggestions.size()) || applied[size_t(i)]) return;
    // Calm: a node of the depth curve goes onto a free depth band (3-8), so the curve the user has stays as it is
    auto changes = suggestions[size_t(i)].changes;
    if (std::any_of(changes.begin(), changes.end(), [](const assist::ParamChange& c) { return c.id.rfind("cw?_", 0) == 0; })) {
        int band = -1;
        for (int b = 3; b <= 8 && band < 0; ++b)
            if (auto* on = h.apvts.getRawParameterValue("w" + juce::String(b) + "_on"); on != nullptr && on->load() < 0.5f) band = b;
        if (band < 0) { status = "All depth bands 3 - 8 are in use: switch one off to add this"; repaint(statusArea()); return; }
        for (auto& c : changes) if (c.id.rfind("cw?_", 0) == 0) c.id = "w" + std::to_string(band) + "_" + c.id.substr(4);
    }
    // gestures around the whole proposal: the host sees one touch; the parameter values reach the value tree (and the undo
    // manager) from a timer, so everything set here lands in the transaction that beginNewTransaction() opened
    std::vector<juce::RangedAudioParameter*> ps;
    for (auto& c : changes) if (auto* p = h.apvts.getParameter(c.id)) ps.push_back(p);
    for (auto* p : ps) p->beginChangeGesture();
    for (auto& c : changes) if (auto* p = h.apvts.getParameter(c.id)) p->setValueNotifyingHost(p->convertTo0to1(c.value));
    for (auto* p : ps) p->endChangeGesture();
    applied[size_t(i)] = 1;
}

void DynAssistPanel::refreshRows() {
    rows.clear();
    for (size_t i = 0; i < suggestions.size(); ++i) {
        auto* r = rows.add(new DynSuggestionRow());
        r->set(int(i) + 1, suggestions[i], valuesText(suggestions[i]), applied[i] != 0);
        r->onAdd = [this, i] { h.undo.beginNewTransaction(); apply(int(i)); refreshRows(); };
        list.addRow(*r);
    }
    const bool any = std::any_of(applied.begin(), applied.end(), [](char a) { return !a; });
    addAll.setEnabled(any); clearB.setEnabled(!suggestions.empty());
    resized(); repaint();
}

juce::Rectangle<int> DynAssistPanel::statusArea() const { return { 104, 64, getWidth() - 114, 26 }; }

void DynAssistPanel::resized() {
    auto r = getLocalBounds().reduced(10, 8);
    r.removeFromTop(24);                                   // title
    source.setBounds(r.removeFromTop(26)); r.removeFromTop(6);
    learnB.setBounds(r.removeFromTop(26).removeFromLeft(88)); r.removeFromTop(6);
    footArea = r.removeFromBottom(58);
    { auto f = footArea.removeFromTop(26); addAll.setBounds(f.removeFromLeft(90)); f.removeFromLeft(6); clearB.setBounds(f.removeFromLeft(70)); }
    listArea = r;
    list.setBounds(r);   // scrolls when the proposals do not fit (AssistList.h)
    list.layout(rows, [](const DynSuggestionRow& row) { return row.preferredHeight(); });
}

void DynAssistPanel::paint(juce::Graphics& g) {
    drawPanel(g, getLocalBounds().toFloat().reduced(0.5f), 8.0f);
    auto r = getLocalBounds().reduced(10, 8);
    g.setColour(kAccent); g.setFont(juce::FontOptions(11.5f, juce::Font::bold).withKerningFactor(0.14f));
    g.drawText("MIXING ASSIST", r.removeFromTop(20), juce::Justification::centredLeft);
    const auto sa = statusArea();
    if (learning) {
        const auto bar = sa.toFloat().withSizeKeepingCentre(float(sa.getWidth()), 18.0f);
        g.setColour(juce::Colours::black.withAlpha(0.35f)); g.fillRoundedRectangle(bar, 4.0f);
        g.setColour(kAccent.withAlpha(0.35f)); g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * learner.progress()), 4.0f);
    }
    g.setColour(colours::curve.withAlpha(0.85f)); g.setFont(juce::FontOptions(11.5f));
    g.drawText(status.isEmpty() ? juce::String("Play the track, then LEARN") : status, sa.reduced(6, 0), juce::Justification::centredLeft, true);
    if (suggestions.empty() && !learning) {
        g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
        g.drawFittedText("1. " + juce::String(assist::DynLearner::defaultSourceHint(h.plugin)) + "\n2. Start playback and click LEARN.\n"
                         "3. Proposals appear here. Add the ones you like, then fine-tune by ear.",
                         listArea.reduced(2, 4), juce::Justification::topLeft, 6, 1.0f);
    }
    g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.5f));
    g.drawFittedText("Starting points from the input signal, not a finished setting. Trust your ears.",
                     footArea.withTrimmedTop(4), juce::Justification::topLeft, 2, 1.0f);
}
} // namespace peq::ui
