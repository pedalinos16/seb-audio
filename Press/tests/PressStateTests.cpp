#include <map>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/PressProcessor.h"
#include "../Source/PressEditor.h"
#include <cmath>

namespace pp = press::params;
static void setP(PressProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(PressProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Press state round trip", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    PressProcessor a;
    setP(a, pp::kThreshold, -27.5f); setP(a, pp::kStyle, 11); setP(a, pp::kStereo, 4); setP(a, pp::scId(2, "freq"), 3300); setP(a, pp::scId(2, "type"), 9);
    a.uiState.setProperty("width", 1222, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    PressProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(std::abs(getP(b, pp::kThreshold) + 27.5f) < 0.02f); CHECK(getP(b, pp::kStyle) == 11); CHECK(getP(b, pp::kStereo) == 4);
    CHECK(std::abs(getP(b, pp::scId(2, "freq")) - 3300) < 5); CHECK(getP(b, pp::scId(2, "type")) == 9);
    CHECK(int(b.uiState.getProperty("width")) == 1222);
}

TEST_CASE("Press latency follows lookahead max and oversampling", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    PressProcessor a; a.prepareToPlay(48000, 512);
    CHECK(a.getLatencySamples() == 0);
    setP(a, pp::kLookaheadMax, 10); setP(a, pp::kOversampling, 2);
    juce::AudioBuffer<float> buf(4, 512); buf.clear(); juce::MidiBuffer mid; a.processBlock(buf, mid);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(a.getLatencySamples() == a.engine.latencySamples()); CHECK(a.getLatencySamples() > 480);
    juce::AudioBuffer<double> bd(4, 512); bd.clear(); a.processBlock(bd, mid);
}

TEST_CASE("Press editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    PressProcessor a; a.prepareToPlay(48000, 512);
    setP(a, pp::kThreshold, -30.0f); setP(a, pp::kKnee, 12.0f); setP(a, pp::kMakeup, 6.0f);
    setP(a, pp::scId(0, "on"), 1); setP(a, pp::scId(0, "freq"), 120); setP(a, pp::scId(1, "on"), 1); setP(a, pp::scId(1, "type"), 0); setP(a, pp::scId(1, "freq"), 4000); setP(a, pp::scId(1, "gain"), 8);
    if (std::getenv("PRESS_SHOW_SCEQ")) a.uiState.setProperty("showScEq", true, nullptr);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(1060, 680);
    juce::AudioBuffer<float> buf(4, 512); juce::MidiBuffer mid; juce::Random rng(3); double ph = 0;
    for (int k = 0; k < 600; ++k) {
        const float env = (k / 15) % 4 == 0 ? 0.8f : 0.12f;
        for (int i = 0; i < 512; ++i) { const float v = env * (0.4f * (rng.nextFloat() * 2 - 1) + 0.6f * float(std::sin(ph))); ph += 2 * 3.14159265 * 110 / 48000; buf.setSample(0, i, v); buf.setSample(1, i, v); buf.setSample(2, i, 0); buf.setSample(3, i, 0); }
        a.processBlock(buf, mid);
        if (k % 6 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    if (auto* path = std::getenv("PRESS_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
}

TEST_CASE("Press Mixing Assist: proposals are applied to the parameters (one undo step)", "[gui][assist]") {
    juce::ScopedJuceInitialiser_GUI init;
    PressProcessor a; a.prepareToPlay(48000, 512);
    a.uiState.setProperty("assistOpen", true, nullptr);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    CHECK(ed->getWidth() >= 1300);   // wide enough for the panel next to the displays
    peq::ui::DynAssistPanel panel(peq::ui::DynAssistPanel::Host { a.apvts, a.undo, a.uiState, a.assistFifo, a.assistActive, a.currentRate,
                                                                  peq::assist::DynPlugin::Press, [] { return 2; } });
    panel.setBounds(0, 0, peq::ui::DynAssistPanel::kWidth, 600);
    juce::Random rng(5); std::vector<float> x;
    for (int i = 0; i < 16 * 48000; ++i) { const float g = ((i / 72000) % 2) ? 0.25f : 0.02f; const float v = g * (rng.nextFloat() * 2 - 1); x.push_back(v); x.push_back(v); }
    panel.learnFromForTest(x.data(), int(x.size() / 2), 48000.0);
    CHECK(panel.numProposals() == 4);
    const float thr0 = getP(a, pp::kThreshold);
    a.undo.beginNewTransaction();
    panel.applyAllForTest();
    CHECK(getP(a, pp::kThreshold) != thr0);
    CHECK(getP(a, pp::kThreshold) < -5.0f); CHECK(getP(a, pp::kThreshold) > -60.0f);
    CHECK(getP(a, pp::kRatio) >= 1.5f);
    CHECK(getP(a, pp::kStyle) == 3.0f);   // Lead Vocal -> Vocal
    CHECK(getP(a, pp::kAutoGain) > 0.5f);
    if (auto* path = std::getenv("PRESS_ASSIST_SNAPSHOT")) {   // the editor with the panel open
        ed->setSize(1300, 700);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
        auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
        panel.setBounds(0, 0, peq::ui::DynAssistPanel::kWidth, 700);   // and the panel alone with the proposals
        juce::File f2(juce::String(path).replace(".png", "_panel.png")); f2.deleteFile(); juce::FileOutputStream os2(f2);
        juce::PNGImageFormat().writeImageToStream(panel.createComponentSnapshot(panel.getLocalBounds(), true, 1.0f), os2);
    }
}

TEST_CASE("Press Mixing Assist list scrolls instead of hiding proposals", "[gui][assist]") {
    juce::ScopedJuceInitialiser_GUI init;
    PressProcessor a; a.prepareToPlay(48000, 512);
    peq::ui::DynAssistPanel panel(peq::ui::DynAssistPanel::Host { a.apvts, a.undo, a.uiState, a.assistFifo, a.assistActive, a.currentRate,
                                                                  peq::assist::DynPlugin::Press, [] { return 2; } });
    std::vector<peq::assist::DynSuggestion> four;
    for (int i = 0; i < 4; ++i)
        four.push_back({ "Proposal " + std::to_string(i + 1), "A reason long enough for two or three lines in the panel, so that four of them do not fit.",
                         { { pp::kThreshold.toStdString(), -20.0f, "-20 dB" } } });
    panel.setBounds(0, 0, peq::ui::DynAssistPanel::kWidth, 360);
    panel.showSuggestionsForTest(four);
    auto& list = panel.listForTest();
    std::vector<juce::Component*> rows;
    for (auto* ch : list.getViewedComponent()->getChildren()) if (dynamic_cast<peq::ui::DynSuggestionRow*>(ch)) rows.push_back(ch);
    REQUIRE(rows.size() == 4);
    for (auto* r : rows) CHECK(r->isVisible());
    CHECK(list.scrolls());
    list.setViewPosition(0, list.getViewedComponent()->getHeight());
    CHECK(list.getViewArea().contains(rows.back()->getBounds()));
    panel.setBounds(0, 0, peq::ui::DynAssistPanel::kWidth, 1400);
    CHECK_FALSE(list.scrolls());
}

TEST_CASE("Factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    PressProcessor a;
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

TEST_CASE("Press editor: Ratio and Knee are greyed out for styles with a fixed ratio", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    PressProcessor a; a.prepareToPlay(48000, 512);
    int locked = -1, free = -1;
    for (int i = 0; i < press::kNumStyles; ++i) {
        if (press::kStyles[i].fixedRatio > 0 && locked < 0) locked = i;
        if (press::kStyles[i].fixedRatio <= 0 && free < 0) free = i;
    }
    REQUIRE(locked >= 0);
    REQUIRE(free >= 0);
    setP(a, pp::kStyle, float(free));
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(1060, 680);
    auto* pe = dynamic_cast<PressEditor*>(ed.get());
    REQUIRE(pe != nullptr);
    CHECK(pe->ratioKneeEnabledForTest());                 // free style: both knobs usable from the first frame
    setP(a, pp::kStyle, float(locked));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
    CHECK(pe->ratioKneeGreyedForTest());                  // fixed-ratio style (Vocal): both greyed out
    setP(a, pp::kStyle, float(free));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
    CHECK(pe->ratioKneeEnabledForTest());                 // and back
    // an editor opened while the locked style is active starts greyed out
    setP(a, pp::kStyle, float(locked));
    std::unique_ptr<juce::AudioProcessorEditor> ed2(a.createEditor());
    auto* pe2 = dynamic_cast<PressEditor*>(ed2.get());
    REQUIRE(pe2 != nullptr);
    CHECK(pe2->ratioKneeGreyedForTest());
    if (auto* path = std::getenv("PRESS_LOCK_SNAPSHOT")) {   // look of the greyed-out knobs
        ed2->setSize(1060, 680); juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
        auto img = ed2->createComponentSnapshot(ed2->getLocalBounds(), true, 1.0f);
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    }
}
