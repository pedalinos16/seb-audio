#include <map>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/BandsProcessor.h"
#include "../Source/BandsEditor.h"
#include "../Source/gui/BandsGraph.h"
#include <cmath>

namespace bp = bands::params;
static void setP(BandsProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(BandsProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

TEST_CASE("Bands state round trip", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    BandsProcessor a;
    setP(a, bp::bandId(2, "on"), 1); setP(a, bp::bandId(2, "thresh"), -33.5f); setP(a, bp::bandId(2, "mode"), 3);
    setP(a, bp::bandId(2, "lo"), 2100); setP(a, bp::bandId(2, "hi"), 4300); setP(a, bp::kMix, 150); setP(a, bp::kPhase, 2);
    a.uiState.setProperty("width", 1234, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    BandsProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(getP(b, bp::bandId(2, "on")) == 1);
    CHECK(std::abs(getP(b, bp::bandId(2, "thresh")) + 33.5f) < 0.02f);
    CHECK(getP(b, bp::bandId(2, "mode")) == 3);
    CHECK(std::abs(getP(b, bp::bandId(2, "lo")) - 2100) < 3);
    CHECK(std::abs(getP(b, bp::bandId(2, "hi")) - 4300) < 5);
    CHECK(std::abs(getP(b, bp::kMix) - 150) < 0.2f);
    CHECK(getP(b, bp::kPhase) == 2);
    CHECK(int(b.uiState.getProperty("width")) == 1234);
}

TEST_CASE("Bands latency follows lookahead", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    BandsProcessor a; a.prepareToPlay(48000, 512);
    CHECK(a.getLatencySamples() == 0);
    setP(a, bp::bandId(0, "on"), 1); setP(a, bp::bandId(0, "lookahead"), 10);
    juce::AudioBuffer<float> buf(2, 512); buf.clear(); juce::MidiBuffer mid; a.processBlock(buf, mid);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(a.getLatencySamples() == 480);
    setP(a, bp::kPhase, 1); a.processBlock(buf, mid);   // linear phase: + 2048 + 512 at 48 kHz
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(a.getLatencySamples() == 480 + 2560);
    juce::AudioBuffer<double> bd(2, 512); bd.clear(); a.processBlock(bd, mid);
}

TEST_CASE("Bands editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    BandsProcessor a; a.prepareToPlay(48000, 512);
    const float lo[] = { 20, 180, 1500, 6000 }, hi[] = { 180, 1500, 6000, 20000 };
    const int modes[] = { 0, 2, 0, 4 };
    for (int b = 0; b < 4; ++b) { setP(a, bp::bandId(b, "on"), 1); setP(a, bp::bandId(b, "lo"), lo[b]); setP(a, bp::bandId(b, "hi"), hi[b]);
                                  setP(a, bp::bandId(b, "thresh"), -36.0f + 4 * b); setP(a, bp::bandId(b, "mode"), float(modes[b])); }
    setP(a, bp::bandId(2, "trig"), 1); setP(a, bp::bandId(2, "tlo"), 60); setP(a, bp::bandId(2, "thi"), 200);
    a.uiState.setProperty("selBand", 2, nullptr);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(1040, 640);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; juce::Random rng(3); double ph = 0;
    for (int k = 0; k < 200; ++k) {
        for (int i = 0; i < 512; ++i) { const float v = 0.1f * (rng.nextFloat() * 2 - 1) + 0.3f * float(std::sin(ph)); ph += 2 * 3.14159265 * 110 / 48000; buf.setSample(0, i, v); buf.setSample(1, i, v); }
        a.processBlock(buf, mid);
        if (k % 8 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(40);
    }
    // floating band card on band 2 (hover), with Solo / Mute / Bypass
    std::function<bands::ui::BandsGraph*(juce::Component*)> findGraph = [&](juce::Component* c) -> bands::ui::BandsGraph* {
        if (auto* v = dynamic_cast<bands::ui::BandsGraph*>(c)) return v;
        for (auto* ch : c->getChildren()) if (auto* v = findGraph(ch)) return v;
        return nullptr; };
    auto* graph = findGraph(ed.get());
    REQUIRE(graph != nullptr);
    graph->hoverBand(1);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    std::function<bands::ui::BandCard*(juce::Component*)> findCard = [&](juce::Component* c) -> bands::ui::BandCard* {
        if (auto* v = dynamic_cast<bands::ui::BandCard*>(c)) return v;
        for (auto* ch : c->getChildren()) if (auto* v = findCard(ch)) return v;
        return nullptr; };
    auto* card = findCard(graph);
    REQUIRE(card != nullptr);
    CHECK(card->isVisible());
    CHECK(card->getBand() == 1);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    // the card's M button mutes band 2
    for (auto* ch : card->getChildren()) if (auto* b = dynamic_cast<juce::TextButton*>(ch); b != nullptr && b->getButtonText() == "M") b->triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    CHECK(a.apvts.getRawParameterValue(bp::bandId(1, "mute"))->load() > 0.5f);
    if (auto* path = std::getenv("BANDS_SNAPSHOT")) {
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    }
}

TEST_CASE("Factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    BandsProcessor a;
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

TEST_CASE("Bands Mixing Assist: input tap and proposals", "[gui][assist]") {
    juce::ScopedJuceInitialiser_GUI init;
    BandsProcessor a; a.prepareToPlay(48000, 512);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid;
    for (int i = 0; i < 512; ++i) { buf.setSample(0, i, 0.5f); buf.setSample(1, i, -0.25f); }
    a.processBlock(buf, mid);
    std::vector<float> got(2048); CHECK(a.assistFifo.pull(got.data(), 2048) == 0);   // inactive: nothing is tapped
    a.assistActive = true;
    for (int i = 0; i < 512; ++i) { buf.setSample(0, i, 0.5f); buf.setSample(1, i, -0.25f); }
    a.processBlock(buf, mid);
    REQUIRE(a.assistFifo.pull(got.data(), 2048) == 1024);
    CHECK(got[0] == 0.5f); CHECK(got[1] == -0.25f);
    a.assistActive = false;

    a.uiState.setProperty("assistOpen", true, nullptr);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    CHECK(ed->getWidth() >= 1200);
    peq::ui::DynAssistPanel panel(peq::ui::DynAssistPanel::Host { a.apvts, a.undo, a.uiState, a.assistFifo, a.assistActive, a.currentRate,
                                                                  peq::assist::DynPlugin::Bands, [] { return 2; } });
    panel.setBounds(0, 0, peq::ui::DynAssistPanel::kWidth, 700);
    // a 100 Hz tone that swells by 18 dB for one second in three next to a steady 2 kHz tone: the low end jumps out now and then
    std::vector<float> x;
    for (int i = 0; i < 16 * 48000; ++i) {
        const float g = ((i / 48000) % 3 == 2) ? 0.3f : 0.04f;
        const float v = g * std::sin(float(2 * M_PI * 100.0 * i / 48000.0)) + 0.3f * std::sin(float(2 * M_PI * 2000.0 * i / 48000.0));
        x.push_back(v); x.push_back(v);
    }
    panel.learnFromForTest(x.data(), int(x.size() / 2), 48000.0);   // source 0: full mix
    CHECK(panel.numProposals() >= 1);
    a.undo.beginNewTransaction(); panel.applyAllForTest();
    CHECK(getP(a, bp::bandId(0, "on")) > 0.5f);
    CHECK(std::abs(getP(a, bp::bandId(0, "lo")) - 20.0f) < 1.0f); CHECK(std::abs(getP(a, bp::bandId(0, "hi")) - 200.0f) < 4.0f);
    CHECK(getP(a, bp::bandId(0, "mode")) == 0.0f);
    CHECK(getP(a, bp::bandId(0, "thresh")) < -10.0f); CHECK(getP(a, bp::bandId(0, "thresh")) > -40.0f);
    CHECK(getP(a, bp::bandId(0, "ratio")) >= 1.5f); CHECK(getP(a, bp::bandId(0, "ratio")) <= 2.0f);   // full mix: gentle
    CHECK(getP(a, bp::bandId(2, "on")) < 0.5f);   // the steady 2 kHz band is not touched
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);   // parameter values reach the value tree (and the undo manager) from a timer
    a.undo.undo();
    CHECK(getP(a, bp::bandId(0, "on")) < 0.5f);   // one proposal set = one undo step
    if (auto* path = std::getenv("BANDS_ASSIST_SNAPSHOT")) {
        a.undo.redo(); ed->setSize(1200, 640); juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f), os);
        juce::File f2(juce::String(path).replace(".png", "_panel.png")); f2.deleteFile(); juce::FileOutputStream os2(f2);
        juce::PNGImageFormat().writeImageToStream(panel.createComponentSnapshot(panel.getLocalBounds(), true, 1.0f), os2);
    }
}

int main(int argc, char** argv) { return Catch::Session().run(argc, argv); }
