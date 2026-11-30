#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include <random>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/PlosiveProcessor.h"

namespace pp = fixplosive::params;
static void setP(PlosiveProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(PlosiveProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Fix Plosive state round trip incl. GUI size", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    PlosiveProcessor a;
    setP(a, pp::kSensitivity, 63.5f); setP(a, pp::kStrength, 41); setP(a, pp::kLimit, 320); setP(a, pp::kMode, 1); setP(a, pp::kDelta, 1);
    a.uiState.setProperty("width", 1111, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    PlosiveProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(std::abs(getP(b, pp::kSensitivity) - 63.5f) < 0.06f); CHECK(std::abs(getP(b, pp::kStrength) - 41) < 0.06f);
    CHECK(std::abs(getP(b, pp::kLimit) - 320) < 0.5f); CHECK(getP(b, pp::kMode) == 1); CHECK(getP(b, pp::kDelta) > 0.5f);
    CHECK(int(b.uiState.getProperty("width")) == 1111);
}

TEST_CASE("Fix Plosive parameter names and text; latency", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    PlosiveProcessor a;
    auto txt = [&](const juce::String& id, float v) { auto* q = a.apvts.getParameter(id); return q->getText(q->convertTo0to1(v), 32); };
    CHECK(a.apvts.getParameter(pp::kLimit)->getName(64) == "Frequency Limit");
    CHECK(txt(pp::kLimit, 200) == "200 Hz"); CHECK(txt(pp::kSensitivity, 50) == "50 %");
    a.prepareToPlay(48000, 512); CHECK(a.getLatencySamples() == a.engine.latencySamples()); CHECK(a.getLatencySamples() <= 960);
    a.prepareToPlay(96000, 512); CHECK(a.getLatencySamples() == a.engine.latencySamples());
}

TEST_CASE("Fix Plosive editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    PlosiveProcessor a; a.prepareToPlay(48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(960, 580);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid;
    std::vector<float> src;
    if (auto* sp = std::getenv("FIXPLOSIVE_AUDIO")) {   // real recording for the manual screenshot (48 kHz WAV)
        juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(sp)));
        REQUIRE(rd != nullptr); juce::AudioBuffer<float> all(int(rd->numChannels), int(rd->lengthInSamples)); rd->read(&all, 0, all.getNumSamples(), 0, true, true);
        src.assign(all.getReadPointer(0), all.getReadPointer(0) + all.getNumSamples());
    } else {
        std::mt19937 rng(1); std::uniform_real_distribution<float> U(-1, 1); src.resize(48000 * 6); double ph = 0;
        for (size_t i = 0; i < src.size(); ++i) { const double t = i / 48000.0; ph += 2 * 3.14159265 * 180 / 48000;
            src[i] = float(0.15 * std::pow(std::max(0.0, std::sin(2 * 3.14159265 * 1.5 * t)), 0.5) * (std::sin(ph) + 0.4 * std::sin(3 * ph)) + 0.001 * U(rng));
            const double tp = std::fmod(t, 1.3); if (tp < 0.05) src[i] += float(0.5 * std::exp(-tp / 0.012) * (1 - std::exp(-tp / 0.003)) * std::sin(2 * 3.14159265 * 45 * tp)); }
    }
    for (size_t pos = 0; pos + 512 <= src.size(); pos += 512) {
        for (int c = 0; c < 2; ++c) buf.copyFrom(c, 0, src.data() + pos, 512);
        a.processBlock(buf, mid);
        if ((pos / 512) % 4 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid()); CHECK(a.engine.eventCount.load() > 0);
    if (auto* path = std::getenv("FIXPLOSIVE_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
}

TEST_CASE("Fix Plosive factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    PlosiveProcessor a;
    const auto probs = a.presetBank.problems(a);
    for (auto& x : probs) UNSCOPED_INFO(x.toStdString());
    CHECK(probs.isEmpty()); CHECK(a.getNumPrograms() > 5);
    for (int i = 1; i < a.getNumPrograms(); ++i) {
        REQUIRE(a.presetBank.apply(a, i));
        std::map<juce::String, float> last; for (auto& [id, v] : a.presetBank.presets[size_t(i - 1)].values) last[id] = v;
        for (auto& [id, v] : last) { auto* r = dynamic_cast<juce::RangedAudioParameter*>(a.apvts.getParameter(id));
            CHECK(std::abs(r->convertFrom0to1(r->getValue()) - r->getNormalisableRange().snapToLegalValue(v)) <= 0.02f * std::max(1.0f, std::abs(v))); }
    }
    a.presetBank.apply(a, 0);
    for (auto* prm : a.getParameters()) if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(prm)) CHECK(std::abs(r->getValue() - r->getDefaultValue()) < 1e-5f);
}

int main(int argc, char** argv) { return Catch::Session().run(argc, argv); }
