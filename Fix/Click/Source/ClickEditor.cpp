#include "ClickEditor.h"

using namespace peq::ui;
namespace cp = fixclick::params;
using fix::ui::kSignature;

ClickEditor::ClickEditor(ClickProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 940))), savedH(int(p.uiState.getProperty("height", 560))),
      headerCtl(p.apvts, p.undo, p.uiState, cp::kBypass, kSignature), display(p) {
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p);
    lnf.signature = kSignature; setLookAndFeel(&lnf);
    addAndMakeVisible(display);
    struct K { fix::ui::Knob* k; juce::Label* l; const char* name; juce::String id; juce::uint32 col; const char* tip; };
    for (auto [k, l, name, id, col, tip] : {
             K { &sens, &sensL, "SENSITIVITY", cp::kSensitivity, 0xffffc061, "How readily something counts as a click. Too high can touch sharp transients of the music." },
             K { &widen, &widenL, "CLICK WIDENING", cp::kWiden, 0xff8fb8ff, "Extends the repaired area around each click - for clicks and smacks with a decaying tail" },
             K { &skew, &skewL, "FREQUENCY SKEW", cp::kSkew, 0xff8fb8ff, "Negative: low, wide clicks (vinyl) - longer clicks allowed, more sensitive. Positive: sharp mid / high clicks (Clicks mode)" } }) {
        addAndMakeVisible(k); sAtt.push_back(std::make_unique<SA>(p.apvts, id, *k)); k->setTooltip(tip);
        k->setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(col));
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id)))
            k->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
        styleCaption(*l, name); addAndMakeVisible(l);
    }
    styleCaption(modeL, "MODE", 10.5f); addAndMakeVisible(modeL);
    makeSegmented({ &clicksB, &mouthB }, kSignature);
    for (auto* b : { &clicksB, &mouthB }) addAndMakeVisible(b);
    clicksB.onClick = [this] { setChoice(cp::kMode, 0); }; mouthB.onClick = [this] { setChoice(cp::kMode, 1); };
    clicksB.setTooltip("Clicks: digital clicks, edit clicks, vinyl clicks - repaired by interpolation from both sides");
    mouthB.setTooltip("Mouth clicks: lip smacks and saliva clicks in vocals - only the high band is repaired, the voice stays");
    linkB.setClickingTogglesState(true); linkB.setColour(juce::TextButton::buttonOnColourId, kSignature); linkB.setTooltip("Repair the same positions in both channels");
    linkAtt = std::make_unique<BA>(p.apvts, cp::kLink, linkB); addAndMakeVisible(linkB);
    deltaB.setClickingTogglesState(true); deltaB.onColour = kSignature; deltaB.setTooltip("Output clicks only: hear just what is removed");
    deltaAtt = std::make_unique<BA>(p.apvts, cp::kDelta, deltaB); addAndMakeVisible(deltaB);
    addMouseListener(this, true);
    setResizable(true, true); setResizeLimits(820, 500, 2200, 1400);
    restoring = false;
    setSize(juce::jlimit(820, 2200, savedW), juce::jlimit(500, 1400, savedH));
    timerCallback(); startTimerHz(10);
}

ClickEditor::~ClickEditor() { removeMouseListener(this); setLookAndFeel(nullptr); }
void ClickEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

void ClickEditor::setChoice(const juce::String& id, int v) {
    auto* p = proc.apvts.getParameter(id); proc.undo.beginNewTransaction();
    p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(float(v))); p->endChangeGesture();
}

void ClickEditor::timerCallback() {
    const bool mouth = proc.apvts.getRawParameterValue(cp::kMode)->load() > 0.5f;
    clicksB.setToggleState(!mouth, juce::dontSendNotification); mouthB.setToggleState(mouth, juce::dontSendNotification);
    skew.setAlpha(mouth ? 0.35f : 1.0f); skewL.setAlpha(mouth ? 0.35f : 1.0f);
    repaint(status);
}

void ClickEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Fix Click", kSignature);
    for (auto* r : { &pLeft, &pRight }) drawPanel(g, r->toFloat());
    drawStatusBar(g, status);
    const auto sb = status.toFloat();
    g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
    const int lat = proc.getLatencySamples();
    g.drawText(juce::String::formatted("latency %d smp (%.0f ms)", lat, 1000.0 * lat / proc.currentRate.load()),
               juce::Rectangle<float>(sb.getX() + 12, sb.getY(), 300, sb.getHeight()), juce::Justification::centredLeft);
    g.drawText(juce::String::formatted("repairs: %d  (%.1f / s)", proc.engine.totalRepairs.load(), proc.engine.repairsPerSecond.load()),
               juce::Rectangle<float>(sb.getRight() - 260, sb.getY(), 240, sb.getHeight()), juce::Justification::centredRight);
}

void ClickEditor::resized() {
    if (!restoring) { proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr); }
    auto r = getLocalBounds();
    header = r.removeFromTop(48); status = r.removeFromBottom(30);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    r.reduce(12, 10);
    display.setBounds(r.removeFromTop(int(r.getHeight() * 0.5f)));
    r.removeFromTop(12);
    pLeft = r.removeFromLeft(int(r.getWidth() * 0.42f)); r.removeFromLeft(10); pRight = r;
    {
        auto a = pLeft.reduced(12, 8);
        auto row = a.removeFromBottom(26); a.removeFromBottom(4);
        auto m = row.withSizeKeepingCentre(260, 26); modeL.setBounds(m.removeFromLeft(50)); clicksB.setBounds(m.removeFromLeft(90)); mouthB.setBounds(m);
        sensL.setBounds(a.removeFromTop(16)); sens.setBounds(a);
        deltaB.setBounds(sens.getX() + 2, sens.getY() + 2, 28, 28);
    }
    {
        auto a = pRight.reduced(14, 8);
        auto row = a.removeFromBottom(26); a.removeFromBottom(4); linkB.setBounds(row.withSizeKeepingCentre(140, 26));
        auto c1 = a.removeFromLeft(a.getWidth() / 2), c2 = a;
        widenL.setBounds(c1.removeFromTop(16)); widen.setBounds(c1);
        skewL.setBounds(c2.removeFromTop(16)); skew.setBounds(c2);
    }
}
