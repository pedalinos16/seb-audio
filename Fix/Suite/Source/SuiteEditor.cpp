#include "SuiteEditor.h"

using namespace peq::ui;
using namespace fixsuite;
using fix::ui::kSignature;

namespace {
constexpr int kChainW = 236, kRowH = 58, kMinPageW = 900, kMinPageH = 560;
}

SuiteEditor::Row::Row(SuiteEditor& e, int s) : ed(e), station(s) {
    for (auto* b : { &up, &down }) { b->setColour(juce::TextButton::buttonColourId, colours::panel.brighter(0.08f)); addAndMakeVisible(b); }
    up.setTooltip("Earlier in the chain"); down.setTooltip("Later in the chain");
    up.onClick = [this] { ed.proc.move(station, -1); }; down.onClick = [this] { ed.proc.move(station, +1); };
    power.setClickingTogglesState(true); power.onColour = kSignature;
    power.setTooltip("Switch this station on / off (off: no processing, no latency)");
    att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(ed.proc.apvts, onId(s), power);
    addAndMakeVisible(power);
}

void SuiteEditor::Row::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat().reduced(2, 3);
    const bool sel = ed.page == station, a = ed.proc.isOn(station);
    g.setColour(sel ? colours::panel.brighter(0.16f) : colours::panel.brighter(0.04f)); g.fillRoundedRectangle(b, 6);
    if (sel) { g.setColour(kSignature); g.fillRoundedRectangle(b.withWidth(4), 2); }
    const auto o = ed.proc.order(); const int pos = int(std::find(o.begin(), o.end(), station) - o.begin());
    g.setColour(colours::gridText); g.setFont(juce::FontOptions(11.0f));
    g.drawText(juce::String(pos + 1), juce::Rectangle<float>(b.getX() + 10, b.getY(), 16, b.getHeight()), juce::Justification::centredLeft);
    g.setColour(a ? colours::curve : colours::gridText.brighter(0.1f)); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText(kNames[size_t(station)], juce::Rectangle<float>(b.getX() + 28, b.getY() + 7, 110, 22), juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(10.5f)); g.setColour(colours::gridText);
    const int lat = ed.proc.station(station).getLatencySamples();
    g.drawText(a ? (lat > 0 ? juce::String::formatted("%.1f ms", 1000.0 * lat / ed.proc.currentRate.load()) : juce::String("0 latency")) : juce::String("off"),
               juce::Rectangle<float>(b.getX() + 28, b.getY() + 28, 110, 16), juce::Justification::centredLeft);
}

void SuiteEditor::Row::resized() {
    auto r = getLocalBounds().reduced(6, 8);
    auto arrows = r.removeFromRight(24); up.setBounds(arrows.removeFromTop(arrows.getHeight() / 2).reduced(0, 1)); down.setBounds(arrows.reduced(0, 1));
    r.removeFromRight(6); power.setBounds(r.removeFromRight(30).withSizeKeepingCentre(28, 28));
}

void SuiteEditor::Row::mouseUp(const juce::MouseEvent& e) { if (e.mouseWasClicked()) ed.showPage(station); }

SuiteEditor::SuiteEditor(SuiteProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 1220))), savedH(int(p.uiState.getProperty("height", 720))),
      headerCtl(p.apvts, p.undo, p.uiState, kBypass, kSignature) {
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p);
    lnf.signature = kSignature; setLookAndFeel(&lnf);
    for (int s = 0; s < kStations; ++s) { rows.push_back(std::make_unique<Row>(*this, s)); addAndMakeVisible(*rows.back()); }
    proc.onChainChanged = [this] { layoutRows(); repaint(); };
    setResizable(true, true);
    setResizeLimits(kChainW + kMinPageW + 36, kMinPageH + 48 + 30 + 20, 2600, 1600);
    restoring = false;
    setSize(juce::jlimit(kChainW + kMinPageW + 36, 2600, savedW), juce::jlimit(kMinPageH + 98, 1600, savedH));
    showPage(juce::jlimit(0, kStations - 1, int(p.uiState.getProperty("page", kDefaultOrder[0]))));
    startTimerHz(4);
}

SuiteEditor::~SuiteEditor() { proc.onChainChanged = nullptr; pageEd.reset(); setLookAndFeel(nullptr); }

void SuiteEditor::showPage(int s) {
    if (pageEd != nullptr && s == page) return;
    pageEd.reset();   // one module editor at a time (each runs its own display timers)
    page = s; proc.uiState.setProperty("page", s, nullptr);
    pageEd.reset(proc.station(s).createEditorIfNeeded());
    if (pageEd != nullptr) { pageEd->setResizable(false, false); addAndMakeVisible(*pageEd); pageEd->setBounds(pageArea); }
    for (auto& r : rows) r->repaint();
}

void SuiteEditor::timerCallback() { for (auto& r : rows) r->repaint(); repaint(status); }

void SuiteEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Fix", kSignature);
    drawPanel(g, chain.toFloat());
    g.setFont(juce::FontOptions(10.5f)); g.setColour(colours::gridText.brighter(0.2f));
    g.drawText("CHAIN  (top = first)", chain.reduced(12, 0).removeFromTop(26).toFloat(), juce::Justification::centredLeft);
    drawStatusBar(g, status);
    const auto sb = status.toFloat();
    g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
    const int lat = proc.getLatencySamples();
    g.drawText(juce::String::formatted("latency %d smp (%.0f ms) - active stations only", lat, 1000.0 * lat / proc.currentRate.load()),
               juce::Rectangle<float>(sb.getX() + 12, sb.getY(), 420, sb.getHeight()), juce::Justification::centredLeft);
    juce::StringArray act; for (int s : proc.order()) if (proc.isOn(s)) act.add(kNames[size_t(s)]);
    g.drawText(act.isEmpty() ? juce::String("no station active") : act.joinIntoString("  >  "),
               juce::Rectangle<float>(sb.getRight() - 520, sb.getY(), 500, sb.getHeight()), juce::Justification::centredRight);
}

void SuiteEditor::layoutRows() {
    auto r = chain.reduced(8, 0).withTrimmedTop(28);
    for (int s : proc.order()) rows[size_t(s)]->setBounds(r.removeFromTop(kRowH));
}

void SuiteEditor::resized() {
    if (!restoring) { proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr); }
    auto r = getLocalBounds();
    header = r.removeFromTop(48); status = r.removeFromBottom(30);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    r.reduce(10, 10);
    chain = r.removeFromLeft(kChainW); r.removeFromLeft(10);
    pageArea = r;
    layoutRows();
    if (pageEd != nullptr) pageEd->setBounds(pageArea);
}
