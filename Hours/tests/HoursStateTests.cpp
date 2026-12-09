#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "../Source/HoursProcessor.h"

namespace {
struct Env {   // private journal folder per test
    juce::TemporaryFile dir;
    Env() { dir.getFile().createDirectory(); setVar(dir.getFile().getFullPathName().toRawUTF8()); }
    ~Env() { dir.getFile().deleteRecursively(); setVar(nullptr); }
    static void setVar(const char* v) {   // nullptr: remove
#ifdef _WIN32
        _putenv_s("HOURS_JOURNAL_DIR", v ? v : "");
#else
        if (v) setenv("HOURS_JOURNAL_DIR", v, 1); else unsetenv("HOURS_JOURNAL_DIR");
#endif
    }
};
void run(HoursProcessor& p, double& now, int seconds, hours::Inputs in = {}) {
    p.inputs = [in] { return in; };
    for (int i = 0; i < seconds; ++i) { now += 1; p.tickForTest(); }
}
}

TEST_CASE("Hours: state round trip with settings and log", "[state]") {
    juce::ScopedJuceInitialiser_GUI init; Env env;
    double now = 1'800'000'000;
    HoursProcessor a; a.clock = [&] { return now; };
    a.projectName = "Song A"; a.rate = 50; a.budgetHours = 10; a.taskNames.set(2, "Comping");
    run(a, now, 121); a.tracker.task = 3; run(a, now, 61); a.tracker.addManual(now, 600, "meeting");
    juce::MemoryBlock mb; a.getStateInformation(mb);
    HoursProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(b.projectId == a.projectId); CHECK(b.projectName == "Song A"); CHECK(b.rate == 50); CHECK(b.budgetHours == 10); CHECK(b.taskNames[2] == "Comping");
    CHECK(b.tracker.total() == Catch::Approx(a.tracker.total())); CHECK(b.tracker.segments.size() == 3);
    CHECK(b.tracker.taskTotal(3) == Catch::Approx(61 + 600)); CHECK(b.tracker.segments.back().note == "meeting");
    CHECK(b.recoveredSeconds == 0);
}

TEST_CASE("Hours: time counted after the last save is recovered from the journal", "[state]") {
    juce::ScopedJuceInitialiser_GUI init; Env env;
    double now = 1'800'000'000;
    juce::MemoryBlock saved;
    {
        HoursProcessor a; a.clock = [&] { return now; };
        run(a, now, 100); a.getStateInformation(saved);   // project saved after 99 s
        run(a, now, 200);                                 // ... then 200 s more work, closed without saving
    }
    HoursProcessor b; b.clock = [&] { return now; }; b.setStateInformation(saved.getData(), int(saved.getSize()));
    CHECK(b.tracker.total() == Catch::Approx(299).margin(1)); CHECK(b.recoveredSeconds == Catch::Approx(200).margin(1));
}

TEST_CASE("Hours: only one instance per project counts; audio passes untouched", "[state]") {
    juce::ScopedJuceInitialiser_GUI init; Env env;
    double now = 1'800'000'000;
    HoursProcessor a; a.clock = [&] { return now; };
    juce::MemoryBlock mb; a.getStateInformation(mb);
    HoursProcessor dup; dup.clock = [&] { return now; }; dup.setStateInformation(mb.getData(), int(mb.getSize()));   // duplicated track
    CHECK(a.isLeader()); CHECK_FALSE(dup.isLeader());
    run(a, now, 31); run(dup, now, 31);
    CHECK(a.tracker.total() == Catch::Approx(30)); CHECK(dup.tracker.total() == Catch::Approx(0));
    CHECK(dup.tracker.status() == hours::Status::OtherInstance);
    a.prepareToPlay(48000, 256); juce::AudioBuffer<float> buf(2, 256); juce::MidiBuffer mid;
    for (int i = 0; i < 256; ++i) { buf.setSample(0, i, 0.25f * float(i % 7)); buf.setSample(1, i, -0.1f); }
    juce::AudioBuffer<float> ref(buf); a.processBlock(buf, mid);
    for (int i = 0; i < 256; ++i) { CHECK(buf.getSample(0, i) == ref.getSample(0, i)); CHECK(buf.getSample(1, i) == ref.getSample(1, i)); }
    CHECK(a.getLatencySamples() == 0);
}

TEST_CASE("Hours editor renders (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init; Env env;
    double now = 1'800'000'000;
    HoursProcessor a; a.clock = [&] { return now; }; a.projectName = juce::String::fromUTF8("Album – Track 3"); a.rate = 45; a.budgetHours = 12; a.tracker.who = "Seb";
    hours::Inputs in; a.inputs = [&] { return in; };
    for (int k = 0; k < 4; ++k) { a.tracker.task = k; for (int i = 0; i < 2400 + 900 * k; ++i) { now += 1; a.tickForTest(); } now += 1800; }
    a.tracker.task = 3; a.tracker.addManual(now, 1200, "client call");
    for (int i = 0; i < 400; ++i) { now += 1; a.tickForTest(); }
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor()); ed->setSize(1000, 660);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(700);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f); CHECK(img.isValid());
    if (auto* path = std::getenv("HOURS_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
}

int main(int argc, char** argv) { return Catch::Session().run(argc, argv); }
