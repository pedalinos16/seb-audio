#include "BandPanel.h"
#include "PeqLookAndFeel.h"
#include "../Parameters.h"

namespace peq::ui {

// ---------------------------------------------------------------- type icons
TypeIconButton::TypeIconButton(int t) : juce::Button(params::kTypeNames[t]), type(t) {
    setTooltip(params::kTypeNames[t]);
    setClickingTogglesState(false);
}

void TypeIconButton::paintButton(juce::Graphics& g, bool over, bool down) {
    auto r = getLocalBounds().toFloat().reduced(1.5f);
    const bool sel = getToggleState();
    g.setColour(sel ? accent.withAlpha(0.22f) : (over ? colours::grid.brighter(0.1f) : colours::grid.withAlpha(0.5f)));
    g.fillRoundedRectangle(r, 4.0f);
    if (sel) { g.setColour(accent.withAlpha(0.8f)); g.drawRoundedRectangle(r, 4.0f, 1.0f); }
    auto a = r.reduced(4.0f, 5.0f);
    const float x0 = a.getX(), x1 = a.getRight(), w = a.getWidth(), yc = a.getCentreY(), yt = a.getY(), yb = a.getBottom();
    juce::Path p;
    auto smoothStep = [](float t) { t = juce::jlimit(0.0f, 1.0f, t); return t * t * (3 - 2 * t); };
    const int N = 24;
    for (int i = 0; i <= N; ++i) {
        const float t = float(i) / N, x = x0 + t * w;
        float y = yc;
        switch (type) {
        case 0: y = yc - (yc - yt) * std::exp(-std::pow((t - 0.5f) / 0.16f, 2.0f)); break;        // bell
        case 1: y = yc - (yc - yt) * 0.8f * (1 - smoothStep((t - 0.25f) / 0.4f)); break;            // low shelf
        case 2: y = yc - (yc - yt) * 0.8f * smoothStep((t - 0.35f) / 0.4f); break;                  // high shelf
        case 3: y = yc + (yb - yc) * (1 - smoothStep(t / 0.45f)); break;                              // low cut
        case 4: y = yc + (yb - yc) * smoothStep((t - 0.55f) / 0.45f); break;                          // high cut
        case 5: y = yc + (yb - yc) * std::exp(-std::pow((t - 0.5f) / 0.06f, 2.0f)); break;          // notch
        case 6: y = yb - (yb - yt) * 0.85f * std::exp(-std::pow((t - 0.5f) / 0.2f, 2.0f)); break;   // band pass
        case 7: y = yc + (yb - yt) * 0.35f * (1 - 2 * smoothStep((t - 0.2f) / 0.6f)); break;        // tilt
        default: break;
        }
        if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
    }
    g.setColour(sel ? accent : colours::curve.withAlpha(over || down ? 0.95f : 0.7f));
    g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::ignoreUnused(x1);
}

// ---------------------------------------------------------------- panel
BandPanel::BandPanel(juce::AudioProcessorValueTreeState& s) : state(s) {
    for (auto* sl : { &freq, &gain, &q, &range, &thr, &atk, &rel, &knee }) {
        sl->setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        sl->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 16);
        sl->setColour(juce::Slider::textBoxTextColourId, colours::curve);
        addAndMakeVisible(sl);
    }
    for (auto* b : { &dyn, &autoThr, &sc, &on }) { b->setClickingTogglesState(true); addAndMakeVisible(b); }
    int i = 0;
    for (auto* l : { &freqL, &gainL, &qL, &rangeL, &thrL, &atkL, &relL, &kneeL }) {
        l->setText(juce::StringArray { "FREQ", "GAIN", "Q", "RANGE", "THRESHOLD", "ATTACK", "RELEASE", "KNEE" }[i++], juce::dontSendNotification);
        l->setJustificationType(juce::Justification::centred);
        l->setFont(juce::FontOptions(10.0f, juce::Font::bold).withKerningFactor(0.12f)); l->setColour(juce::Label::textColourId, colours::gridText.brighter(0.25f));
        addAndMakeVisible(l);
    }
    for (int t = 0; t < 8; ++t) {
        auto* b = typeButtons.add(new TypeIconButton(t));
        b->onClick = [this, t] { setParam("type", float(t)); };
        addAndMakeVisible(b);
    }
    slope.addItemList(params::kSlopeNames, 1); place.addItemList(params::kPlaceNames, 1);
    addAndMakeVisible(slope); addAndMakeVisible(place);
    title.setFont(juce::FontOptions(13.0f, juce::Font::bold).withKerningFactor(0.1f)); addAndMakeVisible(title);
    dyn.onClick = [this] { dynOpen = dyn.getToggleState(); if (onLayoutChange) onLayoutChange(); };
    freq.setTooltip("Frequency of the band. Drag up/down; click the value below to type it");
    gain.setTooltip("Boost or cut of the band in dB");
    q.setTooltip("Q: width of the band. Higher = narrower");
    slope.setTooltip("Steepness of cut and shelf filters in dB per octave");
    place.setTooltip("Where the band works: both channels, left or right only, mid or side only");
    dyn.setTooltip("Dynamic EQ: the band only cuts or boosts when the level in its range crosses the threshold");
    on.setTooltip("Band on / off (the band keeps its settings)");
    range.setTooltip("Dynamic range: the most the band moves away from its static gain");
    thr.setTooltip("Threshold: level in the band's range where the dynamic action starts");
    autoThr.setTooltip("Auto threshold: follows the average level in the band's range, so the band only reacts to peaks");
    sc.setTooltip("Sidechain: the dynamic band reacts to the sidechain input instead of the signal itself");
    atk.setTooltip("Attack: how fast the band reacts when the level rises");
    rel.setTooltip("Release: how fast the band returns when the level falls");
    knee.setTooltip("Knee: how gradually the dynamic action starts around the threshold");
    soloB.setClickingTogglesState(true);
    soloB.setTooltip("Solo: hear only the frequency range this band acts on (also: Alt+Shift+click and hold the band dot)");
    soloB.onClick = [this] { if (onSolo) onSolo(soloB.getToggleState() ? band : -1); };
    addAndMakeVisible(soloB);
    setSize(560, preferredHeight());
    setVisible(false);
}

