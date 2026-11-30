#include "PlosiveEditor.h"

using namespace peq::ui;
namespace pp = fixplosive::params;
using fix::ui::kSignature;

PlosiveEditor::PlosiveEditor(PlosiveProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 940))), savedH(int(p.uiState.getProperty("height", 560))),
      headerCtl(p.apvts, p.undo, p.uiState, pp::kBypass, kSignature), display(p) {
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p);
    lnf.signature = kSignature; setLookAndFeel(&lnf);
    addAndMakeVisible(display);
    struct K { fix::ui::Knob* k; juce::Label* l; const char* name; juce::String id; juce::uint32 col; const char* tip; };
    for (auto [k, l, name, id, col, tip] : {
             K { &sens, &sensL, "SENSITIVITY", pp::kSensitivity, 0xffffc061, "How readily a low-frequency burst counts as a pop. Raise it until every pop is caught (markers), lower it if voice onsets get thinner." },
             K { &strength, &strengthL, "STRENGTH", pp::kStrength, 0xffff7a8a, "How far a pop is lowered (up to 30 dB below its level, down to just above the background)" },
             K { &limit, &limitL, "FREQUENCY LIMIT", pp::kLimit, 0xff8fb8ff, "Upper edge of the band that is lowered during a pop (most pops: 100-250 Hz)" } }) {
        addAndMakeVisible(k); sAtt.push_back(std::make_unique<SA>(p.apvts, id, *k)); k->setTooltip(tip);
        k->setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(col));
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id)))
            k->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
        styleCaption(*l, name); addAndMakeVisible(l);
    }
    styleCaption(modeL, "MODE", 10.5f); addAndMakeVisible(modeL);
    makeSegmented({ &gentleB, &strongB }, kSignature);
    for (auto* b : { &gentleB, &strongB }) addAndMakeVisible(b);
    gentleB.onClick = [this] { setChoice(pp::kMode, 0); }; strongB.onClick = [this] { setChoice(pp::kMode, 1); };
    gentleB.setTooltip("Gentle: 70 % of the reduction, slower recovery - most natural");
    strongB.setTooltip("Strong: full reduction, faster recovery - for hard pops");
    deltaB.setClickingTogglesState(true); deltaB.onColour = kSignature; deltaB.setTooltip("Output removed only: hear just the pops that are taken out");
    deltaAtt = std::make_unique<BA>(p.apvts, pp::kDelta, deltaB); addAndMakeVisible(deltaB);
    addMouseListener(this, true);
    setResizable(true, true); setResizeLimits(820, 500, 2200, 1400);
    restoring = false;
    setSize(juce::jlimit(820, 2200, savedW), juce::jlimit(500, 1400, savedH));
    timerCallback(); startTimerHz(10);
}

PlosiveEditor::~PlosiveEditor() { removeMouseListener(this); setLookAndFeel(nullptr); }
void PlosiveEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

void PlosiveEditor::setChoice(const juce::String& id, int v) {
    auto* p = proc.apvts.getParameter(id); proc.undo.beginNewTransaction();
    p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(float(v))); p->endChangeGesture();
}

void PlosiveEditor::timerCallback() {
    const bool strong = proc.apvts.getRawParameterValue(pp::kMode)->load() > 0.5f;
    gentleB.setToggleState(!strong, juce::dontSendNotification); strongB.setToggleState(strong, juce::dontSendNotification);
    repaint(status);
}

void PlosiveEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Fix Plosive", kSignature);
    for (auto* r : { &pLeft, &pRight }) drawPanel(g, r->toFloat());
    drawStatusBar(g, status);
    const auto sb = status.toFloat();
    g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
    const int lat = proc.getLatencySamples();
    g.drawText(juce::String::formatted("latency %d smp (%.0f ms lookahead)", lat, 1000.0 * lat / proc.currentRate.load()),
               juce::Rectangle<float>(sb.getX() + 12, sb.getY(), 300, sb.getHeight()), juce::Justification::centredLeft);
    g.drawText("pops reduced: " + juce::String(proc.engine.eventCount.load()), juce::Rectangle<float>(sb.getRight() - 220, sb.getY(), 200, sb.getHeight()), juce::Justification::centredRight);
}

void PlosiveEditor::resized() {
    if (!restoring) { proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr); }
    auto r = getLocalBounds();
    header = r.removeFromTop(48); status = r.removeFromBottom(30);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    r.reduce(12, 10);
    display.setBounds(r.removeFromTop(int(r.getHeight() * 0.5f)));
    r.removeFromTop(12);
    pLeft = r.removeFromLeft(int(r.getWidth() * 0.55f)); r.removeFromLeft(10); pRight = r;
    {
        auto a = pLeft.reduced(12, 8); auto k1 = a.removeFromLeft(a.getWidth() / 2), k2 = a;
        sensL.setBounds(k1.removeFromTop(16)); sens.setBounds(k1);
        strengthL.setBounds(k2.removeFromTop(16)); strength.setBounds(k2);
        deltaB.setBounds(sens.getX() + 2, sens.getY() + 2, 28, 28);
    }
    {
        auto a = pRight.reduced(14, 8); auto c1 = a.removeFromLeft(a.getWidth() / 2); a.removeFromLeft(8);
        limitL.setBounds(c1.removeFromTop(16)); limit.setBounds(c1);
        a.removeFromTop(int(a.getHeight() * 0.3f));
        modeL.setBounds(a.removeFromTop(16)); auto row = a.removeFromTop(26);
        gentleB.setBounds(row.removeFromLeft(row.getWidth() / 2)); strongB.setBounds(row);
    }
}
