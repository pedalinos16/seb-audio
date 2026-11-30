#include <map>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/CeilingProcessor.h"
#include "../Source/CeilingEditor.h"
#include <cmath>

namespace cp = ceiling::params;
static void setP(CeilingProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(CeilingProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Ceiling state round trip", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    CeilingProcessor a;
    setP(a, cp::kGain, 7.5f); setP(a, cp::kCeiling, -1.0f); setP(a, cp::kStyle, 2); setP(a, cp::kTruePeak, 1); setP(a, cp::kOversampling, 3);
    a.uiState.setProperty("width", 1111, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    CeilingProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(std::abs(getP(b, cp::kGain) - 7.5f) < 0.02f); CHECK(std::abs(getP(b, cp::kCeiling) + 1.0f) < 0.02f);
    CHECK(getP(b, cp::kStyle) == 2); CHECK(getP(b, cp::kTruePeak) == 1); CHECK(getP(b, cp::kOversampling) == 3);
    CHECK(int(b.uiState.getProperty("width")) == 1111);
}

TEST_CASE("Ceiling reports latency changes", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    CeilingProcessor a; a.prepareToPlay(48000, 512);
    const int l0 = a.getLatencySamples(); CHECK(l0 == a.engine.latencySamples());
    setP(a, cp::kOversampling, 2); setP(a, cp::kTruePeak, 1);
    juce::AudioBuffer<float> buf(2, 512); buf.clear(); juce::MidiBuffer mid; a.processBlock(buf, mid);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(a.getLatencySamples() == a.engine.latencySamples()); CHECK(a.getLatencySamples() != l0);
    juce::AudioBuffer<double> bd(2, 512); bd.clear(); a.processBlock(bd, mid);
}

TEST_CASE("Ceiling editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    CeilingProcessor a; a.prepareToPlay(48000, 512);
    setP(a, cp::kGain, 6.0f); setP(a, cp::kCeiling, -1.0f); setP(a, cp::kTruePeak, 1);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(1060, 620);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; juce::Random rng(3); double ph = 0;
    for (int k = 0; k < 700; ++k) {
        const float env = (k / 20) % 4 == 0 ? 0.9f : 0.25f;
        for (int i = 0; i < 512; ++i) { const float v = env * (0.5f * (rng.nextFloat() * 2 - 1) + 0.6f * float(std::sin(ph))); ph += 2 * 3.14159265 * 60 / 48000; buf.setSample(0, i, v); buf.setSample(1, i, v); }
        a.processBlock(buf, mid);
        if (k % 6 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    if (auto* path = std::getenv("CEILING_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
}

TEST_CASE("Factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    CeilingProcessor a;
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
