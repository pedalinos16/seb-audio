#include "PluginEditor.h"

using namespace peq::ui;

PeqEditor::PeqEditor(PeqProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 980))), savedH(int(p.uiState.getProperty("height", 560))),
      headerCtl(p.apvts, p.undo, p.uiState, peq::params::kBypass, kSignature), curve(p),
      outAtt(p.apvts, peq::params::kOutGain, out) {
    lnf.signature = kSignature;
    setLookAndFeel(&lnf);
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p); addAndMakeVisible(curve);
    // status bar (bottom, like the original): analyzer, display range, processing mode, output
    range.addItemList({ "3 dB", "6 dB", "12 dB", "30 dB" }, 1);
    const int r = p.uiState.getProperty("dbRange", 12);
    range.setSelectedId(r == 3 ? 1 : r == 6 ? 2 : r == 30 ? 4 : 3, juce::dontSendNotification);
    curve.setDbRange(float(r));
    range.onChange = [this] {
        const int v = std::array { 3, 6, 12, 30 }[size_t(range.getSelectedId() - 1)];
        proc.uiState.setProperty("dbRange", v, nullptr); curve.setDbRange(float(v));
    };
    range.setTooltip("Display range of the EQ curve");
    phase.addItemList(peq::params::kPhaseModeNames, 1);
    res.addItemList(peq::params::kLpResNames, 1);
    phaseAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, peq::params::kPhaseMode, phase);
    resAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, peq::params::kLpRes, res);
    phase.onChange = [this] { res.setVisible(phase.getSelectedItemIndex() == 2); resized(); };
    res.setTooltip("Linear phase resolution (higher = more accurate low end, more latency)");
    for (auto* c : { &range, &phase }) addAndMakeVisible(c);
    addChildComponent(res); res.setVisible(phase.getSelectedItemIndex() == 2);

    analyzer.setClickingTogglesState(true);
    analyzer.setColour(juce::TextButton::buttonOnColourId, kSignature);
    analyzer.setToggleState(p.uiState.getProperty("analyzer", true), juce::dontSendNotification);
    analyzer.onClick = [this] { proc.uiState.setProperty("analyzer", analyzer.getToggleState(), nullptr); timerCallback(); };
    // PRE is always drawn while the analyzer runs; POST and SC are optional layers
    makeSegmented({ &pre, &post, &scBtn }, kSignature);
    pre.setToggleState(true, juce::dontSendNotification); pre.setTooltip("Input spectrum (always shown while the analyzer runs)");
    for (auto* b : { &post, &scBtn }) b->setClickingTogglesState(true);
    post.setToggleState(p.uiState.getProperty("analyzerPost", true), juce::dontSendNotification);
    scBtn.setToggleState(p.uiState.getProperty("analyzerSc", false), juce::dontSendNotification);
    post.onClick = [this] { proc.uiState.setProperty("analyzerPost", post.getToggleState(), nullptr); };
    scBtn.onClick = [this] { proc.uiState.setProperty("analyzerSc", scBtn.getToggleState(), nullptr); };
    post.setTooltip("Show the output spectrum"); scBtn.setTooltip("Show the sidechain spectrum");
    for (auto* b : { &analyzer, &pre, &post, &scBtn }) addAndMakeVisible(b);

    out.setColour(juce::Slider::trackColourId, kSignature.withAlpha(0.35f)); out.setColour(juce::Slider::backgroundColourId, juce::Colour(0xff15181d));
    out.setTextValueSuffix(" dB"); out.setDoubleClickReturnValue(true, 0.0); addAndMakeVisible(out);
    for (auto [l, t] : { std::pair { &outL, "Output" }, std::pair { &rangeL, "Range" }, std::pair { &phaseL, "Processing" } }) {
        l->setText(t, juce::dontSendNotification); l->setFont(juce::FontOptions(11.5f)); l->setColour(juce::Label::textColourId, colours::gridText.brighter(0.2f));
        l->setJustificationType(juce::Justification::centredRight); addAndMakeVisible(l);
    }
    addMouseListener(this, true);
    setResizable(true, true);
    setResizeLimits(720, 420, 2400, 1400);
    // setResizeLimits() already triggered resized(); restore the saved size read before that
    restoring = false;
    setSize(juce::jlimit(720, 2400, savedW), juce::jlimit(420, 1400, savedH));
    timerCallback();
    startTimerHz(10);
}

PeqEditor::~PeqEditor() { removeMouseListener(this); setLookAndFeel(nullptr); }
void PeqEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

void PeqEditor::timerCallback() {
    const bool a = analyzer.getToggleState();
    for (auto* b : { &post, &scBtn }) b->setEnabled(a);
    repaint(status);
}

void PeqEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "PEQ", kSignature);
    // soft frame around the graph
    juce::DropShadow(juce::Colours::black.withAlpha(0.5f), 12, { 0, 3 }).drawForRectangle(g, graphFrame);
    drawStatusBar(g, status);
    g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
    g.drawText(juce::String::formatted("%+.1f dB", proc.apvts.getRawParameterValue(peq::params::kOutGain)->load()), out.getBounds(), juce::Justification::centred);
    if (proc.getLatencySamples() > 0)
        g.drawText("latency " + juce::String(proc.getLatencySamples()) + " smp", phase.getBounds().translated(phase.getWidth() + (res.isVisible() ? res.getWidth() + 10 : 0) + 10, 0).withWidth(130),
                   juce::Justification::centredLeft);
}

void PeqEditor::resized() {
    if (!restoring) {
        proc.uiState.setProperty("width", getWidth(), nullptr);
        proc.uiState.setProperty("height", getHeight(), nullptr);
    }
    auto r = getLocalBounds();
    header = r.removeFromTop(48);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    status = r.removeFromBottom(32);
    {
        auto s = status.reduced(10, 4);
        analyzer.setBounds(s.removeFromLeft(86)); s.removeFromLeft(6);
        pre.setBounds(s.removeFromLeft(44)); post.setBounds(s.removeFromLeft(50)); scBtn.setBounds(s.removeFromLeft(36)); s.removeFromLeft(18);
        rangeL.setBounds(s.removeFromLeft(44)); s.removeFromLeft(4); range.setBounds(s.removeFromLeft(76)); s.removeFromLeft(18);
        out.setBounds(s.removeFromRight(120)); outL.setBounds(s.removeFromRight(56)); s.removeFromRight(18);
        phaseL.setBounds(s.removeFromLeft(74)); s.removeFromLeft(4); phase.setBounds(s.removeFromLeft(124));
        if (res.isVisible()) { s.removeFromLeft(6); res.setBounds(s.removeFromLeft(96)); }
    }
    graphFrame = r.reduced(10, 8);
    curve.setBounds(graphFrame);
}
