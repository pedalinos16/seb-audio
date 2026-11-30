#include <map>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/BandsProcessor.h"
#include "../Source/BandsEditor.h"
#include <cmath>

namespace bp = bands::params;
static void setP(BandsProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(BandsProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Bands state round trip", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    BandsProcessor a;
    setP(a, bp::bandId(2, "on"), 1); setP(a, bp::bandId(2, "thresh"), -33.5f); setP(a, bp::bandId(2, "mode"), 3);
    setP(a, bp::bandId(2, "lo"), 2100); setP(a, bp::bandId(2, "hi"), 4300); setP(a, bp::kMix, 150); setP(a, bp::kPhase, 2);
    a.uiState.setProperty("width", 1234, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    BandsProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(getP(b, bp::bandId(2, "on")) == 1);
    CHECK(std::abs(getP(b, bp::bandId(2, "thresh")) + 33.5f) < 0.02f);
    CHECK(getP(b, bp::bandId(2, "mode")) == 3);
    CHECK(std::abs(getP(b, bp::bandId(2, "lo")) - 2100) < 3);
    CHECK(std::abs(getP(b, bp::bandId(2, "hi")) - 4300) < 5);
    CHECK(std::abs(getP(b, bp::kMix) - 150) < 0.2f);
    CHECK(getP(b, bp::kPhase) == 2);
    CHECK(int(b.uiState.getProperty("width")) == 1234);
}

TEST_CASE("Bands latency follows lookahead", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    BandsProcessor a; a.prepareToPlay(48000, 512);
    CHECK(a.getLatencySamples() == 0);
    setP(a, bp::bandId(0, "on"), 1); setP(a, bp::bandId(0, "lookahead"), 10);
    juce::AudioBuffer<float> buf(2, 512); buf.clear(); juce::MidiBuffer mid; a.processBlock(buf, mid);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(a.getLatencySamples() == 480);
    setP(a, bp::kPhase, 1); a.processBlock(buf, mid);   // linear phase: + 2048 + 512 at 48 kHz
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(a.getLatencySamples() == 480 + 2560);
    juce::AudioBuffer<double> bd(2, 512); bd.clear(); a.processBlock(bd, mid);
}

TEST_CASE("Bands editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    BandsProcessor a; a.prepareToPlay(48000, 512);
    const float lo[] = { 20, 180, 1500, 6000 }, hi[] = { 180, 1500, 6000, 20000 };
    const int modes[] = { 0, 2, 0, 4 };
    for (int b = 0; b < 4; ++b) { setP(a, bp::bandId(b, "on"), 1); setP(a, bp::bandId(b, "lo"), lo[b]); setP(a, bp::bandId(b, "hi"), hi[b]);
                                  setP(a, bp::bandId(b, "thresh"), -36.0f + 4 * b); setP(a, bp::bandId(b, "mode"), float(modes[b])); }
    setP(a, bp::bandId(2, "trig"), 1); setP(a, bp::bandId(2, "tlo"), 60); setP(a, bp::bandId(2, "thi"), 200);
    a.uiState.setProperty("selBand", 2, nullptr);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(1040, 640);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; juce::Random rng(3); double ph = 0;
    for (int k = 0; k < 200; ++k) {
        for (int i = 0; i < 512; ++i) { const float v = 0.1f * (rng.nextFloat() * 2 - 1) + 0.3f * float(std::sin(ph)); ph += 2 * 3.14159265 * 110 / 48000; buf.setSample(0, i, v); buf.setSample(1, i, v); }
        a.processBlock(buf, mid);
        if (k % 8 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    if (auto* path = std::getenv("BANDS_SNAPSHOT")) {
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    }
}

TEST_CASE("Factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    BandsProcessor a;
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
