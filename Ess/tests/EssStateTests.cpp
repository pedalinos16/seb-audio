#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/EssProcessor.h"

static void setP(EssProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(EssProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Ess state round trip incl. GUI size and A/B slot", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    EssProcessor a;
    setP(a, ess::params::kMode, 0); setP(a, ess::params::kThreshold, -33.5f); setP(a, ess::params::kRange, 7.25f);
    setP(a, ess::params::kHp, 7300); setP(a, ess::params::kLookahead, 4.5f); setP(a, ess::params::kProcessing, 1);
    setP(a, ess::params::kOversampling, 2); setP(a, ess::params::kStereoMode, 2); setP(a, ess::params::kLink, 40);
    a.uiState.setProperty("width", 1111, nullptr); a.uiState.setProperty("abSlot", 1, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    EssProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(getP(b, ess::params::kMode) == 0);
    CHECK(std::abs(getP(b, ess::params::kThreshold) + 33.5f) < 0.02f);
    CHECK(std::abs(getP(b, ess::params::kRange) - 7.25f) < 0.02f);
    CHECK(std::abs(getP(b, ess::params::kHp) - 7300) < 2);
    CHECK(std::abs(getP(b, ess::params::kLookahead) - 4.5f) < 0.02f);
    CHECK(getP(b, ess::params::kProcessing) == 1);
    CHECK(getP(b, ess::params::kOversampling) == 2);
    CHECK(getP(b, ess::params::kStereoMode) == 2);
    CHECK(std::abs(getP(b, ess::params::kLink) - 40) < 0.2f);
    CHECK(int(b.uiState.getProperty("width")) == 1111);
    CHECK(int(b.uiState.getProperty("abSlot")) == 1);
}

TEST_CASE("Ess parameter names and text", "[state]") {
    EssProcessor a;
    CHECK(a.apvts.getParameter(ess::params::kThreshold)->getName(64) == "Threshold");
    CHECK(a.apvts.getParameter(ess::params::kHp)->getText(a.apvts.getParameter(ess::params::kHp)->convertTo0to1(6500), 32) == "6.50 kHz");
    CHECK(a.apvts.getParameter(ess::params::kLookahead)->getText(a.apvts.getParameter(ess::params::kLookahead)->convertTo0to1(2), 32) == "2.0 ms");
}

TEST_CASE("Undo/redo restores parameter values", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    EssProcessor a;
    // the APVTS copies parameter changes into its ValueTree (where undo is recorded) from a message-thread timer
    auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(700); };   // the APVTS flush timer can back off to 500 ms
    a.undo.beginNewTransaction(); setP(a, ess::params::kThreshold, -10); pump();
    a.undo.beginNewTransaction(); setP(a, ess::params::kThreshold, -40); pump();
    a.undo.beginNewTransaction();
    CHECK(std::abs(getP(a, ess::params::kThreshold) + 40) < 0.02f);
    a.undo.undo(); pump(); CHECK(std::abs(getP(a, ess::params::kThreshold) + 10) < 0.02f);
    a.undo.redo(); pump(); CHECK(std::abs(getP(a, ess::params::kThreshold) + 40) < 0.02f);
}

TEST_CASE("Ess editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    EssProcessor a; a.prepareToPlay(48000, 512);
    setP(a, ess::params::kThreshold, -32); setP(a, ess::params::kRange, 12);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(1000, 620);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; juce::Random rng(5); double ph = 0, hp = 0;
    if (auto* sp = std::getenv("ESS_SPEECH")) {   // real speech for the manual screenshot (48 kHz mono/stereo WAV)
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(sp)));
        REQUIRE(rd != nullptr);
        setP(a, ess::params::kThreshold, -40); setP(a, ess::params::kHp, 4800); setP(a, ess::params::kLp, 8000);
        juce::AudioBuffer<float> all(int(rd->numChannels), int(rd->lengthInSamples)); rd->read(&all, 0, all.getNumSamples(), 0, true, true);
        for (int pos = 0, k = 0; pos + 512 <= all.getNumSamples(); pos += 512, ++k) {
            for (int c = 0; c < 2; ++c) buf.copyFrom(c, 0, all, std::min(c, all.getNumChannels() - 1), pos, 512);
            a.processBlock(buf, mid);
            if (k % 4 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(35);
        }
    } else
    for (int k = 0; k < 230; ++k) {
        const int sy = k % 40;  // syllable: 0..24 voiced, 25..32 sibilant, rest silence
        for (int i = 0; i < 512; ++i) {
            double v = 0;
            if (sy < 25) v = 0.25 * std::sin(ph) + 0.08 * std::sin(3 * ph);
            else if (sy < 33) { const double w = rng.nextFloat() * 2 - 1; v = 0.35 * (w - hp); hp = w; }
            ph += 2 * 3.14159265 * 180 / 48000;
            buf.setSample(0, i, float(v)); buf.setSample(1, i, float(v));
        }
        a.processBlock(buf, mid);
        if (k % 4 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(35);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    if (auto* path = std::getenv("ESS_SNAPSHOT")) {
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    }
}

TEST_CASE("Factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    EssProcessor a;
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
