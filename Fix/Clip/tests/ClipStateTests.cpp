#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/ClipProcessor.h"

namespace lp = fixclip::params;
static void setP(ClipProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(ClipProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Fix Clip state round trip incl. GUI size", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    ClipProcessor a;
    setP(a, lp::kAuto, 0); setP(a, lp::kThreshold, -4.25f); setP(a, lp::kQuality, 6); setP(a, lp::kGain, -7.5f); setP(a, lp::kAutoGain, 0); setP(a, lp::kDelta, 1);
    a.uiState.setProperty("width", 1003, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    ClipProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(getP(b, lp::kAuto) < 0.5f); CHECK(std::abs(getP(b, lp::kThreshold) + 4.25f) < 0.01f); CHECK(getP(b, lp::kQuality) == 6);
    CHECK(std::abs(getP(b, lp::kGain) + 7.5f) < 0.01f); CHECK(getP(b, lp::kAutoGain) < 0.5f); CHECK(getP(b, lp::kDelta) > 0.5f);
    CHECK(int(b.uiState.getProperty("width")) == 1003);
}

TEST_CASE("Fix Clip parameter names and text; latency", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    ClipProcessor a;
    auto txt = [&](const juce::String& id, float v) { auto* q = a.apvts.getParameter(id); return q->getText(q->convertTo0to1(v), 32); };
    CHECK(a.apvts.getParameter(lp::kDelta)->getName(64) == "Output Restored Only"); CHECK(txt(lp::kThreshold, -1) == "-1.0 dBFS"); CHECK(txt(lp::kQuality, 3) == "3 passes");
    a.prepareToPlay(48000, 512); CHECK(a.getLatencySamples() == a.engine.latencySamples()); CHECK(a.getLatencySamples() == 3072);
}

TEST_CASE("Fix Clip editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    ClipProcessor a; a.prepareToPlay(48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(940, 560);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; std::vector<float> src;
    if (auto* sp = std::getenv("FIXCLIP_AUDIO")) {
        juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(sp)));
        REQUIRE(rd != nullptr); juce::AudioBuffer<float> all(int(rd->numChannels), int(rd->lengthInSamples)); rd->read(&all, 0, all.getNumSamples(), 0, true, true);
        src.assign(all.getReadPointer(0), all.getReadPointer(0) + all.getNumSamples());
    } else {
        src.resize(48000 * 5);
        for (size_t i = 0; i < src.size(); ++i) { const double t = i / 48000.0;
            src[i] = float(std::clamp(0.9 * (0.5 * std::sin(2 * 3.14159265 * 110 * t) + 0.3 * std::sin(2 * 3.14159265 * 330 * t + 1) + 0.2 * std::sin(2 * 3.14159265 * 550 * t)) * (0.6 + 0.4 * std::sin(2 * 3.14159265 * 0.5 * t)), -0.5, 0.5)); }
    }
    for (size_t pos = 0; pos + 512 <= src.size(); pos += 512) {
        for (int c = 0; c < 2; ++c) buf.copyFrom(c, 0, src.data() + pos, 512);
        a.processBlock(buf, mid);
        if ((pos / 512) % 4 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(25);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid()); CHECK(a.engine.restoredPeakDb.load() > -6.0f);
    if (auto* path = std::getenv("FIXCLIP_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
}

TEST_CASE("Fix Clip factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    ClipProcessor a;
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
