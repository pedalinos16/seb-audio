#include <map>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/RiderProcessor.h"
#include "../Source/RiderEditor.h"
#include <cmath>

namespace rp = rider::params;
static void setP(RiderProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(RiderProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

// records what a host would record: gesture begin/end and value changes of the rider fader
struct HostSpy : juce::AudioProcessorListener {
    int begins = 0, ends = 0, changes = 0; float last = 0; int faderIndex = -1;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int idx, float v) override { if (idx == faderIndex) { ++changes; last = v; } }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int idx) override { if (idx == faderIndex) ++begins; }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int idx) override { if (idx == faderIndex) ++ends; }
};

TEST_CASE("Rider state round trip", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    RiderProcessor a; setP(a, rp::kTarget, -18.5f); setP(a, rp::kAttack, 1); setP(a, rp::kRangeMax, 9);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    RiderProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(std::abs(getP(b, rp::kTarget) + 18.5f) < 0.02f); CHECK(getP(b, rp::kAttack) == 1); CHECK(std::abs(getP(b, rp::kRangeMax) - 9) < 0.02f);
}

TEST_CASE("Write mode sends the ride to the host as automation", "[automation]") {
    juce::ScopedJuceInitialiser_GUI init;
    RiderProcessor a; a.prepareToPlay(48000, 480);
    HostSpy spy; spy.faderIndex = a.apvts.getParameter(rp::kFader)->getParameterIndex(); a.addListener(&spy);
    setP(a, rp::kMode, 1);   // Write
    juce::AudioBuffer<float> buf(4, 480); juce::MidiBuffer mid; double ph = 0;
    for (int k = 0; k < 400; ++k) {   // 4 s of a -33 dBFS-ish tone: rides up towards -21
        for (int i = 0; i < 480; ++i) { const float v = 0.03f * float(std::sin(ph)); ph += 2 * 3.14159265 * 300 / 48000; buf.setSample(0, i, v); buf.setSample(1, i, v); buf.setSample(2, i, 0); buf.setSample(3, i, 0); }
        a.processBlock(buf, mid); if (k % 3 == 0) a.timerTick();
    }
    const float ride = a.engine.rideDb.load(), recorded = a.apvts.getParameter(rp::kFader)->convertFrom0to1(spy.last);
    setP(a, rp::kMode, 2); a.timerTick();   // Read: gesture closes
    std::printf("write: %d gestures begun, %d ended, %d values sent, last %.2f dB (ride %.2f dB)\n", spy.begins, spy.ends, spy.changes, recorded, ride);
    CHECK(spy.begins == 1); CHECK(spy.ends == 1); CHECK(spy.changes > 50); CHECK(std::abs(recorded - ride) < 0.2f); CHECK(ride > 3.0f);
    a.removeListener(&spy);
}

TEST_CASE("Rider editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    RiderProcessor a; a.prepareToPlay(48000, 480);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor()); ed->setSize(940, 600);
    juce::AudioBuffer<float> buf(4, 480); juce::MidiBuffer mid; double ph = 0; juce::Random rng(2);
    for (int k = 0; k < 1100; ++k) {
        const double t = k * 0.01;
        const float env = float((std::fmod(t, 2.5) < 1.8 ? 1.0 : 0.0) * (0.03 + 0.06 * (0.5 + 0.5 * std::sin(t * 1.7))));
        for (int i = 0; i < 480; ++i) { const float v = env * float(std::sin(ph) + 0.3 * std::sin(2.3 * ph)); ph += 2 * 3.14159265 * 220 / 48000;
            const float m = 0.05f * (rng.nextFloat() * 2 - 1) * float(1.0 + 0.5 * std::sin(t * 0.5)); buf.setSample(0, i, v); buf.setSample(1, i, v); buf.setSample(2, i, m); buf.setSample(3, i, m); }
        a.processBlock(buf, mid); if (k % 3 == 0) { a.timerTick(); juce::MessageManager::getInstance()->runDispatchLoopUntil(5); }
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f); CHECK(img.isValid());
    if (auto* path = std::getenv("RIDER_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
}

TEST_CASE("Factory presets: valid ids and ranges, apply and reset", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    RiderProcessor a;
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
