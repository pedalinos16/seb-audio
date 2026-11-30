#include <map>
// State save/restore test using the real PeqProcessor (JUCE).
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/PluginProcessor.h"
#include "../Source/gui/EqCurveView.h"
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
    if (auto* v = find(ed.get())) v->selectBand(0);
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
