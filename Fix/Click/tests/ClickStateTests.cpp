#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include <random>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/ClickProcessor.h"

namespace cp = fixclick::params;
static void setP(ClickProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(ClickProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Fix Click state round trip incl. GUI size", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    ClickProcessor a;
    setP(a, cp::kMode, 1); setP(a, cp::kSensitivity, 6.5f); setP(a, cp::kWiden, 0.75f); setP(a, cp::kSkew, -40); setP(a, cp::kLink, 0); setP(a, cp::kDelta, 1);
    a.uiState.setProperty("width", 999, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    ClickProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(getP(b, cp::kMode) == 1); CHECK(std::abs(getP(b, cp::kSensitivity) - 6.5f) < 0.02f); CHECK(std::abs(getP(b, cp::kWiden) - 0.75f) < 0.01f);
    CHECK(std::abs(getP(b, cp::kSkew) + 40) < 0.2f); CHECK(getP(b, cp::kLink) < 0.5f); CHECK(getP(b, cp::kDelta) > 0.5f);
    CHECK(int(b.uiState.getProperty("width")) == 999);
}

TEST_CASE("Fix Click parameter names and text; latency", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    ClickProcessor a;
    auto txt = [&](const juce::String& id, float v) { auto* q = a.apvts.getParameter(id); return q->getText(q->convertTo0to1(v), 32); };
    CHECK(a.apvts.getParameter(cp::kSkew)->getName(64) == "Frequency Skew");
    CHECK(txt(cp::kWiden, 0.5f) == "0.50 ms"); CHECK(txt(cp::kSkew, -60) == "-60 %"); CHECK(txt(cp::kSkew, 30) == "+30 %");
    a.prepareToPlay(48000, 512); CHECK(a.getLatencySamples() == a.engine.latencySamples()); CHECK(a.getLatencySamples() > 0);
    a.prepareToPlay(96000, 512); CHECK(a.getLatencySamples() == a.engine.latencySamples());
}

TEST_CASE("Fix Click editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    ClickProcessor a; a.prepareToPlay(48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(960, 580);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; std::vector<float> src;
    if (auto* sp = std::getenv("FIXCLICK_AUDIO")) {
        juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(sp)));
        REQUIRE(rd != nullptr); juce::AudioBuffer<float> all(int(rd->numChannels), int(rd->lengthInSamples)); rd->read(&all, 0, all.getNumSamples(), 0, true, true);
        src.assign(all.getReadPointer(0), all.getReadPointer(0) + all.getNumSamples());
    } else {
        std::mt19937 rng(1); std::uniform_real_distribution<float> U(-1, 1); src.resize(48000 * 6);
        for (size_t i = 0; i < src.size(); ++i) { const double t = i / 48000.0;
            src[i] = float(0.2 * std::sin(2 * 3.14159265 * 110 * t) + 0.08 * std::sin(2 * 3.14159265 * 330 * t) * (0.6 + 0.4 * std::sin(2 * 3.14159265 * 0.5 * t))) + 0.002f * U(rng); }
        for (int k = 0; k < 30; ++k) { const size_t pos = size_t(4800 + k * 9000 + int(U(rng) * 2000)); for (int i = 0; i < 12; ++i) src[pos + size_t(i)] += 0.4f * std::exp(-0.25f * i) * U(rng); }
    }
    for (size_t pos = 0; pos + 512 <= src.size(); pos += 512) {
        for (int c = 0; c < 2; ++c) buf.copyFrom(c, 0, src.data() + pos, 512);
        a.processBlock(buf, mid);
        if ((pos / 512) % 4 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid()); CHECK(a.engine.totalRepairs.load() > 0);
    if (auto* path = std::getenv("FIXCLICK_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
}

TEST_CASE("Fix Click factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    ClickProcessor a;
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
