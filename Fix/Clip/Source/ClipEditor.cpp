#include "ClipEditor.h"

using namespace peq::ui;
namespace lp = fixclip::params;
using fix::ui::kSignature;

ClipEditor::ClipEditor(ClipProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 940))), savedH(int(p.uiState.getProperty("height", 560))),
      headerCtl(p.apvts, p.undo, p.uiState, lp::kBypass, kSignature), display(p) {
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p);
    lnf.signature = kSignature; setLookAndFeel(&lnf);
    addAndMakeVisible(display);
    struct K { fix::ui::Knob* k; juce::Label* l; const char* name; juce::String id; juce::uint32 col; const char* tip; };
    for (auto [k, l, name, id, col, tip] : {
             K { &threshold, &thresholdL, "THRESHOLD", lp::kThreshold, 0xffffc061, "Manual clip level: every sample at or above it is restored (also soft clipping). Drag the line in the histogram, or switch AUTO on." },
             K { &quality, &qualityL, "QUALITY", lp::kQuality, 0xff8fb8ff, "Iterations of model and restoration (more: better on most material, more CPU)" },
             K { &gain, &gainL, "OUTPUT GAIN", lp::kGain, 0xffff7a8a, "Level after restoration - restored peaks rise above the old clip level" } }) {
        addAndMakeVisible(k); sAtt.push_back(std::make_unique<SA>(p.apvts, id, *k)); k->setTooltip(tip);
        k->setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(col));
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id)))
            k->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
        styleCaption(*l, name); addAndMakeVisible(l);
    }
    for (auto* b : { &autoB, &autoGainB }) { b->setClickingTogglesState(true); b->setColour(juce::TextButton::buttonOnColourId, kSignature); addAndMakeVisible(b); }
    autoB.setTooltip("Auto: finds digital clipping (flat tops at the running peak level) by itself");
    autoGainB.setTooltip("Lowers the output further whenever restored peaks would exceed 0 dBFS (only ever down)");
    autoAtt = std::make_unique<BA>(p.apvts, lp::kAuto, autoB); autoGainAtt = std::make_unique<BA>(p.apvts, lp::kAutoGain, autoGainB);
    deltaB.setClickingTogglesState(true); deltaB.onColour = kSignature; deltaB.setTooltip("Output restored only: hear just what is added back");
    deltaAtt = std::make_unique<BA>(p.apvts, lp::kDelta, deltaB); addAndMakeVisible(deltaB);
    addMouseListener(this, true);
    setResizable(true, true); setResizeLimits(820, 500, 2200, 1400);
    restoring = false;
    setSize(juce::jlimit(820, 2200, savedW), juce::jlimit(500, 1400, savedH));
    timerCallback(); startTimerHz(10);
}

ClipEditor::~ClipEditor() { removeMouseListener(this); setLookAndFeel(nullptr); }
void ClipEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

void ClipEditor::timerCallback() {
    const bool a = proc.apvts.getRawParameterValue(lp::kAuto)->load() > 0.5f;
    threshold.setAlpha(a ? 0.35f : 1.0f); thresholdL.setAlpha(a ? 0.35f : 1.0f);
    repaint(status);
}

void ClipEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Fix Clip", kSignature);
    for (auto* r : { &pLeft, &pRight }) drawPanel(g, r->toFloat());
    drawStatusBar(g, status);
    const auto sb = status.toFloat();
    g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
    const int lat = proc.getLatencySamples();
    g.drawText(juce::String::formatted("latency %d smp (%.0f ms)", lat, 1000.0 * lat / proc.currentRate.load()),
               juce::Rectangle<float>(sb.getX() + 12, sb.getY(), 300, sb.getHeight()), juce::Justification::centredLeft);
    g.drawText(juce::String::formatted("restored peak %.1f dBFS   gain %.1f dB", proc.engine.restoredPeakDb.load(), proc.engine.gainDb.load()),
               juce::Rectangle<float>(sb.getRight() - 360, sb.getY(), 340, sb.getHeight()), juce::Justification::centredRight);
}

void ClipEditor::resized() {
    if (!restoring) { proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr); }
    auto r = getLocalBounds();
    header = r.removeFromTop(48); status = r.removeFromBottom(30);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    r.reduce(12, 10);
    display.setBounds(r.removeFromTop(int(r.getHeight() * 0.5f)));
    r.removeFromTop(12);
    pLeft = r.removeFromLeft(int(r.getWidth() * 0.4f)); r.removeFromLeft(10); pRight = r;
    {
        auto a = pLeft.reduced(12, 8); auto row = a.removeFromBottom(26); a.removeFromBottom(4);
        autoB.setBounds(row.withSizeKeepingCentre(90, 26));
        thresholdL.setBounds(a.removeFromTop(16)); threshold.setBounds(a);
        deltaB.setBounds(threshold.getX() + 2, threshold.getY() + 2, 28, 28);
    }
    {
        auto a = pRight.reduced(14, 8); auto row = a.removeFromBottom(26); a.removeFromBottom(4);
        auto c1 = a.removeFromLeft(a.getWidth() / 2), c2 = a;
        qualityL.setBounds(c1.removeFromTop(16)); quality.setBounds(c1);
        gainL.setBounds(c2.removeFromTop(16)); gain.setBounds(c2);
        autoGainB.setBounds(row.withX(c2.getX()).withWidth(c2.getWidth()).withSizeKeepingCentre(120, 26));
    }
}
