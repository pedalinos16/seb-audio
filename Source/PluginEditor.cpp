#include "PluginEditor.h"

using namespace peq::ui;

PeqEditor::PeqEditor(PeqProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 980))), savedH(int(p.uiState.getProperty("height", 560))),
      headerCtl(p.apvts, p.undo, p.uiState, peq::params::kBypass, kSignature), curve(p), assist(p, curve),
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
    analyzer.setTooltip("Spectrum analyzer on / off");
    phase.setTooltip("Processing: zero latency (analog-like), natural phase, or linear phase (no phase shift, adds latency)");
    out.setTooltip("Output gain (double-click: 0 dB)");
    for (auto* b : { &analyzer, &pre, &post, &scBtn }) addAndMakeVisible(b);
    // Mixing Assist: side panel right of the graph (docs/MIX_ASSIST.md)
    assistBtn.setClickingTogglesState(true);
    assistBtn.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffe8e2a0).withAlpha(0.45f));
    assistBtn.setToggleState(p.uiState.getProperty("assistOpen", false), juce::dontSendNotification);
    assistBtn.setTooltip("Mixing Assist: listens to the track and proposes a starting EQ for the chosen source (vocal, guitar, ...)");
    assistBtn.onClick = [this] {
        const bool on = assistBtn.getToggleState();
        proc.uiState.setProperty("assistOpen", on, nullptr); assist.setVisible(on);
        if (on && getWidth() < 1040) setSize(1040, getHeight());   // keep the graph usable next to the panel
        else resized();
    };
    addAndMakeVisible(assistBtn);
    addChildComponent(assist); assist.setVisible(assistBtn.getToggleState());

    out.setColour(juce::Slider::trackColourId, kSignature.withAlpha(0.35f)); out.setColour(juce::Slider::backgroundColourId, juce::Colour(0xff15181d));
    out.setTextValueSuffix(" dB"); polishKnob(out, dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(peq::params::kOutGain))); addAndMakeVisible(out);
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
    startTimerHz(30);
}

PeqEditor::~PeqEditor() { removeMouseListener(this); setLookAndFeel(nullptr); }
void PeqEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

void PeqEditor::timerCallback() {
    const bool a = analyzer.getToggleState();
    for (auto* b : { &post, &scBtn }) b->setEnabled(a);
    // in/out meters: peak since the last tick, 20 dB/s fall, 1.5 s peak hold
    auto toDb = [](float v) { return v > 1.0e-5f ? juce::Decibels::gainToDecibels(v) : -100.0f; };
    auto fall = [](float& m, float v) { m = v > m ? v : std::max(v, m - 0.66f); };
    auto hold = [](float& h, int& age, float v) { if (v >= h || ++age > 45) { h = v; age = 0; } };
    const float i = toDb(proc.inPeak.exchange(0.0f)), o = toDb(proc.outPeak.exchange(0.0f));
    fall(inMeter, i); fall(outMeter, o); hold(inHold, inHoldAge, i); hold(outHold, outHoldAge, o);
    repaint(meterArea);
    if (++statusTick % 3 == 0) repaint(status);
}

void PeqEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Equal", kSignature);
    // soft frame around the graph
    juce::DropShadow(juce::Colours::black.withAlpha(0.5f), 12, { 0, 3 }).drawForRectangle(g, graphFrame);
    {   // in/out LED meters right of the graph; the peak-hold value is printed above each column (red from -0.1 dBFS)
        auto m = meterArea.toFloat(); const float w = (m.getWidth() - 4) / 2;
        const float vals[2] = { inMeter, outMeter }, holds[2] = { inHold, outHold }; const char* names[2] = { "IN", "OUT" };
        for (int k = 0; k < 2; ++k) {
            auto col = m.removeFromLeft(w); m.removeFromLeft(4);
            g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.setColour(holds[k] > -0.1f ? colours::reduction : colours::gridText.brighter(0.2f));
            g.drawText(holds[k] <= -99.0f ? juce::String("-inf") : juce::String(holds[k], 1), col.removeFromTop(14), juce::Justification::centred);
            g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawText(names[k], col.removeFromBottom(14), juce::Justification::centred);
            drawLedMeter(g, col.reduced(1, 2), vals[k], holds[k], -60.0f, false, kSignature);
        }
    }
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
        pre.setBounds(s.removeFromLeft(44)); post.setBounds(s.removeFromLeft(50)); scBtn.setBounds(s.removeFromLeft(36)); s.removeFromLeft(10);
        assistBtn.setBounds(s.removeFromLeft(70)); s.removeFromLeft(18);
        rangeL.setBounds(s.removeFromLeft(44)); s.removeFromLeft(4); range.setBounds(s.removeFromLeft(76)); s.removeFromLeft(18);
        out.setBounds(s.removeFromRight(120)); outL.setBounds(s.removeFromRight(56)); s.removeFromRight(18);
        phaseL.setBounds(s.removeFromLeft(74)); s.removeFromLeft(4); phase.setBounds(s.removeFromLeft(124));
        if (res.isVisible()) { s.removeFromLeft(6); res.setBounds(s.removeFromLeft(96)); }
    }
    r = r.reduced(10, 8);
    meterArea = r.removeFromRight(50); r.removeFromRight(8);
    if (assist.isVisible()) { assist.setBounds(r.removeFromRight(peq::ui::AssistPanel::kWidth)); r.removeFromRight(8); }
    graphFrame = r;
    curve.setBounds(graphFrame);
}
