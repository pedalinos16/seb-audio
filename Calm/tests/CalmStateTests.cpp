#include <map>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/CalmProcessor.h"
#include "gui/DynAssistPanel.h"
#include <juce_audio_formats/juce_audio_formats.h>

static void setP(CalmProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(CalmProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Calm state round trip", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    CalmProcessor a;
    setP(a, calm::params::kMode, 1); setP(a, calm::params::kDepth, 7.5f); setP(a, calm::params::kDetail, 2.25f);
    setP(a, calm::params::kResolution, 2); setP(a, calm::params::kMix, 70); setP(a, calm::params::bandId(3, "freq"), 4200);
    setP(a, calm::params::bandId(3, "sens"), 6.5f); setP(a, calm::params::bandId(3, "on"), 1);
    a.uiState.setProperty("width", 1234, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    CalmProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(getP(b, calm::params::kMode) == 1);
    CHECK(std::abs(getP(b, calm::params::kDepth) - 7.5f) < 0.02f);
    CHECK(std::abs(getP(b, calm::params::kDetail) - 2.25f) < 0.02f);
    CHECK(getP(b, calm::params::kResolution) == 2);
    CHECK(std::abs(getP(b, calm::params::kMix) - 70) < 0.2f);
    CHECK(std::abs(getP(b, calm::params::bandId(3, "freq")) - 4200) < 2);
    CHECK(std::abs(getP(b, calm::params::bandId(3, "sens")) - 6.5f) < 0.02f);
    CHECK(int(b.uiState.getProperty("width")) == 1234);
    // parameters reach the engine
    const auto p = calm::params::Refs{}; (void)p;
}

TEST_CASE("Calm latency follows resolution", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    CalmProcessor a; a.prepareToPlay(48000, 512);
    CHECK(a.getLatencySamples() == 1024);   // minimum phase (default): half a frame
    setP(a, calm::params::kResolution, 2);
    juce::AudioBuffer<float> buf(2, 512); buf.clear(); juce::MidiBuffer mid; a.processBlock(buf, mid);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(a.getLatencySamples() == 2048);
    setP(a, calm::params::kLowLatency, 1); a.processBlock(buf, mid);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(a.getLatencySamples() == 0);
}

TEST_CASE("Calm editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    CalmProcessor a; a.prepareToPlay(48000, 512);
    setP(a, calm::params::kDepth, 6);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(1000, 620);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; juce::Random rng(7); double ph = 0, ph2 = 0, lp = 0;
    for (int k = 0; k < 240; ++k) {
        for (int i = 0; i < 512; ++i) {
            const double w = rng.nextFloat() * 2 - 1; lp += 0.15 * (w - lp);
            const double v = 0.25 * lp + 0.06 * std::sin(ph) + 0.05 * std::sin(ph2) + 0.15 * std::sin(ph * 0.05);
            ph += 2 * 3.14159265 * 3150 / 48000; ph2 += 2 * 3.14159265 * 6300 / 48000;
            buf.setSample(0, i, float(v)); buf.setSample(1, i, float(v));
        }
        a.processBlock(buf, mid);
        if (k % 4 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(35);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    if (auto* path = std::getenv("CALM_SNAPSHOT")) {
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    }
}

TEST_CASE("Calm Mixing Assist: a node goes onto a free depth band, the user's bands stay", "[gui][assist]") {
    juce::ScopedJuceInitialiser_GUI init;
    CalmProcessor a; a.prepareToPlay(48000, 512);
    namespace cp = calm::params;
    setP(a, cp::bandId(2, "on"), 1.0f); setP(a, cp::bandId(2, "freq"), 700.0f); setP(a, cp::bandId(2, "sens"), 3.0f);   // the user's band 3
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);   // the values reach the value tree (and the undo manager) from a timer
    a.undo.beginNewTransaction();
    peq::ui::DynAssistPanel panel(peq::ui::DynAssistPanel::Host { a.apvts, a.undo, a.uiState, a.assistFifo, a.assistActive, a.currentRate,
                                                                  peq::assist::DynPlugin::Calm, [] { return 2; } });
    panel.setBounds(0, 0, peq::ui::DynAssistPanel::kWidth, 700);
    // a +9 dB, Q 8 resonance at 2.56 kHz (between two semitones: in sung material a peak on a semitone may be a note)
    std::vector<float> x; double b0 = 0, b1 = 0, b2 = 0, z1 = 0, z2 = 0; juce::Random rng(4);
    const double A = std::pow(10.0, 9.0 / 40.0), w = 2 * juce::MathConstants<double>::pi * 2560.0 / 48000.0, al = std::sin(w) / 16.0, a0 = 1 + al / A;
    const double c0 = (1 + al * A) / a0, c1 = -2 * std::cos(w) / a0, c2 = (1 - al * A) / a0, d1 = c1, d2 = (1 - al / A) / a0;
    std::vector<float> src;   // CALM_ASSIST_AUDIO: a real recording (48 kHz) for the manual's screenshot, else pink noise
    if (auto* path = std::getenv("CALM_ASSIST_AUDIO")) {
        juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd(fm.createReaderFor(juce::File(path)));
        REQUIRE(rd != nullptr);
        juce::AudioBuffer<float> all(int(rd->numChannels), int(rd->lengthInSamples)); rd->read(&all, 0, all.getNumSamples(), 0, true, true);
        src.assign(all.getReadPointer(0), all.getReadPointer(0) + all.getNumSamples());
    } else
        for (int i = 0; i < 16 * 48000; ++i) {
            const double wn = rng.nextFloat() * 2 - 1;
            b0 = 0.99765 * b0 + wn * 0.0990460; b1 = 0.96300 * b1 + wn * 0.2965164; b2 = 0.57000 * b2 + wn * 1.0526913;
            src.push_back(float(0.05 * (b0 + b1 + b2 + wn * 0.1848)));
        }
    for (float v : src) {
        const double y = c0 * v + z1; z1 = c1 * v - d1 * y + z2; z2 = c2 * v - d2 * y;
        x.push_back(float(y)); x.push_back(float(y));
    }
    panel.learnFromForTest(x.data(), int(x.size() / 2), 48000.0);
    REQUIRE(panel.numProposals() >= 1);
    if (auto* path = std::getenv("CALM_ASSIST_SNAPSHOT")) {   // the panel with the proposals (docs/v2/calm_assist.png)
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f);
        juce::PNGImageFormat().writeImageToStream(panel.createComponentSnapshot(panel.getLocalBounds(), true, 1.0f), os);
    }
    a.undo.beginNewTransaction(); panel.applyAllForTest();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    CHECK(getP(a, cp::bandId(2, "on")) > 0.5f);                       // the user's band is untouched
    CHECK(std::abs(getP(a, cp::bandId(2, "freq")) - 700.0f) < 2.0f);
    CHECK(std::abs(getP(a, cp::bandId(2, "sens")) - 3.0f) < 0.05f);
    int atRes = -1;
    for (int b = 3; b < calm::kNumWeightBands; ++b)
        if (getP(a, cp::bandId(b, "on")) > 0.5f && std::abs(std::log2(getP(a, cp::bandId(b, "freq")) / 2560.0f)) < 1.0f / 12.0f) atRes = b;
    REQUIRE(atRes >= 3);                                               // a free band (4 ... 8) carries the node
    CHECK(getP(a, cp::bandId(atRes, "sens")) >= 2.0f); CHECK(getP(a, cp::bandId(atRes, "sens")) <= 8.0f);
    a.undo.undo();                                                     // one undo step takes all nodes back
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    CHECK(getP(a, cp::bandId(atRes, "on")) < 0.5f);
    CHECK(getP(a, cp::bandId(2, "on")) > 0.5f);
}

TEST_CASE("Factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    CalmProcessor a;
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
