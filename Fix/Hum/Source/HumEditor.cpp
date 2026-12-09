#include "HumEditor.h"

using namespace peq::ui;
namespace hp = fixhum::params;
using fixhum::ui::kSignature;

HumEditor::HumEditor(HumProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 980))), savedH(int(p.uiState.getProperty("height", 600))),
      headerCtl(p.apvts, p.undo, p.uiState, hp::kBypass, kSignature), display(p) {
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p);
    lnf.signature = kSignature;
    setLookAndFeel(&lnf);
    addAndMakeVisible(display);
    struct K { fixhum::ui::Knob* k; juce::Label* l; const char* name; juce::String id; juce::uint32 col; const char* tip; };
    for (auto [k, l, name, id, col, tip] : {
             K { &fund, &fundL, "FUNDAMENTAL", hp::kFundamental, 0xffffc061, "Reduction at the hum fundamental (50 / 60 Hz)" },
             K { &harmDb, &harmL, "HARMONICS", hp::kHarmonicsDb, 0xffff7a8a, "Reduction at the 2nd harmonic; higher harmonics follow the slope" },
             K { &slope, &slopeL, "SLOPE", hp::kSlope, 0xff8fb8ff, "Reduction change per octave of harmonic number (positive = less on high harmonics)" },
             K { &q, &qL, "Q", hp::kQ, 0xff8fb8ff, "Notch sharpness at the fundamental (harmonics get sqrt(k) narrower relative to their frequency)" },
             K { &lines, &linesL, "LINES", hp::kHarmonics, 0xff8fb8ff, "Number of hum lines removed (fundamental + harmonics, up to 40)" } }) {
        addAndMakeVisible(k); sAtt.push_back(peq::ui::attachKnob(p.apvts, id, *k)); k->setTooltip(tip);
        k->setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(col));
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id)))
            k->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
        styleCaption(*l, name); addAndMakeVisible(l);
    }
    styleCaption(baseL, "HUM FREQUENCY", 10.5f); styleCaption(optL, "OPTIONS", 10.5f); addAndMakeVisible(baseL); addAndMakeVisible(optL);
    makeSegmented({ &autoB, &b50, &b60, &manB }, kSignature);
    for (auto* b : { &autoB, &b50, &b60, &manB }) addAndMakeVisible(b);
    autoB.onClick = [this] { setChoice(hp::kBase, 0); }; b50.onClick = [this] { setChoice(hp::kBase, 1); };
    b60.onClick = [this] { setChoice(hp::kBase, 2); }; manB.onClick = [this] { setChoice(hp::kBase, 3); };
    autoB.setTooltip("Detect 50 or 60 Hz and track slow drift");
    b50.setTooltip("50 Hz hum family (mains frequency in Europe, most of Asia, Africa, Australia)");
    b60.setTooltip("60 Hz hum family (mains frequency in North America, parts of South America, Japan East)");
    manB.setTooltip("Set the hum frequency yourself with the knob below (40-70 Hz, e.g. for generators or tape speed errors)");
    manual.setColour(juce::Slider::trackColourId, kSignature.withAlpha(0.35f)); manual.setColour(juce::Slider::backgroundColourId, juce::Colour(0xff15181d));
    manual.setColour(juce::Slider::textBoxTextColourId, colours::curve); manual.setTextBoxStyle(juce::Slider::TextBoxRight, false, 74, 22); manual.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    sAtt.push_back(peq::ui::attachKnob(p.apvts, hp::kManualHz, manual)); addAndMakeVisible(manual);
    manual.setTooltip("Fixed hum frequency (manual mode, no tracking)");
    for (auto* b : { &protectB, &linearB }) { b->setClickingTogglesState(true); b->setColour(juce::TextButton::buttonOnColourId, kSignature); addAndMakeVisible(b); }
    protectB.setTooltip("Leave hum lines alone that carry no stationary hum (notes and voices passing over a line)");
    linearB.setTooltip("Linear-phase removal (no phase shift near the lines; latency ~0.7 s, notches at least ~6 Hz wide)");
    protectAtt = std::make_unique<BA>(p.apvts, hp::kProtect, protectB); linearAtt = std::make_unique<BA>(p.apvts, hp::kLinear, linearB);
    deltaB.setClickingTogglesState(true); deltaB.onColour = kSignature; deltaB.setTooltip("Output removed only: hear just the hum that is taken out");
    deltaAtt = std::make_unique<BA>(p.apvts, hp::kDelta, deltaB); addAndMakeVisible(deltaB);
    addMouseListener(this, true);
    setResizable(true, true); setResizeLimits(900, 540, 2400, 1500);
    restoring = false;
    setSize(juce::jlimit(900, 2400, savedW), juce::jlimit(540, 1500, savedH));
    timerCallback();
    startTimerHz(15);
}

