#include <map>
// State save/restore test using the real PeqProcessor (JUCE).
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "../Source/PluginProcessor.h"
#include "../Source/gui/EqCurveView.h"
#include "../Source/gui/AssistPanel.h"
#include "../Source/gui/PeqLookAndFeel.h"
#include <cmath>

static void setP(PeqProcessor& p, const juce::String& id, float v) {
    auto* prm = p.apvts.getParameter(id); prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
static float getP(PeqProcessor& p, const juce::String& id) {
    auto* prm = p.apvts.getParameter(id); return prm->convertFrom0to1(prm->getValue());
}

TEST_CASE("State round trip incl. GUI size", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    PeqProcessor a;
    setP(a, peq::params::id(2, "on"), 1); setP(a, peq::params::id(2, "type"), 4);
    setP(a, peq::params::id(2, "freq"), 3456); setP(a, peq::params::id(2, "gain"), -7.5f);
    setP(a, peq::params::id(2, "q"), 3.3f); setP(a, peq::params::id(2, "slope"), 5); setP(a, peq::params::id(2, "place"), 3);
    setP(a, peq::params::kOutGain, 4.0f);
    a.uiState.setProperty("width", 1234, nullptr); a.uiState.setProperty("height", 777, nullptr);
    a.uiState.setProperty("dbRange", 30, nullptr); a.uiState.setProperty("used2", true, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);

    PeqProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(getP(b, peq::params::id(2, "on")) == 1);
    CHECK(getP(b, peq::params::id(2, "type")) == 4);
    CHECK(std::abs(getP(b, peq::params::id(2, "freq")) - 3456) < 0.5f);
    CHECK(std::abs(getP(b, peq::params::id(2, "gain")) + 7.5f) < 1e-3f);
    CHECK(std::abs(getP(b, peq::params::id(2, "q")) - 3.3f) < 1e-3f);
    CHECK(getP(b, peq::params::id(2, "slope")) == 5);
    CHECK(getP(b, peq::params::id(2, "place")) == 3);
    CHECK(std::abs(getP(b, peq::params::kOutGain) - 4.0f) < 1e-3f);
    CHECK(int(b.uiState.getProperty("width")) == 1234);
    CHECK(int(b.uiState.getProperty("height")) == 777);
    CHECK(int(b.uiState.getProperty("dbRange")) == 30);
    CHECK(bool(b.uiState.getProperty("used2")));
}

TEST_CASE("Value-to-text formatting", "[state]") {
    PeqProcessor a;
    CHECK(a.apvts.getParameter(peq::params::id(0, "freq"))->getName(64) == "Band 1 Freq");
    CHECK(peq::params::freqToText(1500.0f) == "1.50 kHz");
    CHECK(peq::params::freqToText(250.0f) == "250 Hz");
    CHECK(peq::params::gainToText(3.0f) == "+3.0 dB");
}

TEST_CASE("Editor renders with a soloed band (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    PeqProcessor a; a.prepareToPlay(48000, 512);
    setP(a, peq::params::id(0, "on"), 1); setP(a, peq::params::id(0, "type"), 0); setP(a, peq::params::id(0, "freq"), 900); setP(a, peq::params::id(0, "gain"), 6); setP(a, peq::params::id(0, "q"), 2);
    setP(a, peq::params::id(1, "on"), 1); setP(a, peq::params::id(1, "type"), 3); setP(a, peq::params::id(1, "freq"), 60);
    a.soloBand = 0;
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor()); ed->setSize(1000, 620);
    std::function<peq::ui::EqCurveView*(juce::Component*)> find = [&](juce::Component* c) -> peq::ui::EqCurveView* {
        if (auto* v = dynamic_cast<peq::ui::EqCurveView*>(c)) return v;
        for (auto* ch : c->getChildren()) if (auto* v = find(ch)) return v;
        return nullptr; };
    if (auto* v = find(ed.get())) { v->selectBand(0); v->hoverBand(1); }
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; juce::Random rng(3);
    for (int k = 0; k < 200; ++k) { for (int i = 0; i < 512; ++i) { const float v = 0.2f * (rng.nextFloat() * 2 - 1); buf.setSample(0, i, v); buf.setSample(1, i, v); }
        a.processBlock(buf, mid); if (k % 8 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(20); }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    if (auto* path = std::getenv("PEQ_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
}

TEST_CASE("Factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    PeqProcessor a;
    const auto probs = a.presetBank.problems(a);
    for (auto& x : probs) UNSCOPED_INFO(x.toStdString());
    CHECK(probs.isEmpty());
    CHECK(a.getNumPrograms() > 5);
    for (int i = 1; i < a.getNumPrograms(); ++i) {
        REQUIRE(a.presetBank.apply(a, i));
        std::map<juce::String, float> last;   // later entries override earlier ones
        for (auto& [id, v] : a.presetBank.presets[size_t(i - 1)].values) last[id] = v;
        for (auto& [id, v] : last) {
            auto* r = dynamic_cast<juce::RangedAudioParameter*>(a.apvts.getParameter(id));
            const float got = r->convertFrom0to1(r->getValue());
            const auto& rg = r->getNormalisableRange();
            CHECK(std::abs(got - rg.snapToLegalValue(v)) <= 0.02f * std::max(1.0f, std::abs(v)));
        }
    }
    a.presetBank.apply(a, 0);   // Default = every parameter at its default
    for (auto* prm : a.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(prm)) CHECK(std::abs(r->getValue() - r->getDefaultValue()) < 1e-5f);
    CHECK(a.getProgramName(0) == "Default");
}

int main(int argc, char** argv) { return Catch::Session().run(argc, argv); }

TEST_CASE("Mixing Assist panel: proposals, ghosts and ADD (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    PeqProcessor a; a.prepareToPlay(48000, 512);
    a.uiState.setProperty("assistOpen", true, nullptr);
    a.uiState.setProperty("assistSource", 0, nullptr);   // lead vocal (male)
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor()); ed->setSize(1200, 640);
    std::function<peq::ui::AssistPanel*(juce::Component*)> find = [&](juce::Component* c) -> peq::ui::AssistPanel* {
        if (auto* v = dynamic_cast<peq::ui::AssistPanel*>(c)) return v;
        for (auto* ch : c->getChildren()) if (auto* v = find(ch)) return v;
        return nullptr; };
    auto* panel = find(ed.get());
    REQUIRE(panel != nullptr);
    CHECK(panel->isVisible());
    // a "voice": harmonic tone gliding 110 ... 220 Hz, a nasal resonance at 1.1 kHz, some noise
    std::vector<float> x(size_t(48000 * 14)); juce::Random rng(5); double ph = 0;
    double z1 = 0, z2 = 0; const double w = 2 * juce::MathConstants<double>::pi * 1100.0 / 48000.0, A = std::pow(10.0, 10.0 / 40.0), al = std::sin(w) / (2 * 10.0);
    const double a0 = 1 + al / A, b0 = (1 + al * A) / a0, b1 = -2 * std::cos(w) / a0, b2 = (1 - al * A) / a0, a1 = b1, a2 = (1 - al / A) / a0;
    double mz1 = 0, mz2 = 0; const double mw = 2 * juce::MathConstants<double>::pi * 260.0 / 48000.0, mA = std::pow(10.0, 7.0 / 40.0), mal = std::sin(mw) / 2.0;
    const double ma0 = 1 + mal / mA, mb0 = (1 + mal * mA) / ma0, mb1 = -2 * std::cos(mw) / ma0, mb2 = (1 - mal * mA) / ma0, ma1 = mb1, ma2 = (1 - mal / mA) / ma0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = double(i) / 48000.0, f0 = 110.0 * std::pow(2.0, 0.5 + 0.5 * std::sin(2 * juce::MathConstants<double>::pi * 0.15 * t));
        ph += f0 / 48000.0; double v = 0; for (int k = 1; k <= 24; ++k) v += std::sin(2 * juce::MathConstants<double>::pi * k * ph) / std::sqrt(double(k));
        const double in = 0.08 * v + 0.02 * (rng.nextFloat() * 2 - 1) + 0.01 * std::sin(2 * juce::MathConstants<double>::pi * 38.0 * t);   // + rumble
        const double y = b0 * in + z1; z1 = b1 * in - a1 * y + z2; z2 = b2 * in - a2 * y;
        const double m = mb0 * y + mz1; mz1 = mb1 * y - ma1 * m + mz2; mz2 = mb2 * y - ma2 * m; x[i] = float(m);   // + muddy low mids
    }
    panel->learnFromForTest(x.data(), int(x.size()), 48000.0);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    std::function<void(juce::Component*, std::vector<peq::ui::SuggestionRow*>&)> rowsOf = [&](juce::Component* c, std::vector<peq::ui::SuggestionRow*>& out) {
        if (auto* r = dynamic_cast<peq::ui::SuggestionRow*>(c)) out.push_back(r);
        for (auto* ch : c->getChildren()) rowsOf(ch, out); };
    std::vector<peq::ui::SuggestionRow*> rows; rowsOf(panel, rows);
    REQUIRE(rows.size() >= 2);
    if (auto* path = std::getenv("PEQ_ASSIST_SNAPSHOT")) {   // proposals + ghost bands, before anything is added
        auto shot = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(shot, os);
    }
    // ADD on the first proposal creates a band
    for (auto* ch : rows[0]->getChildren()) if (auto* b = dynamic_cast<juce::TextButton*>(ch)) b->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    bool anyOn = false;
    for (int b = 0; b < peq::params::kNumBands; ++b) anyOn |= a.apvts.getRawParameterValue(peq::params::id(b, "on"))->load() > 0.5f;
    CHECK(anyOn);
    CHECK(ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f).isValid());
}

