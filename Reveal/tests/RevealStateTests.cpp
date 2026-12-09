#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/RevealProcessor.h"
#include "../Source/RevealEditor.h"
#include <atomic>
#include <new>

// ---- allocation counter (real-time safety check of processBlock) ------------------------------------------------
// counted only on the thread that calls processBlock (the audio thread); the analysis thread may allocate
static thread_local bool gCount = false;
static std::atomic<int> gAllocs { 0 };
void* operator new(std::size_t n) { if (gCount) gAllocs.fetch_add(1); if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

static void setP(RevealProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(RevealProcessor& p, const juce::String& id) { auto* q = p.apvts.getParameter(id); return q->convertFrom0to1(q->getValue()); }

static void enableSidechain(RevealProcessor& p) {
    auto l = p.getBusesLayout();
    if (l.inputBuses.size() > 1) { l.inputBuses.getReference(1) = juce::AudioChannelSet::stereo(); p.setBusesLayout(l); }
}

TEST_CASE("Reveal state round trip", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    RevealProcessor a;
    setP(a, reveal::params::kMode, 1); setP(a, reveal::params::kCalSpl, 83); setP(a, reveal::params::kAnalysis, 2);
    a.uiState.setProperty("axis", 2, nullptr); a.uiState.setProperty("trackName", "Gtr L", nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    RevealProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(getP(b, reveal::params::kMode) == 1);
    CHECK(getP(b, reveal::params::kCalSpl) == 83);
    CHECK(getP(b, reveal::params::kAnalysis) == 2);
    CHECK(int(b.uiState.getProperty("axis")) == 2);
    CHECK(b.displayName() == "Gtr L");
}

TEST_CASE("Reveal parameter texts at min, max, default and near zero", "[format]") {
    juce::ScopedJuceInitialiser_GUI init;
    RevealProcessor a;
    for (auto* prm : a.getParameters()) {
        auto* r = dynamic_cast<juce::RangedAudioParameter*>(prm); REQUIRE(r != nullptr);
        INFO(r->getParameterID() << ": min " << r->getText(0.0f, 64) << ", max " << r->getText(1.0f, 64) << ", default " << r->getText(r->getDefaultValue(), 64));
        for (float v01 : { 0.0f, 1.0f, r->getDefaultValue(), 1.0e-6f, 0.5f }) {
            const auto t = r->getText(v01, 64);
            INFO(r->getParameterID() << " @ " << v01 << " -> " << t);
            CHECK(t.isNotEmpty());
            CHECK(!t.contains("e-")); CHECK(!t.contains("e+"));
            CHECK(!t.startsWith("-0"));
        }
    }
    auto* cal = a.apvts.getParameter(reveal::params::kCalSpl);
    CHECK(cal->getText(0.0f, 64) == "70 dB SPL"); CHECK(cal->getText(1.0f, 64) == "110 dB SPL"); CHECK(cal->getText(cal->getDefaultValue(), 64) == "90 dB SPL");
    CHECK(a.apvts.getParameter(reveal::params::kMode)->getText(0.0f, 64) == "Cut Masker");
    CHECK(a.apvts.getParameter(reveal::params::kMode)->getText(1.0f, 64) == "Lift Target");
    auto txt = [&](const juce::String& id, float real) { auto* r = dynamic_cast<juce::RangedAudioParameter*>(a.apvts.getParameter(id)); return r->getText(r->convertTo0to1(real), 64); };
    CHECK(txt(reveal::params::kAmount, 0) == "0 %"); CHECK(txt(reveal::params::kAmount, 100) == "100 %"); CHECK(txt(reveal::params::kAmount, 0.04f) == "0 %");
    CHECK(txt(reveal::params::kAttack, 1) == "1.0 ms"); CHECK(txt(reveal::params::kAttack, 200) == "200 ms"); CHECK(txt(reveal::params::kRelease, 2000) == "2.00 s");
    CHECK(txt(reveal::params::kMaxCut, 0) == "0.0 dB"); CHECK(txt(reveal::params::kMaxCut, 24) == "24.0 dB"); CHECK(txt(reveal::params::kMaxLift, 0.01f) == "0.0 dB");
    CHECK(txt(reveal::params::kFreqLo, 20) == "20 Hz"); CHECK(txt(reveal::params::kFreqHi, 20000) == "20.0 kHz"); CHECK(txt(reveal::params::kFreqHi, 12000) == "12.0 kHz");
    CHECK(txt(reveal::params::kOutput, 0) == "0.0 dB"); CHECK(txt(reveal::params::kOutput, -0.004f) == "0.0 dB"); CHECK(txt(reveal::params::kOutput, 24) == "+24.0 dB");
    CHECK(txt(reveal::params::kOutput, -24) == "-24.0 dB"); CHECK(txt(reveal::params::kMix, 100) == "100 %");
    CHECK(txt(reveal::params::kListen, 1) == "Delta"); CHECK(txt(reveal::params::kEngine, 1) == "Linear Phase");
}

TEST_CASE("Reveal processBlock: no allocations; transparent at amount 0; latency follows the engine", "[audio]") {
    juce::ScopedJuceInitialiser_GUI init;
    RevealProcessor a; enableSidechain(a);
    a.prepareToPlay(48000, 512);
    CHECK(a.getLatencySamples() == 0);
    juce::AudioBuffer<float> buf(4, 512); juce::MidiBuffer mid; juce::Random rng(1);
    for (float amount : { 50.0f, 0.0f }) {
        setP(a, reveal::params::kAmount, amount);
        for (int k = 0; k < 260; ++k) {
            for (int c = 0; c < 4; ++c) for (int i = 0; i < 512; ++i) buf.setSample(c, i, rng.nextFloat() * 0.5f - 0.25f);
            juce::AudioBuffer<float> ref; ref.makeCopyOf(buf);
            gAllocs = 0; gCount = true;
            a.processBlock(buf, mid);
            gCount = false;
            CHECK(gAllocs.load() == 0);
            if (amount == 0.0f && k > 240)   // after the release (2.5 s): bit-exact pass-through
                for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) REQUIRE(buf.getSample(c, i) == ref.getSample(c, i));
        }
    }
    setP(a, reveal::params::kEngine, 1);
    a.processBlock(buf, mid);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(a.getLatencySamples() == 2048);
    setP(a, reveal::params::kEngine, 0);
    a.processBlock(buf, mid);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(a.getLatencySamples() == 0);
}

TEST_CASE("Reveal editor renders with analysis data (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    RevealProcessor a; enableSidechain(a); a.prepareToPlay(48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(1180, 780);
    juce::AudioBuffer<float> buf(4, 512); juce::MidiBuffer mid; juce::Random rng(7); double ph = 0, lp1 = 0, lp2 = 0;
    for (int k = 0; k < 300; ++k) {
        for (int i = 0; i < 512; ++i) {
            const double w = rng.nextFloat() * 2 - 1; lp1 += 0.3 * (w - lp1); lp2 += 0.3 * (lp1 - lp2);
            double v = 0; for (int h = 1; h <= 10; ++h) v += 0.03 / h * std::sin(ph * h);   // vocal-like target (side chain)
            ph += 2 * 3.14159265 * (200 + 20 * std::sin(k * 0.05)) / 48000;
            buf.setSample(0, i, float(0.25 * lp2)); buf.setSample(1, i, float(0.25 * lp2));   // guitar-like masker (main)
            buf.setSample(2, i, float(v)); buf.setSample(3, i, float(v));
        }
        a.processBlock(buf, mid);
        if (k % 4 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    auto* re = dynamic_cast<RevealEditor*>(ed.get()); REQUIRE(re != nullptr);
    const auto lines = re->readoutLines();
    for (auto& l : lines) { INFO(l); CHECK(!l.contains("e-")); CHECK(!l.contains("e+")); }
    CHECK(lines[1].contains("sone"));
    if (auto* path = std::getenv("REVEAL_SNAPSHOT")) {
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    }
}

TEST_CASE("Reveal instances of one group share the calibration and see each other; Track role view", "[bus]") {
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String grp = "state-test-" + juce::String(juce::Time::currentTimeMillis());
    RevealProcessor a, b;
    a.uiState.setProperty("group", grp, nullptr); b.uiState.setProperty("group", grp, nullptr);
    a.uiState.setProperty("trackName", "Lead Vocal", nullptr); b.uiState.setProperty("trackName", "Gtr", nullptr);
    b.uiState.setProperty("role", 0, nullptr);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
    setP(a, reveal::params::kCalSpl, 84);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(500);
    CHECK(getP(b, reveal::params::kCalSpl) == 84);
    maskcore::bus::InstanceInfo inf[maskcore::bus::kSlots];
    const int n = a.bus.list(inf, maskcore::bus::kSlots);
    REQUIRE(n == 1);
    CHECK(inf[0].name == "Gtr"); CHECK(inf[0].role == maskcore::bus::Role::Track); CHECK(inf[0].alive);
    b.prepareToPlay(48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed(b.createEditor());
    ed->setSize(1180, 780);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    if (auto* path = std::getenv("REVEAL_TRACK_SNAPSHOT")) {
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    }
    maskcore::bus::SharedBus::removeRegion(grp.toStdString());
}

TEST_CASE("Reveal session view: two instances, matrix, conflicts and one-click suggestion", "[gui][session]") {
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String grp = "session-test-" + juce::String(juce::Time::currentTimeMillis());
    RevealProcessor voc, gtr;
    voc.uiState.setProperty("group", grp, nullptr); gtr.uiState.setProperty("group", grp, nullptr);
    voc.uiState.setProperty("trackName", "Lead Vocal", nullptr); gtr.uiState.setProperty("trackName", "Guitars", nullptr);
    gtr.uiState.setProperty("role", 0, nullptr); voc.uiState.setProperty("view", 1, nullptr);
    voc.prepareToPlay(48000, 512); gtr.prepareToPlay(48000, 512);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    std::unique_ptr<juce::AudioProcessorEditor> ed(voc.createEditor());
    ed->setSize(1180, 780);
    juce::AudioBuffer<float> bv(4, 512), bg(4, 512); juce::MidiBuffer mid; juce::Random rng(3);
    double ph = 0, l1 = 0, l2 = 0;
    for (int k = 0; k < 900; ++k) {   // ~9.6 s
        for (int i = 0; i < 512; ++i) {
            const double t = (k * 512 + i) / 48000.0;
            const double env = std::fmod(t, 0.4) < 0.28 ? 1.0 : 0.0;
            double v = 0; for (int h = 1; h <= 14; ++h) v += 0.04 / h * std::sin(ph * h) * (1.0 + 2.0 / (1 + std::pow((h * 210 - 1000) / 300.0, 2)));
            ph += 2 * 3.14159265 * 210 / 48000;
            const double w = rng.nextFloat() * 2 - 1; l1 += 0.25 * (w - l1); l2 += 0.25 * (l1 - l2);
            for (int c = 0; c < 2; ++c) { bv.setSample(c, i, float(env * v)); bg.setSample(c, i, float(0.35 * l2)); bv.setSample(c + 2, i, 0); bg.setSample(c + 2, i, 0); }
        }
        gtr.processBlock(bg, mid); voc.processBlock(bv, mid);
        if (k % 3 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(500);
    auto* re = dynamic_cast<RevealEditor*>(ed.get()); REQUIRE(re != nullptr);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    if (auto* path = std::getenv("REVEAL_SESSION_SNAPSHOT")) {
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    }
    const auto lines = re->readoutLines();
    for (auto& l : lines) INFO(l);
    REQUIRE(lines.size() > 4);
    CHECK(lines[0].contains("Lead Vocal"));
    // one-click: the guitar instance receives the suggestion through the bus mailbox
    const float frBefore = getP(gtr, reveal::params::kFreqLo), cutBefore = getP(gtr, reveal::params::kMaxCut);
    maskcore::bus::SharedBus::Command cmd; cmd.from = voc.bus.slotIndex(); cmd.freqLo = 500; cmd.freqHi = 4000; cmd.maxCut = 7; cmd.amount = 70; cmd.sensitivity = 50;
    REQUIRE(voc.sendSuggestion(gtr.bus.slotIndex(), gtr.bus.token(), cmd));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
    CHECK(std::abs(getP(gtr, reveal::params::kFreqLo) - 500) < 2);
    CHECK(std::abs(getP(gtr, reveal::params::kFreqHi) - 4000) < 10);
    CHECK(std::abs(getP(gtr, reveal::params::kMaxCut) - 7) < 0.05f);
    CHECK(gtr.lastReceived.isNotEmpty());
    // the Analyzer sees what the guitar's Reveal does now and that LOWER set it; UNDO LOWER restores the values before it
    CHECK(gtr.suggestionState() == 1);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);   // the guitar instance publishes its state in its timer
    maskcore::bus::UnmaskState u;
    REQUIRE(voc.bus.unmaskState(gtr.bus.slotIndex(), gtr.bus.token(), u));
    CHECK((u.flags & maskcore::bus::UnmaskState::kBySuggestion) != 0);
    CHECK(u.from == voc.bus.slotIndex());
    CHECK(std::abs(u.maxCut - 7) < 0.05f);
    CHECK(gtr.suggestionText().contains("Lead Vocal"));
    if (auto* path = std::getenv("REVEAL_LOWER_SNAPSHOT")) {   // after LOWER: the Analyzer's conflict list and the guitar's window
        juce::MessageManager::getInstance()->runDispatchLoopUntil(1200);   // the conflict list refreshes once a second
        auto i1 = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(i1, os);
        std::unique_ptr<juce::AudioProcessorEditor> ge(gtr.createEditor()); ge->setSize(1180, 780);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
        juce::File f2(juce::String(path).replace(".png", "_masker.png")); f2.deleteFile(); juce::FileOutputStream os2(f2);
        juce::PNGImageFormat().writeImageToStream(ge->createComponentSnapshot(ge->getLocalBounds(), true, 1.0f), os2);
    }
    setP(gtr, reveal::params::kMaxCut, 5.0f);                          // adjusted by hand
    CHECK(gtr.suggestionState() == 2);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    REQUIRE(voc.bus.unmaskState(gtr.bus.slotIndex(), gtr.bus.token(), u));
    CHECK((u.flags & maskcore::bus::UnmaskState::kChangedByHand) != 0);
    maskcore::bus::SharedBus::Command undoCmd; undoCmd.kind = 1; undoCmd.from = voc.bus.slotIndex();
    REQUIRE(voc.sendSuggestion(gtr.bus.slotIndex(), gtr.bus.token(), undoCmd));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
    CHECK(gtr.suggestionState() == 0);
    CHECK(std::abs(getP(gtr, reveal::params::kFreqLo) - frBefore) < 0.5f);
    CHECK(std::abs(getP(gtr, reveal::params::kMaxCut) - cutBefore) < 0.05f);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    REQUIRE(voc.bus.unmaskState(gtr.bus.slotIndex(), gtr.bus.token(), u));
    CHECK((u.flags & maskcore::bus::UnmaskState::kBySuggestion) == 0);
    ed.reset();
    maskcore::bus::SharedBus::removeRegion(grp.toStdString());
}

TEST_CASE("Reveal listening settings: group-wide, profiles keep their own level, stereo Auto follows the profile", "[listening]") {
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String grp = "listen-test-" + juce::String(juce::Time::currentTimeMillis());
    RevealProcessor a, b;
    a.uiState.setProperty("group", grp, nullptr); b.uiState.setProperty("group", grp, nullptr);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    // defaults: Auto Normal, monitors, psychoacoustic; stereo analysis Auto -> Mono on monitors
    CHECK(a.autoLevel()); CHECK(!a.headphones()); CHECK(a.analysis.stereo.load() == int(maskcore::StereoAnalysis::Mono));
    setP(a, reveal::params::kListening, 1); setP(a, reveal::params::kLevelMode, 3); setP(a, reveal::params::kCalSplHp, 96);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(500);
    CHECK(b.headphones()); CHECK(!b.autoLevel()); CHECK(getP(b, reveal::params::kCalSplHp) == 96);
    CHECK(b.analysis.stereo.load() == int(maskcore::StereoAnalysis::LeftRight));   // headphones: each ear one channel
    CHECK(b.effectiveCal.load() == 96.0f); CHECK(b.analysis.headphones.load());
    setP(b, reveal::params::kListening, 0); setP(b, reveal::params::kCalSpl, 84);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(500);
    CHECK(!a.headphones()); CHECK(a.effectiveCal.load() == 84.0f);   // monitors keep their own level
    setP(a, reveal::params::kModel, 1);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(500);
    CHECK(b.levelModel()); CHECK(b.analysis.levelModel.load());
    maskcore::bus::SharedBus::removeRegion(grp.toStdString());
}

TEST_CASE("Reveal calibration assistant: reference noise level, input meter, measured SPL -> calibration", "[calibration]") {
    juce::ScopedJuceInitialiser_GUI init;
    RevealProcessor a; enableSidechain(a); a.prepareToPlay(48000, 512);
    juce::AudioBuffer<float> buf(4, 512); juce::MidiBuffer mid;
    a.calNoise = true;
    double ms = 0; int cnt = 0; double ph = 0; bool same = true;
    for (int k = 0; k < 400; ++k) {   // 4.3 s; input: sine with RMS -20 dBFS (re a full-scale sine) = amplitude 0.1
        for (int i = 0; i < 512; ++i) {
            const float v = float(0.1 * std::sin(ph)); ph += 2 * 3.14159265358979 * 1000 / 48000;
            buf.setSample(0, i, v); buf.setSample(1, i, v); buf.setSample(2, i, 0); buf.setSample(3, i, 0);
        }
        gAllocs = 0; gCount = true; a.processBlock(buf, mid); gCount = false; CHECK(gAllocs.load() == 0);
        if (k > 100) for (int i = 0; i < 512; ++i) { ms += double(buf.getSample(0, i)) * buf.getSample(0, i); ++cnt; same &= buf.getSample(0, i) == buf.getSample(1, i); }
    }
    const double noiseDb = 10 * std::log10(ms / cnt / 0.5);
    std::printf("reference noise %.2f dBFS RMS (re full-scale sine)\n", noiseDb);
    CHECK(std::abs(noiseDb + 20.0) < 0.3); CHECK(same);
    a.calNoise = false; a.processBlock(buf, mid);
    CHECK(buf.getSample(0, 100) != 0.0f);   // noise off: audio again
    a.applyMeasuredSpl(72.0f);
    CHECK(getP(a, reveal::params::kCalSpl) == 92); CHECK(!a.autoLevel());
    setP(a, reveal::params::kListening, 1); a.applyMeasuredSpl(81.0f);
    CHECK(getP(a, reveal::params::kCalSplHp) == 101); CHECK(getP(a, reveal::params::kCalSpl) == 92);
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor());
    ed->setSize(1180, 780);
    if (auto* re = dynamic_cast<RevealEditor*>(ed.get())) {
        for (auto* c : re->getChildren()) if (auto* cp = dynamic_cast<reveal::ui::CalibrationPanel*>(c)) cp->setVisible(true);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    if (auto* path = std::getenv("REVEAL_CAL_SNAPSHOT")) {
        juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    }
}

int main(int argc, char* argv[]) { return Catch::Session().run(argc, argv); }
