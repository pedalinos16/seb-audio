#include "CrackleEditor.h"

using namespace peq::ui;
namespace kp = fixcrackle::params;
using fix::ui::kSignature;

CrackleEditor::CrackleEditor(CrackleProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 900))), savedH(int(p.uiState.getProperty("height", 540))),
      headerCtl(p.apvts, p.undo, p.uiState, kp::kBypass, kSignature), display(p) {
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p);
    lnf.signature = kSignature; setLookAndFeel(&lnf);
    addAndMakeVisible(display);
    addAndMakeVisible(amount); sAtt.push_back(std::make_unique<SA>(p.apvts, kp::kAmount, amount));
    amount.setColour(juce::Slider::rotarySliderFillColourId, kSignature);
    amount.setTooltip("How readily small events count as crackle. Raise it until the crackle is gone - check with the headphones that only crackle is removed.");
    if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(kp::kAmount))) amount.setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
    styleCaption(amountL, "AMOUNT"); addAndMakeVisible(amountL);
    styleCaption(qualityL, "QUALITY", 10.5f); addAndMakeVisible(qualityL);
    makeSegmented({ &lowB, &medB, &highB }, kSignature);
    for (auto* b : { &lowB, &medB, &highB }) addAndMakeVisible(b);
    lowB.onClick = [this] { setChoice(kp::kQuality, 0); }; medB.onClick = [this] { setChoice(kp::kQuality, 1); }; highB.onClick = [this] { setChoice(kp::kQuality, 2); };
    lowB.setTooltip("One pass - least CPU"); medB.setTooltip("Two passes - the second finds crackle the louder one masked"); highB.setTooltip("Three passes - most thorough, most CPU");
    linkB.setClickingTogglesState(true); linkB.setColour(juce::TextButton::buttonOnColourId, kSignature); linkB.setTooltip("Repair the same positions in both channels");
    linkAtt = std::make_unique<BA>(p.apvts, kp::kLink, linkB); addAndMakeVisible(linkB);
    deltaB.setClickingTogglesState(true); deltaB.onColour = kSignature; deltaB.setTooltip("Output crackle only: hear just what is removed");
    deltaAtt = std::make_unique<BA>(p.apvts, kp::kDelta, deltaB); addAndMakeVisible(deltaB);
    addMouseListener(this, true);
    setResizable(true, true); setResizeLimits(780, 480, 2200, 1400);
    restoring = false;
    setSize(juce::jlimit(780, 2200, savedW), juce::jlimit(480, 1400, savedH));
    timerCallback(); startTimerHz(10);
}

CrackleEditor::~CrackleEditor() { removeMouseListener(this); setLookAndFeel(nullptr); }
void CrackleEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

void CrackleEditor::setChoice(const juce::String& id, int v) {
    auto* p = proc.apvts.getParameter(id); proc.undo.beginNewTransaction();
    p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(float(v))); p->endChangeGesture();
}

void CrackleEditor::timerCallback() {
    const int q = int(proc.apvts.getRawParameterValue(kp::kQuality)->load());
    lowB.setToggleState(q == 0, juce::dontSendNotification); medB.setToggleState(q == 1, juce::dontSendNotification); highB.setToggleState(q == 2, juce::dontSendNotification);
    repaint(status);
}

void CrackleEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Fix Crackle", kSignature);
    for (auto* r : { &pLeft, &pRight }) drawPanel(g, r->toFloat());
    drawStatusBar(g, status);
    const auto sb = status.toFloat();
    g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
    const int lat = proc.getLatencySamples();
    g.drawText(juce::String::formatted("latency %d smp (%.0f ms)", lat, 1000.0 * lat / proc.currentRate.load()),
               juce::Rectangle<float>(sb.getX() + 12, sb.getY(), 300, sb.getHeight()), juce::Justification::centredLeft);
    g.drawText(juce::String::formatted("repaired: %d  (%.0f / s)", proc.engine.totalRepairs(), proc.engine.repairsPerSecond.load()),
               juce::Rectangle<float>(sb.getRight() - 260, sb.getY(), 240, sb.getHeight()), juce::Justification::centredRight);
}

void CrackleEditor::resized() {
    if (!restoring) { proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr); }
    auto r = getLocalBounds();
    header = r.removeFromTop(48); status = r.removeFromBottom(30);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    r.reduce(12, 10);
    display.setBounds(r.removeFromTop(int(r.getHeight() * 0.5f)));
    r.removeFromTop(12);
    pLeft = r.removeFromLeft(int(r.getWidth() * 0.45f)); r.removeFromLeft(10); pRight = r;
    { auto a = pLeft.reduced(12, 8); amountL.setBounds(a.removeFromTop(16)); amount.setBounds(a); deltaB.setBounds(amount.getX() + 2, amount.getY() + 2, 28, 28); }
    {
        auto a = pRight.reduced(18, 14); a.removeFromTop(a.getHeight() / 5);
        qualityL.setBounds(a.removeFromTop(16)); auto row = a.removeFromTop(28); const int w = row.getWidth() / 3;
        lowB.setBounds(row.removeFromLeft(w)); medB.setBounds(row.removeFromLeft(w)); highB.setBounds(row);
        a.removeFromTop(22); linkB.setBounds(a.removeFromTop(26).withSizeKeepingCentre(140, 26));
    }
}