HumEditor::~HumEditor() { removeMouseListener(this); setLookAndFeel(nullptr); }
void HumEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

void HumEditor::setChoice(const juce::String& id, int v) {
    auto* p = proc.apvts.getParameter(id); proc.undo.beginNewTransaction();
    p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(float(v))); p->endChangeGesture();
}

void HumEditor::timerCallback() {
    const int base = int(proc.apvts.getRawParameterValue(hp::kBase)->load());
    autoB.setToggleState(base == 0, juce::dontSendNotification); b50.setToggleState(base == 1, juce::dontSendNotification);
    b60.setToggleState(base == 2, juce::dontSendNotification); manB.setToggleState(base == 3, juce::dontSendNotification);
    manual.setEnabled(base == 3);
    repaint(status);
}

void HumEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Fix Hum", kSignature);
    for (auto* r : { &pLeft, &pMid, &pRight }) drawPanel(g, r->toFloat());
    drawStatusBar(g, status);
    const auto sb = status.toFloat();
    g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
    const int lat = proc.getLatencySamples();
    g.drawText(lat > 0 ? juce::String::formatted("latency %d smp (%.0f ms)", lat, 1000.0 * lat / proc.currentRate.load()) : juce::String("latency 0 (minimum phase)"),
               juce::Rectangle<float>(sb.getX() + 12, sb.getY(), 260, sb.getHeight()), juce::Justification::centredLeft);
}

void HumEditor::resized() {
    if (!restoring) { proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr); }
    auto r = getLocalBounds();
    header = r.removeFromTop(48);
    status = r.removeFromBottom(30);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    r.reduce(12, 10);
    display.setBounds(r.removeFromTop(int(r.getHeight() * 0.5f)));
    r.removeFromTop(12);
    const int lw = int(r.getWidth() * 0.38f), mw = int(r.getWidth() * 0.32f);
    pLeft = r.removeFromLeft(lw); r.removeFromLeft(10); pMid = r.removeFromLeft(mw); r.removeFromLeft(10); pRight = r;
    {
        auto a = pLeft.reduced(12, 8); auto k1 = a.removeFromLeft(a.getWidth() / 2), k2 = a;
        fundL.setBounds(k1.removeFromTop(16)); fund.setBounds(k1);
        harmL.setBounds(k2.removeFromTop(16)); harmDb.setBounds(k2);
        deltaB.setBounds(fund.getX() + 2, fund.getY() + 2, 28, 28);
    }
    {
        auto a = pMid.reduced(10, 8); const int w = a.getWidth() / 3;
        for (auto [k, l] : { std::pair { &slope, &slopeL }, std::pair { &q, &qL }, std::pair { &lines, &linesL } }) {
            auto c = a.removeFromLeft(w); l->setBounds(c.removeFromTop(16)); k->setBounds(c.withSizeKeepingCentre(c.getWidth(), juce::jmin(c.getHeight(), c.getWidth() + 30)));
        }
    }
    {
        auto a = pRight.reduced(14, 10); const int rowH = 26;
        baseL.setBounds(a.removeFromTop(16));
        auto row = a.removeFromTop(rowH); const int qw = row.getWidth() / 4;
        autoB.setBounds(row.removeFromLeft(qw)); b50.setBounds(row.removeFromLeft(qw)); b60.setBounds(row.removeFromLeft(qw)); manB.setBounds(row);
        a.removeFromTop(6); manual.setBounds(a.removeFromTop(22));
        a.removeFromTop(14); optL.setBounds(a.removeFromTop(16));
        row = a.removeFromTop(rowH); protectB.setBounds(row.removeFromLeft(row.getWidth() / 2 - 3)); row.removeFromLeft(6); linearB.setBounds(row);
    }
}
