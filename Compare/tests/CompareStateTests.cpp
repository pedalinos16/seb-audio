#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/CompareProcessor.h"
#include "../Source/CompareEditor.h"
#include <cmath>

namespace cpp = compare::params;
static juce::File writeWav(const juce::String& name, double rate, double seconds, float amp, double freq) {
    auto f = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(name);
    f.deleteFile();
    juce::WavAudioFormat wav; std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream>(f);
    auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions{}.withSampleRate(rate).withNumChannels(2).withBitsPerSample(24));
    REQUIRE(w != nullptr);
    const int n = int(rate * seconds); juce::AudioBuffer<float> b(2, n);
    for (int i = 0; i < n; ++i) { const float v = amp * float(std::sin(2 * 3.14159265358979 * freq * i / rate)); b.setSample(0, i, v); b.setSample(1, i, v); }
    w->writeFromAudioSampleBuffer(b, 0, n);
    return f;
}
static void setP(CompareProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }

TEST_CASE("Compare loads files, matches level, recalls state", "[state][levelmatch]") {
    juce::ScopedJuceInitialiser_GUI init;
    const auto f1 = writeWav("cmp_ref1.wav", 44100, 6, 0.5f, 1000), f2 = writeWav("cmp_ref2.wav", 48000, 6, 0.1f, 500);
    CompareProcessor a; a.prepareToPlay(48000, 512);
    a.addFiles({ f1.getFullPathName(), f2.getFullPathName() });
    REQUIRE(a.waitForLoads(20000));
    REQUIRE(a.track(0) != nullptr); REQUIRE(a.track(1) != nullptr);
    CHECK(std::abs(double(a.track(0)->length()) - 6 * 48000) < 2);   // resampled 44.1 -> 48 kHz
    // play an original at about -20 LUFS for 6 s, let the timer match the levels
    juce::AudioBuffer<float> buf(4, 480); juce::MidiBuffer mid; double ph = 0;
    for (int k = 0; k < 600; ++k) {
        for (int i = 0; i < 480; ++i) { const float v = 0.15f * float(std::sin(ph)); ph += 2 * 3.14159265 * 700 / 48000; buf.setSample(0, i, v); buf.setSample(1, i, v); buf.setSample(2, i, 0); buf.setSample(3, i, 0); }
        a.processBlock(buf, mid); if (k % 10 == 0) a.tick();
    }
    a.tick();
    {   // live analysis: the original (700 Hz sine) vs. ref1 (1 kHz sine) -> level line strongly positive around 1 kHz, negative at 700 Hz
        setP(a, cpp::kSelected, 0);
        auto tri = a.analysis(1);
        for (int w = 0; w < 50 && tri.origFrames <= 20; ++w) { juce::Thread::sleep(100); tri = a.analysis(1); }   // analysis thread may lag on slow machines
        int b700 = 0, b1k = 0; for (int k = 0; k < compare::kLineBands; ++k) { if (std::abs(std::log(compare::lineBandFreq(k) / 700)) < std::abs(std::log(compare::lineBandFreq(b700) / 700))) b700 = k;
            if (std::abs(std::log(compare::lineBandFreq(k) / 1000)) < std::abs(std::log(compare::lineBandFreq(b1k) / 1000))) b1k = k; }
        std::printf("live analysis: %d original frames, level line 700 Hz %.1f dB, 1 kHz %.1f dB\n", tri.origFrames, tri.line[size_t(b700)], tri.line[size_t(b1k)]);
        CHECK(tri.origFrames > 20); CHECK(tri.haveRef); CHECK(tri.line[size_t(b700)] < -6); CHECK(tri.line[size_t(b1k)] > 6);
    }
    const double orig = a.engine.origMeter.integrated.load();
    const double heard0 = a.slotInfo[0].lufsWhole + a.slotInfo[0].gainDb, heard1 = a.slotInfo[1].lufsWhole + a.slotInfo[1].gainDb;
    std::printf("original %.2f LUFS, ref1 %.2f + %.2f, ref2 %.2f + %.2f -> %.2f / %.2f\n", orig, a.slotInfo[0].lufsWhole, a.slotInfo[0].gainDb, a.slotInfo[1].lufsWhole, a.slotInfo[1].gainDb, heard0, heard1);
    CHECK(std::abs(heard0 - orig) < 0.1); CHECK(std::abs(heard1 - orig) < 0.1);
    // loops, names, state
    a.renameSlot(0, "My Ref"); a.addLoop(0, 48000, 96000); a.activateLoop(0, 0); setP(a, cpp::kMirror, 1);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    CompareProcessor b; b.prepareToPlay(48000, 512); b.setStateInformation(mb.getData(), int(mb.getSize()));
    REQUIRE(b.waitForLoads(20000));
    CHECK(b.track(0) != nullptr); CHECK(b.track(1) != nullptr);
    CHECK(b.slotInfo[0].name == "My Ref"); CHECK(b.slotInfo[0].loops.size() == 1); CHECK(b.slotInfo[0].activeLoop == 0);
    CHECK(b.apvts.getRawParameterValue(cpp::kMirror)->load() > 0.5f);
    CHECK(std::abs(b.slotInfo[1].gainDb - a.slotInfo[1].gainDb) < 0.01f);
    // removing a track is safe while audio runs
    b.removeSlot(0);
    for (int k = 0; k < 10; ++k) { b.processBlock(buf, mid); b.tick(); }
    CHECK(b.track(0) == nullptr);
    f1.deleteFile(); f2.deleteFile();
}

TEST_CASE("Compare editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    const auto f1 = writeWav("cmp_gui1.wav", 48000, 8, 0.4f, 900), f2 = writeWav("cmp_gui2.wav", 48000, 8, 0.2f, 300);
    CompareProcessor a; a.prepareToPlay(48000, 480);
    a.addFiles({ f1.getFullPathName(), f2.getFullPathName() }); REQUIRE(a.waitForLoads(20000));
    a.renameSlot(0, "Reference Master"); a.addLoop(0, 48000, 3 * 48000); a.addLoop(0, 4 * 48000, 6 * 48000); a.activateLoop(0, 1);
    setP(a, cpp::kSoloLo, 300); setP(a, cpp::kSoloHi, 1200); setP(a, cpp::kSoloOn, 1); a.uiState.setProperty("soloBand", true, nullptr);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor()); ed->setSize(980, 680);
    juce::AudioBuffer<float> buf(4, 480); juce::MidiBuffer mid; juce::Random rng(5); double ph = 0;
    for (int k = 0; k < 800; ++k) {
        for (int i = 0; i < 480; ++i) { const float v = 0.2f * float(std::sin(ph)) + 0.05f * (rng.nextFloat() * 2 - 1); ph += 2 * 3.14159265 * 120 / 48000;
            buf.setSample(0, i, v); buf.setSample(1, i, v * 0.8f + 0.03f * (rng.nextFloat() * 2 - 1)); buf.setSample(2, i, 0); buf.setSample(3, i, 0); }
        a.processBlock(buf, mid); if (k % 5 == 0) { a.tick(); juce::MessageManager::getInstance()->runDispatchLoopUntil(5); }
    }
    juce::Thread::sleep(200); juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f); CHECK(img.isValid());
    if (auto* path = std::getenv("COMPARE_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
    ed.reset(); f1.deleteFile(); f2.deleteFile();
}

int main(int argc, char** argv) { return Catch::Session().run(argc, argv); }