TEST_CASE("Mixing Assist list scrolls instead of hiding proposals", "[gui][assist]") {
    juce::ScopedJuceInitialiser_GUI init;
    PeqProcessor a; a.prepareToPlay(48000, 512);
    a.uiState.setProperty("assistOpen", true, nullptr);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor()); ed->setSize(1200, 640);
    std::function<peq::ui::AssistPanel*(juce::Component*)> find = [&](juce::Component* c) -> peq::ui::AssistPanel* {
        if (auto* v = dynamic_cast<peq::ui::AssistPanel*>(c)) return v;
        for (auto* ch : c->getChildren()) if (auto* v = find(ch)) return v;
        return nullptr; };
    auto* panel = find(ed.get());
    REQUIRE(panel != nullptr);
    std::vector<peq::assist::Suggestion> six;
    for (int i = 0; i < 6; ++i) {
        peq::assist::Suggestion sg; sg.freq = 200.0f * float(i + 1); sg.gainDb = -3.0f; sg.q = 2.0f; sg.title = "Proposal " + std::to_string(i + 1);
        sg.reason = "A long reason that needs more than one line in the panel so that six proposals cannot fit at full length.";
        six.push_back(sg);
    }
    panel->showSuggestionsForTest(six);
    auto& list = panel->listForTest();
    std::vector<juce::Component*> rows;
    for (auto* ch : list.getViewedComponent()->getChildren()) if (dynamic_cast<peq::ui::SuggestionRow*>(ch)) rows.push_back(ch);
    REQUIRE(rows.size() == 6);
    for (auto* r : rows) CHECK(r->isVisible());                      // nothing is hidden any more
    // short panel: the list scrolls, and the last proposal can be scrolled into view
    panel->setSize(peq::ui::AssistPanel::kWidth, 420);
    CHECK(list.scrolls());
    if (auto* path = std::getenv("PEQ_ASSIST_SCROLL_SNAPSHOT")) {   // the short panel with its scroll bar
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f);
        juce::PNGImageFormat().writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds(), true, 1.0f), os);
    }
    CHECK_FALSE(list.getViewArea().contains(rows.back()->getBounds()));
    list.setViewPosition(0, list.getViewedComponent()->getHeight());
    CHECK(list.getViewArea().contains(rows.back()->getBounds()));
    for (auto* r : rows) CHECK(r->isVisible());
    // tall panel: everything fits, no scrolling
    panel->setSize(peq::ui::AssistPanel::kWidth, 1400);
    CHECK_FALSE(list.scrolls());
    CHECK(list.getViewArea().contains(rows.back()->getBounds()));
}

