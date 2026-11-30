#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/HumProcessor.h"

namespace hp = fixhum::params;
static void setP(HumProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(HumProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Fix Hum state round trip incl. GUI size", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    HumProcessor a;
    setP(a, hp::kBase, 3); setP(a, hp::kManualHz, 59.5f); setP(a, hp::kHarmonics, 24); setP(a, hp::kFundamental, 33.3f);
    setP(a, hp::kHarmonicsDb, 21.5f); setP(a, hp::kSlope, -1.5f); setP(a, hp::kQ, 41); setP(a, hp::kProtect, 1); setP(a, hp::kLinear, 1); setP(a, hp::kDelta, 1);
    a.uiState.setProperty("width", 1234, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    HumProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(getP(b, hp::kBase) == 3);
    CHECK(std::abs(getP(b, hp::kManualHz) - 59.5f) < 0.01f);
    CHECK(getP(b, hp::kHarmonics) == 24);
    CHECK(std::abs(getP(b, hp::kFundamental) - 33.3f) < 0.05f);
    CHECK(std::abs(getP(b, hp::kHarmonicsDb) - 21.5f) < 0.05f);
    CHECK(std::abs(getP(b, hp::kSlope) + 1.5f) < 0.05f);
    CHECK(std::abs(getP(b, hp::kQ) - 41) < 0.1f);
    CHECK(getP(b, hp::kProtect) > 0.5f); CHECK(getP(b, hp::kLinear) > 0.5f); CHECK(getP(b, hp::kDelta) > 0.5f);
    CHECK(int(b.uiState.getProperty("width")) == 1234);
}

TEST_CASE("Fix Hum parameter names and text", "[state]") {
    HumProcessor a;
    auto txt = [&](const juce::String& id, float v) { auto* q = a.apvts.getParameter(id); return q->getText(q->convertTo0to1(v), 32); };
    CHECK(a.apvts.getParameter(hp::kFundamental)->getName(64) == "Fundamental Reduction");
    CHECK(a.apvts.getParameter(hp::kDelta)->getName(64) == "Output Removed Only");
    CHECK(txt(hp::kFundamental, 40) == "40.0 dB");
    CHECK(txt(hp::kSlope, 3) == "3.0 dB/oct");
    CHECK(txt(hp::kManualHz, 50) == "50.00 Hz");
    CHECK(txt(hp::kHarmonics, 16) == "16 lines");
}

TEST_CASE("Fix Hum reports the exact latency", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    HumProcessor a; a.prepareToPlay(48000, 512);
    CHECK(a.getLatencySamples() == 0);
    setP(a, hp::kLinear, 1); a.prepareToPlay(48000, 512);
    CHECK(a.getLatencySamples() == a.engine.latencySamples());
    CHECK(a.getLatencySamples() > 0);
    // impulse comes out exactly latency samples later
    const int L = a.getLatencySamples(); juce::AudioBuffer<double> buf(2, 512); juce::MidiBuffer mid; int peakAt = -1; double peak = 0;
    for (int blk = 0; blk * 512 < L + 2048; ++blk) {
        buf.clear(); if (blk == 0) { buf.setSample(0, 7, 1.0); buf.setSample(1, 7, 1.0); }
        a.processBlock(buf, mid);
        for (int i = 0; i < 512; ++i) if (std::abs(buf.getSample(0, i)) > peak) { peak = std::abs(buf.getSample(0, i)); peakAt = blk * 512 + i; }
    }
    CHECK(peakAt == 7 + L);
}

TEST_CASE("Fix Hum editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    HumProcessor a; a.prepareToPlay(48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(1000, 620);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; juce::Random rng(5); double ph = 0, vph = 0; long n = 0;
    std::unique_ptr<juce::AudioFormatReader> rd; juce::AudioBuffer<float> all;
    if (auto* sp = std::getenv("FIXHUM_AUDIO")) {   // real recording for the manual screenshot (48 kHz WAV)
        juce::AudioFormatManager fm; fm.registerBasicFormats(); rd.reset(fm.createReaderFor(juce::File(sp)));
        REQUIRE(rd != nullptr); all.setSize(int(rd->numChannels), int(rd->lengthInSamples)); rd->read(&all, 0, all.getNumSamples(), 0, true, true);
    }
    const int blocks = rd ? all.getNumSamples() / 512 : 900;
    for (int k = 0; k < blocks; ++k) {
        for (int i = 0; i < 512; ++i, ++n) {
            double v = 0;
            if (rd) v = all.getSample(0, k * 512 + i);
            else { const double env = 0.5 + 0.5 * std::sin(2 * 3.14159265 * 0.5 * n / 48000.0); vph += 2 * 3.14159265 * 220 * (1 + 0.01 * std::sin(2 * 3.14159265 * 5 * n / 48000.0)) / 48000;
                   v = 0.15 * env * (std::sin(vph) + 0.5 * std::sin(2 * vph) + 0.25 * std::sin(3 * vph)) + 0.002 * (rng.nextFloat() * 2 - 1); }
            ph += 2 * 3.14159265 * 50.1 / 48000;   // hum with harmonics
            for (int h = 1; h <= 12; ++h) v += 0.01 * (h % 2 ? 1.0 : 0.6) / std::pow(h, 0.7) * std::sin(h * ph);
            buf.setSample(0, i, float(v)); buf.setSample(1, i, float(v));
        }
        a.processBlock(buf, mid);
        if (k % 4 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    CHECK(a.engine.status().locked);
    if (auto* path = std::getenv("FIXHUM_SNAPSHOT")) {
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    }
}

TEST_CASE("Fix Hum factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    HumProcessor a;
    const auto probs = a.presetBank.problems(a);
    for (auto& x : probs) UNSCOPED_INFO(x.toStdString());
    CHECK(probs.isEmpty());
    CHECK(a.getNumPrograms() > 5);
    for (int i = 1; i < a.getNumPrograms(); ++i) {
        REQUIRE(a.presetBank.apply(a, i));
        std::map<juce::String, float> last;
        for (auto& [id, v] : a.presetBank.presets[size_t(i - 1)].values) last[id] = v;
        for (auto& [id, v] : last) {
            auto* r = dynamic_cast<juce::RangedAudioParameter*>(a.apvts.getParameter(id));
            const float got = r->convertFrom0to1(r->getValue());
            CHECK(std::abs(got - r->getNormalisableRange().snapToLegalValue(v)) <= 0.02f * std::max(1.0f, std::abs(v)));
        }
    }
    a.presetBank.apply(a, 0);
    for (auto* prm : a.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(prm)) CHECK(std::abs(r->getValue() - r->getDefaultValue()) < 1e-5f);
}

int main(int argc, char** argv) { return Catch::Session().run(argc, argv); }
