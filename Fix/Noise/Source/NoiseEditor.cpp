#include "NoiseEditor.h"

using namespace peq::ui;
namespace np = fixnoise::params;
using fix::ui::kSignature;

NoiseEditor::NoiseEditor(NoiseProcessor& p)
    : AudioProcessorEditor(p), proc(p),
      savedW(int(p.uiState.getProperty("width", 980))), savedH(int(p.uiState.getProperty("height", 600))),
      headerCtl(p.apvts, p.undo, p.uiState, np::kBypass, kSignature), display(p) {
    addAndMakeVisible(headerCtl); headerCtl.setPresets(p.presetBank, p);
    lnf.signature = kSignature; setLookAndFeel(&lnf);
    addAndMakeVisible(display);
    struct K { fix::ui::Knob* k; juce::Label* l; const char* name; juce::String id; juce::uint32 col; const char* tip; };
    for (auto [k, l, name, id, col, tip] : {
             K { &reduction, &reductionL, "REDUCTION", np::kReduction, 0xffffc061, "How far the noise is lowered (broadband part). The drawable curve adds or takes away per frequency." },
             K { &tonal, &tonalL, "TONAL REDUCTION", np::kTonal, 0xffff7a8a, "Reduction of steady tones in the noise (hum, whine, fan tones) - can go deeper than the broadband part" },
             K { &threshold, &thresholdL, "THRESHOLD", np::kThreshold, 0xff8fb8ff, "Noise estimate scaled by this: higher catches more noise but touches quiet signal, lower is safer" },
             K { &artifact, &artifactL, "ARTIFACT CONTROL", np::kArtifact, 0xff7fe0c0, "Smoothing against 'musical noise' (twittering residue): higher is smoother, slightly less reduction on fast changes" } }) {
        addAndMakeVisible(k); sAtt.push_back(std::make_unique<SA>(p.apvts, id, *k)); k->setTooltip(tip);
        k->setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(col));
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id)))
            k->setDoubleClickReturnValue(false, prm->convertFrom0to1(prm->getDefaultValue()), juce::ModifierKeys::altModifier);
        styleCaption(*l, name); addAndMakeVisible(l);
    }
    styleCaption(modeL, "NOISE PROFILE", 10.5f); addAndMakeVisible(modeL);
    makeSegmented({ &adaptiveB, &learnedB }, kSignature);
    for (auto* b : { &adaptiveB, &learnedB, &learnB }) addAndMakeVisible(b);
    adaptiveB.onClick = [this] { setChoice(np::kMode, 0); }; learnedB.onClick = [this] { setChoice(np::kMode, 1); };
    adaptiveB.setTooltip("Adaptive: the noise is estimated continuously from the signal (follows slowly changing noise)");
    learnedB.setTooltip("Learned: uses the profile learned with LEARN (best for music and very steady noise)");
    learnB.setClickingTogglesState(true); learnB.setColour(juce::TextButton::buttonOnColourId, colours::reduction);
    learnB.setTooltip("Switch on while a noise-only passage plays, switch off to use it (saved with the session)");
    learnB.onClick = [this] { proc.setLearning(learnB.getToggleState()); };
    deltaB.setClickingTogglesState(true); deltaB.onColour = kSignature; deltaB.setTooltip("Output noise only: hear just what is taken out");
    deltaAtt = std::make_unique<BA>(p.apvts, np::kDelta, deltaB); addAndMakeVisible(deltaB);
    addMouseListener(this, true);
    setResizable(true, true); setResizeLimits(880, 540, 2200, 1400);
    restoring = false;
    setSize(juce::jlimit(880, 2200, savedW), juce::jlimit(540, 1400, savedH));
    timerCallback(); startTimerHz(10);
}

NoiseEditor::~NoiseEditor() { removeMouseListener(this); setLookAndFeel(nullptr); }
void NoiseEditor::mouseDown(const juce::MouseEvent&) { proc.undo.beginNewTransaction(); }

void NoiseEditor::setChoice(const juce::String& id, int v) {
    auto* p = proc.apvts.getParameter(id); proc.undo.beginNewTransaction();
    p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(float(v))); p->endChangeGesture();
}

