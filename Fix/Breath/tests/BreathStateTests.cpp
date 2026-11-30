#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include <random>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/BreathProcessor.h"
#include "TestSignals.h"

namespace bp = fixbreath::params;
static void setP(BreathProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(BreathProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Fix Breath state round trip incl. GUI size", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    BreathProcessor a;
    setP(a, bp::kMode, 1); setP(a, bp::kGain, -22.5f); setP(a, bp::kTarget, -57); setP(a, bp::kFade, 64); setP(a, bp::kSensitivity, 71); setP(a, bp::kDelta, 1);
    a.uiState.setProperty("width", 1050, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    BreathProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(getP(b, bp::kMode) == 1); CHECK(std::abs(getP(b, bp::kGain) + 22.5f) < 0.06f); CHECK(std::abs(getP(b, bp::kTarget) + 57) < 0.06f);
    CHECK(std::abs(getP(b, bp::kFade) - 64) < 0.1f); CHECK(std::abs(getP(b, bp::kSensitivity) - 71) < 0.1f); CHECK(getP(b, bp::kDelta) > 0.5f);
    CHECK(int(b.uiState.getProperty("width")) == 1050);
}

TEST_CASE("Fix Breath parameter names and text; latency", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    BreathProcessor a;
    auto txt = [&](const juce::String& id, float v) { auto* q = a.apvts.getParameter(id); return q->getText(q->convertTo0to1(v), 32); };
    CHECK(a.apvts.getParameter(bp::kTarget)->getName(64) == "Target Level");
    CHECK(txt(bp::kGain, -15) == "-15.0 dB"); CHECK(txt(bp::kTarget, -50) == "-50.0 dBFS"); CHECK(txt(bp::kFade, 30) == "30 ms");
    a.prepareToPlay(48000, 512); CHECK(a.getLatencySamples() == a.engine.latencySamples()); CHECK(a.getLatencySamples() == 9600);
    a.prepareToPlay(44100, 512); CHECK(a.getLatencySamples() == 8820);
}

TEST_CASE("Fix Breath editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    BreathProcessor a; a.prepareToPlay(48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(960, 580);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; std::vector<float> src;
    if (auto* sp = std::getenv("FIXBREATH_AUDIO")) {
        juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(sp)));
        REQUIRE(rd != nullptr); juce::AudioBuffer<float> all(int(rd->numChannels), int(rd->lengthInSamples)); rd->read(&all, 0, all.getNumSamples(), 0, true, true);
        src.assign(all.getReadPointer(0), all.getReadPointer(0) + all.getNumSamples());
    } else {   // synthetic phrases with a breath between them (same material as the engine tests)
        src.assign(size_t(48000 * 7), 0.0f); std::mt19937 rng(1); std::uniform_real_distribution<float> U(-1, 1);
        for (auto& v : src) v = 2.5e-4f * U(rng);
        size_t pos = 4800;
        for (int k = 0; k < 3; ++k) {
            auto v = fixtest::voice(48000, 1.4, unsigned(k + 2)); double pk = 1e-12; for (auto q : v) pk = std::max(pk, std::abs(q));
            for (size_t i = 0; i < v.size() && pos + i < src.size(); ++i) src[pos + i] += float(0.5 * v[i] / pk);
            pos += v.size() + 7200;
            auto b = fixtest::breath(48000, 350, unsigned(k + 9));
            for (size_t i = 0; i < b.size() && pos + i < src.size(); ++i) src[pos + i] += float(0.02 * b[i]);
            pos += b.size() + 9600;
        }
    }
    for (size_t pos = 0; pos + 512 <= src.size(); pos += 512) {
        for (int c = 0; c < 2; ++c) buf.copyFrom(c, 0, src.data() + pos, 512);
        a.processBlock(buf, mid);
        if ((pos / 512) % 4 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid()); CHECK(a.engine.breathCount.load() > 0);
    if (auto* path = std::getenv("FIXBREATH_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
}

TEST_CASE("Fix Breath factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    BreathProcessor a;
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