TEST_CASE("Uniform knob behaviour and hover help", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    PeqProcessor a;
    // value box: double-click types, Alt+click = parameter default; no value box: double-click resets too
    juce::Slider withBox(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
    auto att = peq::ui::attachKnob(a.apvts, peq::params::id(0, "freq"), withBox);
    auto* prm = dynamic_cast<juce::RangedAudioParameter*>(a.apvts.getParameter(peq::params::id(0, "freq")));
    CHECK_FALSE(withBox.isDoubleClickReturnEnabled());
    CHECK(withBox.getDoubleClickReturnValue() == Catch::Approx(prm->convertFrom0to1(prm->getDefaultValue())));
    juce::Slider bar(juce::Slider::LinearBar, juce::Slider::NoTextBox);
    peq::ui::polishKnob(bar, nullptr, 0.0);
    CHECK(bar.isDoubleClickReturnEnabled());
    // Alt/Option+click really resets: value-box sliders that type on double-click themselves (ValueSlider, the plug-ins'
    // Knob classes) keep the reset on; a double-click there types and does not reset
    {
        peq::ui::ValueSlider vs(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
        auto att2 = peq::ui::attachKnob(a.apvts, peq::params::id(1, "freq"), vs);
        vs.setBounds(0, 0, 80, 100);
        CHECK(vs.isDoubleClickReturnEnabled());
        const double def = vs.getDoubleClickReturnValue();
        const auto src = juce::Desktop::getInstance().getMainMouseSource();
        const auto c = vs.getLocalBounds().getCentre().toFloat();
        auto ev = [&](juce::ModifierKeys m) { return juce::MouseEvent(src, c, m, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &vs, &vs, juce::Time::getCurrentTime(),
                                                                       c, juce::Time::getCurrentTime(), 1, false); };
        vs.setValue(vs.getMaximum(), juce::sendNotificationSync);
        const auto alt = ev(juce::ModifierKeys(juce::ModifierKeys::altModifier | juce::ModifierKeys::leftButtonModifier));
        vs.mouseDown(alt); vs.mouseUp(alt);
        CHECK(vs.getValue() == Catch::Approx(def));
        vs.setValue(vs.getMaximum(), juce::sendNotificationSync);
        vs.mouseDoubleClick(ev(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        CHECK(vs.getValue() == Catch::Approx(vs.getMaximum()));   // typed, not reset
        vs.hideTextBox(true);
        // a plain click (no Alt) does not reset
        vs.setValue(vs.getMaximum(), juce::sendNotificationSync);
        const auto plain = ev(juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier));
        vs.mouseDown(plain); vs.mouseUp(plain);
        CHECK(vs.getValue() == Catch::Approx(vs.getMaximum()));
    }
    // help bubble text: own tooltip + the shared usage line; switched off -> nothing
    withBox.setTooltip("Frequency of the band");
    peq::ui::HelpTooltipWindow tips(nullptr);
    const bool was = peq::ui::help::enabled();
    peq::ui::help::setEnabled(true);
    // (JUCE returns the own text only while the host app is in front; in this test the parameter name stands in)
    CHECK((tips.getTipFor(withBox).startsWith("Frequency of the band\n") || tips.getTipFor(withBox).startsWith("Band 1 Freq\n")));
    CHECK(tips.getTipFor(withBox).contains("Alt+click: default"));
    CHECK(tips.getTipFor(bar).contains("Double-click or Alt+click"));
    peq::ui::help::setEnabled(false);
    CHECK(tips.getTipFor(withBox).isEmpty());
    peq::ui::help::setEnabled(was);
}