BandPanel::~BandPanel() { setBand(-1); }

int BandPanel::preferredHeight() const { return dynOpen ? 186 : 104; }

void BandPanel::setParam(const char* what, float v) {
    if (band < 0) return;
    if (auto* p = state.getParameter(params::id(band, what))) {
        p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(v)); p->endChangeGesture();
    }
}

void BandPanel::parameterChanged(const juce::String&, float) {
    juce::Component::SafePointer<BandPanel> safe(this);
    juce::MessageManager::callAsync([safe] { if (safe) safe->refreshTypeButtons(); });
}

void BandPanel::refreshTypeButtons() {
    if (band < 0) return;
    const int t = int(state.getRawParameterValue(params::id(band, "type"))->load());
    for (int i = 0; i < typeButtons.size(); ++i) typeButtons[i]->setToggleState(i == t, juce::dontSendNotification);
    const bool cutOrShelf = t != 0 && t != 5 && t != 6;
    slope.setEnabled(cutOrShelf);
    const bool g = t == 0 || t == 1 || t == 2 || t == 7;
    gain.setEnabled(g);
    for (auto* c : std::initializer_list<juce::Component*> { &range, &thr, &atk, &rel, &knee, &autoThr, &sc })
        c->setEnabled(g && dyn.getToggleState());
    thr.setEnabled(g && dyn.getToggleState() && !autoThr.getToggleState());
    repaint();
}

void BandPanel::setBand(int b) {
    if (b == band) return;
    if (band >= 0) {
        state.removeParameterListener(params::id(band, "type"), this);
        state.removeParameterListener(params::id(band, "dyn"), this);
        state.removeParameterListener(params::id(band, "auto"), this);
    }
    fa.reset(); ga.reset(); qa.reset(); sa.reset(); pa.reset(); oa.reset();
    rangeA.reset(); thrA.reset(); atkA.reset(); relA.reset(); kneeA.reset(); dynA.reset(); autoA.reset(); scA.reset();
    band = b;
    if (b < 0) { setVisible(false); return; }
    fa = attachKnob(state, params::id(b, "freq"), freq);
    freq.textFromValueFunction = [](double v) { return params::freqToText(float(v)); };
    freq.valueFromTextFunction = [](const juce::String& t) { return double(params::textToFreq(t)); };
    freq.updateText();
    ga = attachKnob(state, params::id(b, "gain"), gain);
    qa = attachKnob(state, params::id(b, "q"), q);
    sa = std::make_unique<CA>(state, params::id(b, "slope"), slope);
    pa = std::make_unique<CA>(state, params::id(b, "place"), place);
    oa = std::make_unique<BA>(state, params::id(b, "on"), on);
    rangeA = attachKnob(state, params::id(b, "range"), range);
    thrA = attachKnob(state, params::id(b, "thr"), thr);
    atkA = attachKnob(state, params::id(b, "atk"), atk);
    relA = attachKnob(state, params::id(b, "rel"), rel);
    kneeA = attachKnob(state, params::id(b, "knee"), knee);
    dynA = std::make_unique<BA>(state, params::id(b, "dyn"), dyn);
    autoA = std::make_unique<BA>(state, params::id(b, "auto"), autoThr);
    scA = std::make_unique<BA>(state, params::id(b, "sc"), sc);
    state.addParameterListener(params::id(b, "type"), this);
    state.addParameterListener(params::id(b, "dyn"), this);
    state.addParameterListener(params::id(b, "auto"), this);
    title.setText("BAND " + juce::String(b + 1), juce::dontSendNotification);
    const auto c = colours::band(b);
    title.setColour(juce::Label::textColourId, c);
    for (auto* sl : { &freq, &gain, &q, &range, &thr, &atk, &rel, &knee }) sl->setColour(juce::Slider::rotarySliderFillColourId, c);
    for (auto* tb : typeButtons) tb->accent = c;
    for (auto* bt : { &on, &dyn, &autoThr, &sc, &soloB }) bt->setColour(juce::TextButton::buttonOnColourId, c.withAlpha(0.55f));
    refreshSolo();
    const bool wasOpen = dynOpen;
    dynOpen = dyn.getToggleState();
    refreshTypeButtons();
    setVisible(true);
    if (wasOpen != dynOpen && onLayoutChange) onLayoutChange();
    resized();
}

