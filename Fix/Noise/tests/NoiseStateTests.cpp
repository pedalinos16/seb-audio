#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include <random>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/NoiseProcessor.h"

namespace np = fixnoise::params;
static void setP(NoiseProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(NoiseProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }
static void feedNoise(NoiseProcessor& p, double sec, float level, unsigned seed) {
    std::mt19937 rng(seed); std::normal_distribution<float> G(0, level); juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid;
    for (int b = 0; b < int(sec * 48000 / 512); ++b) { for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) buf.setSample(c, i, G(rng)); p.processBlock(buf, mid); }
}

TEST_CASE("Fix Noise state round trip incl. learned profile and GUI size", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    NoiseProcessor a; a.prepareToPlay(48000, 512);
    setP(a, np::kReduction, 17.5f); setP(a, np::kTonal, 31); setP(a, np::kThreshold, -2.5f); setP(a, np::kArtifact, 80); setP(a, np::curveId(6), 4.5f); setP(a, np::kDelta, 1);
    a.setLearning(true); feedNoise(a, 2.0, 0.01f, 3); a.setLearning(false); feedNoise(a, 0.2, 0.01f, 4);
    CHECK(getP(a, np::kMode) > 0.5f); CHECK(a.engine.hasProfile());
    const auto prof = a.engine.learnedProfile(); REQUIRE(prof.size() == 1025);
    a.uiState.setProperty("width", 1011, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    NoiseProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(std::abs(getP(b, np::kReduction) - 17.5f) < 0.01f); CHECK(std::abs(getP(b, np::kTonal) - 31) < 0.01f); CHECK(std::abs(getP(b, np::kThreshold) + 2.5f) < 0.01f);
    CHECK(std::abs(getP(b, np::kArtifact) - 80) < 0.01f); CHECK(std::abs(getP(b, np::curveId(6)) - 4.5f) < 0.01f); CHECK(getP(b, np::kDelta) > 0.5f); CHECK(getP(b, np::kMode) > 0.5f);
    CHECK(int(b.uiState.getProperty("width")) == 1011);
    CHECK(b.hasProfile()); CHECK(!b.isLearning());
    b.prepareToPlay(48000, 512); feedNoise(b, 0.1, 0.01f, 5);   // the stored profile reaches the engine with its first frame
    REQUIRE(b.engine.hasProfile()); const auto pb = b.engine.learnedProfile(); REQUIRE(pb.size() == prof.size());
    for (size_t k = 0; k < prof.size(); k += 37) CHECK(std::abs(pb[k] - prof[k]) <= 1e-6f * std::max(1.0f, prof[k]));
    // a re-prepare keeps the profile
    b.prepareToPlay(48000, 256); feedNoise(b, 0.1, 0.01f, 6); CHECK(b.engine.hasProfile());
}

TEST_CASE("Fix Noise parameter names and text; latency", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    NoiseProcessor a;
    auto txt = [&](const juce::String& id, float v) { auto* q = a.apvts.getParameter(id); return q->getText(q->convertTo0to1(v), 32); };
    CHECK(a.apvts.getParameter(np::kDelta)->getName(64) == "Output Noise Only"); CHECK(txt(np::kReduction, 12) == "12.0 dB"); CHECK(txt(np::kArtifact, 50) == "50 %");
    CHECK(a.apvts.getParameter(np::curveId(4))->getName(64) == "Curve 1.6 kHz");
    a.prepareToPlay(48000, 512); CHECK(a.getLatencySamples() == 2048);
    a.prepareToPlay(96000, 512); CHECK(a.getLatencySamples() == 4096);
}

TEST_CASE("Fix Noise editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    NoiseProcessor a; a.prepareToPlay(48000, 512);
    setP(a, np::curveId(0), 6); setP(a, np::curveId(1), 3); setP(a, np::curveId(6), -3);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(980, 600);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; std::vector<float> src;
    if (auto* sp = std::getenv("FIXNOISE_AUDIO")) {
        juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(sp)));
        REQUIRE(rd != nullptr); juce::AudioBuffer<float> all(int(rd->numChannels), int(rd->lengthInSamples)); rd->read(&all, 0, all.getNumSamples(), 0, true, true);
        src.assign(all.getReadPointer(0), all.getReadPointer(0) + all.getNumSamples());
    } else {
        std::mt19937 rng(9); std::normal_distribution<float> G(0, 0.01f); src.resize(48000 * 5);
        for (size_t i = 0; i < src.size(); ++i) { const double t = i / 48000.0; src[i] = G(rng) + float(0.2 * std::sin(2 * 3.14159265 * 220 * t) * (std::fmod(t, 1.0) < 0.5)); }
    }
    for (size_t pos = 0; pos + 512 <= src.size(); pos += 512) {
        for (int c = 0; c < 2; ++c) buf.copyFrom(c, 0, src.data() + pos, 512);
        a.processBlock(buf, mid);
        if ((pos / 512) % 4 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    if (auto* path = std::getenv("FIXNOISE_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
}

TEST_CASE("Fix Noise factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    NoiseProcessor a;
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
