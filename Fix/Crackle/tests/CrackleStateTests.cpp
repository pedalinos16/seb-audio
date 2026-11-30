#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include <random>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/CrackleProcessor.h"

namespace kp = fixcrackle::params;
static void setP(CrackleProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(CrackleProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Fix Crackle state round trip incl. GUI size", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    CrackleProcessor a;
    setP(a, kp::kAmount, 72.5f); setP(a, kp::kQuality, 2); setP(a, kp::kLink, 0); setP(a, kp::kDelta, 1);
    a.uiState.setProperty("width", 1001, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    CrackleProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(std::abs(getP(b, kp::kAmount) - 72.5f) < 0.06f); CHECK(getP(b, kp::kQuality) == 2); CHECK(getP(b, kp::kLink) < 0.5f); CHECK(getP(b, kp::kDelta) > 0.5f);
    CHECK(int(b.uiState.getProperty("width")) == 1001);
}

TEST_CASE("Fix Crackle parameter names and text; latency constant across quality", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    CrackleProcessor a;
    auto txt = [&](const juce::String& id, float v) { auto* q = a.apvts.getParameter(id); return q->getText(q->convertTo0to1(v), 32); };
    CHECK(a.apvts.getParameter(kp::kDelta)->getName(64) == "Output Crackle Only"); CHECK(txt(kp::kAmount, 60) == "60 %"); CHECK(txt(kp::kQuality, 2) == "High");
    a.prepareToPlay(48000, 512); const int l1 = a.getLatencySamples(); CHECK(l1 == a.engine.latencySamples());
    setP(a, kp::kQuality, 0); a.prepareToPlay(48000, 512); CHECK(a.getLatencySamples() == l1);
}

TEST_CASE("Fix Crackle editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    CrackleProcessor a; a.prepareToPlay(48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(940, 560);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; std::vector<float> src;
    if (auto* sp = std::getenv("FIXCRACKLE_AUDIO")) {
        juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(sp)));
        REQUIRE(rd != nullptr); juce::AudioBuffer<float> all(int(rd->numChannels), int(rd->lengthInSamples)); rd->read(&all, 0, all.getNumSamples(), 0, true, true);
        src.assign(all.getReadPointer(0), all.getReadPointer(0) + all.getNumSamples());
    } else {
        std::mt19937 rng(1); std::uniform_real_distribution<float> U(0, 1); src.resize(48000 * 6);
        for (size_t i = 0; i < src.size(); ++i) { const double t = i / 48000.0; src[i] = float(0.2 * std::sin(2 * 3.14159265 * 110 * t) + 0.08 * std::sin(2 * 3.14159265 * 330 * t)); }
        for (size_t pos = 2400; pos + 20 < src.size(); pos += size_t(160 * (0.3f + 1.4f * U(rng)))) { const float amp = 0.03f * (U(rng) < 0.5f ? -1.0f : 1.0f); for (int i = 0; i < 4; ++i) src[pos + size_t(i)] += amp * std::exp(-0.5f * i); }
    }
    for (size_t pos = 0; pos + 512 <= src.size(); pos += 512) {
        for (int c = 0; c < 2; ++c) buf.copyFrom(c, 0, src.data() + pos, 512);
        a.processBlock(buf, mid);
        if ((pos / 512) % 4 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid()); CHECK(a.engine.totalRepairs() > 0);
    if (auto* path = std::getenv("FIXCRACKLE_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
}

TEST_CASE("Fix Crackle factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    CrackleProcessor a;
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
