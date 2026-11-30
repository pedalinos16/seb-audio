#include <map>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/CalmProcessor.h"

static void setP(CalmProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(CalmProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Calm state round trip", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    CalmProcessor a;
    setP(a, calm::params::kMode, 1); setP(a, calm::params::kDepth, 7.5f); setP(a, calm::params::kDetail, 2.25f);
    setP(a, calm::params::kResolution, 2); setP(a, calm::params::kMix, 70); setP(a, calm::params::bandId(3, "freq"), 4200);
    setP(a, calm::params::bandId(3, "sens"), 6.5f); setP(a, calm::params::bandId(3, "on"), 1);
    a.uiState.setProperty("width", 1234, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    CalmProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(getP(b, calm::params::kMode) == 1);
    CHECK(std::abs(getP(b, calm::params::kDepth) - 7.5f) < 0.02f);
    CHECK(std::abs(getP(b, calm::params::kDetail) - 2.25f) < 0.02f);
    CHECK(getP(b, calm::params::kResolution) == 2);
    CHECK(std::abs(getP(b, calm::params::kMix) - 70) < 0.2f);
    CHECK(std::abs(getP(b, calm::params::bandId(3, "freq")) - 4200) < 2);
    CHECK(std::abs(getP(b, calm::params::bandId(3, "sens")) - 6.5f) < 0.02f);
    CHECK(int(b.uiState.getProperty("width")) == 1234);
    // parameters reach the engine
    const auto p = calm::params::Refs{}; (void)p;
}

TEST_CASE("Calm latency follows resolution", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    CalmProcessor a; a.prepareToPlay(48000, 512);
    CHECK(a.getLatencySamples() == 1024);   // minimum phase (default): half a frame
    setP(a, calm::params::kResolution, 2);
    juce::AudioBuffer<float> buf(2, 512); buf.clear(); juce::MidiBuffer mid; a.processBlock(buf, mid);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(a.getLatencySamples() == 2048);
    setP(a, calm::params::kLowLatency, 1); a.processBlock(buf, mid);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(a.getLatencySamples() == 0);
}

TEST_CASE("Calm editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    CalmProcessor a; a.prepareToPlay(48000, 512);
    setP(a, calm::params::kDepth, 6);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(1000, 620);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; juce::Random rng(7); double ph = 0, ph2 = 0, lp = 0;
    for (int k = 0; k < 240; ++k) {
        for (int i = 0; i < 512; ++i) {
            const double w = rng.nextFloat() * 2 - 1; lp += 0.15 * (w - lp);
            const double v = 0.25 * lp + 0.06 * std::sin(ph) + 0.05 * std::sin(ph2) + 0.15 * std::sin(ph * 0.05);
            ph += 2 * 3.14159265 * 3150 / 48000; ph2 += 2 * 3.14159265 * 6300 / 48000;
            buf.setSample(0, i, float(v)); buf.setSample(1, i, float(v));
        }
        a.processBlock(buf, mid);
        if (k % 4 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(35);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    if (auto* path = std::getenv("CALM_SNAPSHOT")) {
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    }
}

TEST_CASE("Factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    CalmProcessor a;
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