void BandPanel::refreshSolo() {
    const bool s = band >= 0 && getSolo && getSolo() == band;
    if (soloB.getToggleState() != s) soloB.setToggleState(s, juce::dontSendNotification);
}

void BandPanel::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xf2262a33), 0, 0, juce::Colour(0xf2181b21), 0, r.getBottom(), false));
    g.fillRoundedRectangle(r, 10.0f);
    const auto c = band >= 0 ? colours::band(band) : colours::grid;
    g.setGradientFill(juce::ColourGradient(c.withAlpha(0.16f), 0, 0, c.withAlpha(0.0f), 0, 36, false));
    g.fillRoundedRectangle(r.withHeight(36), 10.0f);
    g.setColour(c.withAlpha(0.55f)); g.drawHorizontalLine(0, 14.0f, r.getRight() - 14.0f);
    g.setColour(juce::Colours::white.withAlpha(0.08f)); g.drawRoundedRectangle(r.reduced(0.5f), 10.0f, 1.0f);
    if (dynOpen) {
        g.setColour(colours::grid);
        g.drawHorizontalLine(100, 12.0f, float(getWidth() - 12));
    }
}

void BandPanel::resized() {
    auto r = getLocalBounds().reduced(10, 8);
    auto row1 = r.removeFromTop(88);
    // left: title, on, type icons
    auto left = row1.removeFromLeft(150);
    auto head = left.removeFromTop(22);
    on.setBounds(head.removeFromRight(40)); head.removeFromRight(4); soloB.setBounds(head.removeFromRight(26)); title.setBounds(head);
    left.removeFromTop(6);
    const int bw = left.getWidth() / 4, bh = 26;
    for (int i = 0; i < typeButtons.size(); ++i)
        typeButtons[i]->setBounds(left.getX() + (i % 4) * bw, left.getY() + (i / 4) * (bh + 4), bw - 2, bh);
    row1.removeFromLeft(10);
    auto combos = row1.removeFromLeft(110).withSizeKeepingCentre(110, 82);
    slope.setBounds(combos.removeFromTop(24)); combos.removeFromTop(5);
    place.setBounds(combos.removeFromTop(24)); combos.removeFromTop(5);
    dyn.setBounds(combos.removeFromTop(24));
    row1.removeFromLeft(10);
    const int w = row1.getWidth() / 3;
    juce::Component* knobs[] = { &freq, &gain, &q }; juce::Component* labels[] = { &freqL, &gainL, &qL };
    for (int i = 0; i < 3; ++i) { auto c = row1.removeFromLeft(w); labels[i]->setBounds(c.removeFromTop(12)); knobs[i]->setBounds(c); }

    const bool vis = dynOpen;
    for (auto* c : std::initializer_list<juce::Component*> { &range, &thr, &atk, &rel, &knee, &rangeL, &thrL, &atkL, &relL, &kneeL, &autoThr, &sc })
        c->setVisible(vis);
    if (!vis) return;
    r.removeFromTop(10);
    auto row2 = r;
    auto btns = row2.removeFromLeft(150).withSizeKeepingCentre(150, 52);
    autoThr.setBounds(btns.removeFromTop(24).removeFromLeft(70));
    btns.removeFromTop(4); sc.setBounds(btns.removeFromTop(24).removeFromLeft(110));
    row2.removeFromLeft(10);
    const int dw = row2.getWidth() / 5;
    juce::Component* dk[] = { &range, &thr, &atk, &rel, &knee }; juce::Component* dl[] = { &rangeL, &thrL, &atkL, &relL, &kneeL };
    for (int i = 0; i < 5; ++i) { auto c = row2.removeFromLeft(dw); dl[i]->setBounds(c.removeFromTop(12)); dk[i]->setBounds(c); }
}
} // namespace peq::ui