void NoiseEditor::timerCallback() {
    const bool learned = proc.apvts.getRawParameterValue(np::kMode)->load() > 0.5f;
    adaptiveB.setToggleState(!learned, juce::dontSendNotification); learnedB.setToggleState(learned, juce::dontSendNotification);
    learnB.setToggleState(proc.isLearning(), juce::dontSendNotification);
    repaint(status); repaint(pLeft);
}

void NoiseEditor::paint(juce::Graphics& g) {
    drawPluginBackground(g, getLocalBounds());
    drawHeader(g, header, "Fix Noise", kSignature);
    for (auto* r : { &pLeft, &pMid, &pRight }) drawPanel(g, r->toFloat());
    drawStatusBar(g, status);
    const bool learned = proc.apvts.getRawParameterValue(np::kMode)->load() > 0.5f;
    g.setFont(juce::FontOptions(11.0f)); g.setColour(colours::gridText.brighter(0.3f));
    const juce::String prof = proc.isLearning() ? "learning ..." : (proc.hasProfile() ? "profile stored" : "no profile learned yet");
    g.drawFittedText(prof + (learned && !proc.hasProfile() && !proc.isLearning() ? " - learned mode works adaptively until then" : ""),
                     pLeft.reduced(12, 0).withTop(learnB.getBottom() + 6).withHeight(32), juce::Justification::centredTop, 2);
    const auto sb = status.toFloat();
    g.setColour(colours::gridText.brighter(0.2f)); g.setFont(juce::FontOptions(11.5f));
    const int lat = proc.getLatencySamples();
    g.drawText(juce::String::formatted("latency %d smp (%.0f ms)", lat, 1000.0 * lat / proc.currentRate.load()),
               juce::Rectangle<float>(sb.getX() + 12, sb.getY(), 300, sb.getHeight()), juce::Justification::centredLeft);
    g.drawText(juce::String("noise profile: ") + (learned ? "learned" : "adaptive"), juce::Rectangle<float>(sb.getRight() - 260, sb.getY(), 240, sb.getHeight()), juce::Justification::centredRight);
}

void NoiseEditor::resized() {
    if (!restoring) { proc.uiState.setProperty("width", getWidth(), nullptr); proc.uiState.setProperty("height", getHeight(), nullptr); }
    auto r = getLocalBounds();
    header = r.removeFromTop(48); status = r.removeFromBottom(30);
    headerCtl.setBounds(header.reduced(12, 9).removeFromRight(headerCtl.preferredWidth()));
    r.reduce(12, 10);
    display.setBounds(r.removeFromTop(int(r.getHeight() * 0.56f)));
    r.removeFromTop(12);
    const int w = r.getWidth();
    pLeft = r.removeFromLeft(int(w * 0.26f)); r.removeFromLeft(10); pMid = r.removeFromLeft(int(w * 0.37f)); r.removeFromLeft(10); pRight = r;
    {
        auto a = pLeft.reduced(14, 10);
        modeL.setBounds(a.removeFromTop(16)); a.removeFromTop(6);
        auto m = a.removeFromTop(26).withSizeKeepingCentre(196, 26); adaptiveB.setBounds(m.removeFromLeft(98)); learnedB.setBounds(m);
        a.removeFromTop(12); learnB.setBounds(a.removeFromTop(30).withSizeKeepingCentre(120, 30));
    }
    {
        auto a = pMid.reduced(14, 8); auto c1 = a.removeFromLeft(a.getWidth() / 2), c2 = a;
        reductionL.setBounds(c1.removeFromTop(16)); reduction.setBounds(c1);
        tonalL.setBounds(c2.removeFromTop(16)); tonal.setBounds(c2);
        deltaB.setBounds(reduction.getX() + 2, reduction.getY() + 2, 28, 28);
    }
    {
        auto a = pRight.reduced(14, 8); auto c1 = a.removeFromLeft(a.getWidth() / 2), c2 = a;
        thresholdL.setBounds(c1.removeFromTop(16)); threshold.setBounds(c1);
        artifactL.setBounds(c2.removeFromTop(16)); artifact.setBounds(c2);
    }
}
