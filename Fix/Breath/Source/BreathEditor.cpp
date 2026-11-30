#include "BreathEditor.h"

using namespace peq::ui;
namespace bp = fixbreath::params;
using fix::ui::kSignature;

BreathEditor::BreathEditor(BreathProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 940))), savedH(int(p.uiState.getProperty("height", 560))),
      headerCtl(p.apvts, p.undo, p.uiState, bp::kBypass, kSignature), display(p) {
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p);
    lnf.signature = kSignature; setLookAndFeel(&lnf);
    addAndMakeVisible(display);
    struct K { fix::ui::Knob* k; juce::Label* l; const char* name; juce::String id; juce::uint32 col; const char* tip; };
    for (auto [k, l, name, id, col, tip] : {
             K { &gain, &gainL, "BREATH GAIN", bp::kGain, 0xffff7a8a, "Gain mode: every breath is lowered by this amount" },
             K { &target, &targetL, "TARGET LEVEL", bp::kTarget, 0xffffc061, "Target mode: breaths louder than this are brought down to it, quiet ones stay (most natural)" },
             K { &fade, &fadeL, "FADE", bp::kFade, 0xff8fb8ff, "Fade into and out of each breath (5-100 ms)" },
             K { &sens, &sensL, "SENSITIVITY", bp::kSensitivity, 0xff8fb8ff, "How readily quiet unvoiced noise counts as a breath. Raise it if breaths are missed (no marker)." } }) {
        addAndMakeVisible(k); sAtt.push_back(std::make_unique<SA>(p.apvts, id, *k)); k->setTooltip(tip);
        k->setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(col));
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id)))
            k->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
        styleCaption(*l, name); addAndMakeVisible(l);
    }
    styleCaption(modeL, "MODE", 10.5f); addAndMakeVisible(modeL);
    makeSegmented({ &gainB, &targetB }, kSignature);
    for (auto* b : { &gainB, &targetB }) addAndMakeVisible(b);
    gainB.onClick = [this] { setChoice(bp::kMode, 0); }; targetB.onClick = [this] { setChoice(bp::kMode, 1); };
    gainB.setTooltip("Lower every breath by the breath gain"); targetB.setTooltip("Bring breaths down to the target level (only loud breaths are touched)");
    deltaB.setClickingTogglesState(true); deltaB.onColour = kSignature; deltaB.setTooltip("Output removed only: hear just the breaths that are taken out");
    deltaAtt = std::make_unique<BA>(p.apvts, bp::kDelta, deltaB); addAndMakeVisible(deltaB);
    addMouseListener(this, true);
    setResizable(true, true); setResizeLimits(860, 500, 2200, 1400);
    restoring = false;
    setSize(juce::jlimit(860, 2200, savedW), juce::jlimit(500, 1400, savedH));
    timerCallback(); startTimerHz(10);
}

BreathEditor::~BreathEditor() { removeMouseListener(this); setLookAndFeel(nullptr); }
void BreathEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

void BreathEditor::setChoice(const juce::String& id, int v) {
    auto* p = proc.apvts.getParameter(id); proc.undo.beginNewTransaction();
    p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(float(v))); p->endChangeGesture();
}

void BreathEditor::timerCallback() {
    const bool tgt = proc.apvts.getRawParameterValue(bp::kMode)->load() > 0.5f;
    gainB.setToggleState(!tgt, juce::dontSendNotification); targetB.setToggleState(tgt, juce::dontSendNotification);
    gain.setAlpha(tgt ? 0.35f : 1.0f); gainL.setAlpha(tgt ? 0.35f : 1.0f); target.setAlpha(tgt ? 1.0f : 0.35f); targetL.setAlpha(tgt ? 1.0f : 0.35f);
    repaint(status);
}

void BreathEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Fix Breath", kSignature);
    for (auto* r : { &pLeft, &pRight }) drawPanel(g, r->toFloat());
    drawStatusBar(g, status);
    const auto sb = status.toFloat();
    g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
    const int lat = proc.getLatencySamples();
    g.drawText(juce::String::formatted("latency %d smp (%.0f ms lookahead)", lat, 1000.0 * lat / proc.currentRate.load()),
               juce::Rectangle<float>(sb.getX() + 12, sb.getY(), 300, sb.getHeight()), juce::Justification::centredLeft);
    g.drawText("breaths: " + juce::String(proc.engine.breathCount.load()), juce::Rectangle<float>(sb.getRight() - 220, sb.getY(), 200, sb.getHeight()), juce::Justification::centredRight);
}

void BreathEditor::resized() {
    if (!restoring) { proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr); }
    auto r = getLocalBounds();
    header = r.removeFromTop(48); status = r.removeFromBottom(30);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    r.reduce(12, 10);
    display.setBounds(r.removeFromTop(int(r.getHeight() * 0.5f)));
    r.removeFromTop(12);
    pLeft = r.removeFromLeft(int(r.getWidth() * 0.5f)); r.removeFromLeft(10); pRight = r;
    {
        auto a = pLeft.reduced(12, 8);
        auto row = a.removeFromBottom(26); a.removeFromBottom(4);
        auto m = row.withSizeKeepingCentre(220, 26); modeL.setBounds(m.removeFromLeft(56)); gainB.setBounds(m.removeFromLeft(82)); targetB.setBounds(m);
        auto k1 = a.removeFromLeft(a.getWidth() / 2), k2 = a;
        gainL.setBounds(k1.removeFromTop(16)); gain.setBounds(k1);
        targetL.setBounds(k2.removeFromTop(16)); target.setBounds(k2);
        deltaB.setBounds(gain.getX() + 2, gain.getY() + 2, 28, 28);
    }
    {
        auto a = pRight.reduced(14, 8); auto c1 = a.removeFromLeft(a.getWidth() / 2), c2 = a;
        fadeL.setBounds(c1.removeFromTop(16)); fade.setBounds(c1);
        sensL.setBounds(c2.removeFromTop(16)); sens.setBounds(c2);
    }
}
