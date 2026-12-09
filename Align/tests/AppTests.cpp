// Align app tests (JUCE): batch session (B4), background job + cancel (B3), real-time player, state save / restore,
// editor (inactive controls greyed, snapshot -> ALIGN_SNAPSHOT=path.png).
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/catch_approx.hpp>
#include "AlignTestUtil.h"
#include "AlignEditor.h"
#include "AlignProcessor.h"

using namespace aligntest;
namespace ap = align::params;

namespace {
juce::File tmpDir() {
    auto d = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("align_app_tests");
    d.createDirectory(); return d;
}
juce::File writeTmp(const juce::String& name, const std::vector<float>& x, double rate = kFs) {
    const auto f = tmpDir().getChildFile(name);
    align::Audio a; a.rate = rate; a.ch.push_back(x);
    align::writeWav(f.getFullPathName().toStdString(), a, 32);
    return f;
}
// guide + n dubs (same text, known warps)
std::vector<juce::File> makeSet(int n, double seconds, unsigned seed = 21) {
    const Speech g = makeSpeech(seed, seconds);
    std::vector<juce::File> files{ writeTmp("guide.wav", g.x) };
    for (int k = 0; k < n; ++k) {
        const Speech base = makeSpeech(seed, seconds, 1.0 + 0.01 * k, 0.2);
        const auto inv = inverseMap(randomOffsetMs(seed + 100 + unsigned(k), seconds, 70), 0.001);
        const auto d = align::renderAligned(mono(base.x), inv, base.x.size());
        files.push_back(writeTmp("dub" + juce::String(k + 1) + ".wav", d.ch[0]));
    }
    return files;
}
void setP(AlignProcessor& p, const char* id, float v) {
    auto* prm = p.apvts.getParameter(id); prm->setValueNotifyingHost(prm->convertTo0to1(v));
}
} // namespace

TEST_CASE("B4 batch: one guide, many dubs -> all aligned and exported", "[batch]") {
    juce::ScopedJuceInitialiser_GUI init;
    const auto files = makeSet(3, 6.0);
    align::AlignSession s;
    REQUIRE(s.setGuide(files[0]).isEmpty());
    for (size_t k = 1; k < files.size(); ++k) REQUIRE(s.addDub(files[k]).isEmpty());
    s.process({});
    REQUIRE(s.waitUntilIdle(60000));
    const auto list = s.dubs();
    REQUIRE(list.size() == 3);
    for (const auto& d : list) {
        CHECK(d.state == align::DubItem::State::Done);
        REQUIRE(d.result);
        CHECK(d.result->aligned.frames() == s.guide().audio->frames());
    }
    CHECK(s.guide().analysed);
    // processing again with the same parameters does nothing; changed parameters mark the results stale
    s.process({}); CHECK(!s.isBusy());
    align::AlignParams p2; p2.flexibility = 90;
    s.markStale(p2);
    for (const auto& d : s.dubs()) CHECK(d.state == align::DubItem::State::Stale);
    s.process(p2); REQUIRE(s.waitUntilIdle(60000));
    for (const auto& d : s.dubs()) { CHECK(d.state == align::DubItem::State::Done); CHECK(d.used.flexibility == 90); }
    const auto out = tmpDir().getChildFile("export");
    out.deleteRecursively();
    juce::String err;
    CHECK(s.exportAligned(out, 24, err) == 3);
    CHECK(err.isEmpty());
    for (int k = 1; k <= 3; ++k) {
        const auto f = out.getChildFile("dub" + juce::String(k) + "_aligned.wav");
        REQUIRE(f.existsAsFile());
        const auto a = align::readWav(f.getFullPathName().toStdString());
        CHECK(a.frames() == s.guide().audio->frames());
    }
}

TEST_CASE("B3 background job: progress and cancel", "[job]") {
    juce::ScopedJuceInitialiser_GUI init;
    const Speech g = makeSpeech(31, 90.0);
    const auto gf = writeTmp("long_guide.wav", g.x), df = writeTmp("long_dub.wav", g.x);
    align::AlignSession s;
    REQUIRE(s.setGuide(gf).isEmpty()); REQUIRE(s.addDub(df).isEmpty());
    REQUIRE(s.waitUntilIdle(60000));
    s.process({});
    // wait until the job runs, then cancel
    for (int i = 0; i < 500 && s.dubs()[0].state != align::DubItem::State::Running; ++i) juce::Thread::sleep(2);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    s.cancel();
    REQUIRE(s.waitUntilIdle(5000));
    const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
    INFO("cancel took " << ms << " ms");
    CHECK(ms < 1500);
    CHECK(s.dubs()[0].state == align::DubItem::State::Cancelled);
    // a new process call after a cancel works
    s.process({}); REQUIRE(s.waitUntilIdle(120000));
    CHECK(s.dubs()[0].state == align::DubItem::State::Done);
}

TEST_CASE("player: monitor modes, bypass, real-time callback", "[player]") {
    juce::ScopedJuceInitialiser_GUI init;
    const auto files = makeSet(1, 4.0, 41);
    AlignProcessor p;
    p.prepareToPlay(kFs, 512);
    REQUIRE(p.session.setGuide(files[0]).isEmpty()); REQUIRE(p.session.addDub(files[1]).isEmpty());
    p.processAll(); REQUIRE(p.session.waitUntilIdle(60000));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    p.refreshPlaySet();
    const auto g = p.session.guide().audio; const auto d = p.session.dubs()[0];
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid;
    auto render = [&](int mode, bool byp) {
        setP(p, ap::kMonitor, float(mode)); setP(p, ap::kBypass, byp ? 1.0f : 0.0f);
        for (int k = 0; k < 4; ++k) p.processBlock(buf, mid);   // volume smoothing settles
        p.seek(1.0); p.play();
        p.processBlock(buf, mid);
        p.stop();
        return std::vector<float>(buf.getReadPointer(0), buf.getReadPointer(0) + 512);
    };
    auto expect = [&](const align::Audio& a) { return std::vector<float>(a.ch[0].begin() + 48000, a.ch[0].begin() + 48000 + 512); };
    auto close = [](const std::vector<float>& x, const std::vector<float>& y) {
        double e = 0, s = 0; for (size_t i = 0; i < x.size(); ++i) { e += (x[i] - y[i]) * (x[i] - y[i]); s += y[i] * y[i]; }
        return e <= 1e-4 * s + 1e-12;
    };
    CHECK(close(render(ap::Guide, false), expect(*g)));
    CHECK(close(render(ap::Dub, false), expect(*d.atGuideRate)));
    CHECK(close(render(ap::Aligned, false), expect(d.result->aligned)));
    CHECK(close(render(ap::Aligned, true), expect(*d.atGuideRate)));   // bypass: unaligned dub
    // stop at the end
    p.seek(p.length() - 0.005); p.play(); p.processBlock(buf, mid); CHECK(!p.isPlaying());
}

TEST_CASE("state: parameters, files and UI state survive save / restore", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    const auto files = makeSet(2, 4.0, 51);
    juce::MemoryBlock mb;
    {
        AlignProcessor a;
        REQUIRE(a.session.setGuide(files[0]).isEmpty());
        for (size_t k = 1; k < files.size(); ++k) REQUIRE(a.session.addDub(files[k]).isEmpty());
        setP(a, ap::kFlex, 80); setP(a, ap::kMaxShift, 400); setP(a, ap::kTransient, 20); setP(a, ap::kMonitor, ap::Dub);
        a.uiState.setProperty("exportBits", 32, nullptr);
        a.getStateInformation(mb);
    }
    AlignProcessor b;
    b.setStateInformation(mb.getData(), int(mb.getSize()));
    CHECK(b.apvts.getRawParameterValue(ap::kFlex)->load() == 80.0f);
    CHECK(b.apvts.getRawParameterValue(ap::kMaxShift)->load() == 400.0f);
    CHECK(b.apvts.getRawParameterValue(ap::kTransient)->load() == 20.0f);
    CHECK(int(b.apvts.getRawParameterValue(ap::kMonitor)->load()) == ap::Dub);
    CHECK(int(b.uiState.getProperty("exportBits")) == 32);
    for (int i = 0; i < 100 && b.session.numDubs() < 2; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    CHECK(b.session.guide().path == files[0].getFullPathName());
    REQUIRE(b.session.numDubs() == 2);
    REQUIRE(b.session.waitUntilIdle(60000));
    for (const auto& d : b.session.dubs()) { CHECK(d.state == align::DubItem::State::Done); CHECK(d.used.flexibility == 80.0); }
}

TEST_CASE("B2 editor: inactive controls greyed, snapshot", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    const auto files = makeSet(2, 6.0, 61);
    AlignProcessor p; p.prepareToPlay(kFs, 512);
    std::unique_ptr<AlignEditor> ed(dynamic_cast<AlignEditor*>(p.createEditor()));
    ed->setSize(1280, 760);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    CHECK(!ed->canProcess()); CHECK(!ed->canExport()); CHECK(!ed->canCancel());
    CHECK(!ed->pitchAmountActive());                    // pitch alignment off -> amount greyed
    setP(p, ap::kPitchMode, 2); juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    CHECK(ed->pitchAmountActive());
    setP(p, ap::kPitchMode, 0); juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    CHECK(!ed->pitchAmountActive());
    ed->filesDropped({ files[0].getFullPathName(), files[1].getFullPathName(), files[2].getFullPathName() }, 0, 0);
    REQUIRE(p.session.waitUntilIdle(60000));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);
    CHECK(p.session.numDubs() == 2);
    CHECK(ed->canExport()); CHECK(!ed->canCancel()); CHECK(!ed->canProcess());   // nothing left to do
    setP(p, ap::kFlex, 75); setP(p, ap::kPitchMode, 1); setP(p, ap::kLevel, 50);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
    CHECK(ed->canProcess());                                                   // results are stale now
    CHECK(ed->statusText().contains("2 dubs"));
    p.processAll(); REQUIRE(p.session.waitUntilIdle(60000));
    p.seek(2.2);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
    CHECK(img.isValid());
    if (auto* path = std::getenv("ALIGN_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
    ed.reset();
}

int main(int argc, char** argv) { return Catch::Session().run(argc, argv); }

namespace {
struct TestPlayHead : juce::AudioPlayHead {
    int64_t t = 0; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo pi; pi.setTimeInSamples(t); pi.setIsPlaying(playing); return pi;
    }
};
// Transfer copies / writes in the background and aligns on the session thread: wait for both (message loop keeps running)
bool waitXfer(std::initializer_list<AlignProcessor*> ps, int timeoutMs = 120000) {
    const auto end = juce::Time::getMillisecondCounter() + juce::uint32(timeoutMs);
    for (;;) {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        bool busy = false; for (auto* p : ps) busy |= p->isTransferBusy();
        if (!busy) { juce::MessageManager::getInstance()->runDispatchLoopUntil(20); return true; }
        if (juce::Time::getMillisecondCounter() > end) return false;
    }
}
// recordings of the tests go to a temporary folder, not the user's application-data folder
struct TransferTmpDir {
    TransferTmpDir() { AlignProcessor::transferDirOverride = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("align_transfer_tests"); }
    ~TransferTmpDir() { AlignProcessor::transferDirOverride.deleteRecursively(); AlignProcessor::transferDirOverride = juce::File(); }
};
}

TEST_CASE("Transfer: tracks record while the host plays, dubs align after stop, edits re-align", "[transfer]") {
    juce::ScopedJuceInitialiser_GUI init;
    TransferTmpDir tmpDir;
    const auto files = makeSet(1, 6.0, 43);
    align::AlignSession rd;
    REQUIRE(rd.setGuide(files[0]).isEmpty()); REQUIRE(rd.addDub(files[1]).isEmpty());
    const auto G = rd.guide().audio; const auto D = rd.dubs()[0].audio;
    const double fs = G->rate;
    AlignProcessor guideP, dubP;
    guideP.forceTransferForTests = dubP.forceTransferForTests = true;
    TestPlayHead ph; guideP.setPlayHead(&ph); dubP.setPlayHead(&ph);
    guideP.prepareToPlay(fs, 512); dubP.prepareToPlay(fs, 512);
    guideP.setTransferRole(1); dubP.setTransferRole(0);
    REQUIRE(dubP.transfer().isNotEmpty());   // nothing recorded yet
    juce::MidiBuffer mid; juce::AudioBuffer<float> bg(2, 512), bd(2, 512);
    const int64_t total = int64_t(std::min(G->frames(), D->frames())) / 512 * 512;
    auto feed = [&](const align::Audio& a, int64_t t, juce::AudioBuffer<float>& b) {
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) b.setSample(c, i, a.ch[size_t(std::min(c, a.channels() - 1))][size_t(t + i)]);
    };
    // one pass: from the middle to the end, then from the start to the middle (no need to start at the project start)
    auto pass = [&](const align::Audio& dub, bool checkGuide) {
        ph.playing = true;
        const int64_t mid0 = total / 2 / 512 * 512;
        for (auto [from, to] : { std::pair { mid0, total }, std::pair { int64_t(0), mid0 } })
            for (int64_t t = from; t < to; t += 512) {
                ph.t = t;
                feed(*G, t, bg); guideP.processBlock(bg, mid);
                feed(dub, t, bd); dubP.processBlock(bd, mid);
                if (checkGuide) for (int i = 0; i < 512; ++i) REQUIRE(bg.getSample(0, i) == G->ch[0][size_t(t + i)]);   // guide untouched
                guideP.autoTransfer(); dubP.autoTransfer();   // nothing happens while the host plays
            }
        CHECK(dubP.session.numDubs() <= 1);
        ph.playing = false;                                  // stop: the host keeps calling with the transport stopped
        guideP.processBlock(bg, mid); dubP.processBlock(bd, mid);
        guideP.autoTransfer(); dubP.autoTransfer();
        REQUIRE(waitXfer({ &guideP, &dubP }));
        dubP.autoTransfer();   // the guide's new recording may have come after the dub looked
        REQUIRE(waitXfer({ &guideP, &dubP }));
        dubP.refreshPlaySet();
    };
    pass(*D, true);
    CHECK(guideP.captureSeconds() == Catch::Approx(double(total) / fs).margin(0.03));
    CHECK(dubP.position() == Catch::Approx(double(512 * ((total / 2) / 512) - 512) / fs).margin(0.02));   // follows the host
    {   // stopped, only one track is processed (the selected one): every Align window shows that position
        ph.playing = false; ph.t = int64_t(fs * 3.25); guideP.processBlock(bg, mid);
        CHECK(dubP.position() == Catch::Approx(3.25).margin(0.001));
        CHECK(guideP.position() == Catch::Approx(3.25).margin(0.001));
    }
    // the guide track shows its recording (no analysis on the guide instance)
    REQUIRE(guideP.session.guide().audio != nullptr);
    CHECK(guideP.session.guide().audio->frames() == size_t(total));
    CHECK_FALSE(guideP.session.guide().analysed);
    // the dub track aligned itself after the stop
    REQUIRE(dubP.session.numDubs() == 1);
    const auto item = dubP.session.dubs()[0];
    REQUIRE(item.state == align::DubItem::State::Done);
    double err = 0, sig = 0;
    ph.playing = true;
    for (int64_t t = 0; t + 512 <= total; t += 512) {
        ph.t = t; feed(*D, t, bd); dubP.processBlock(bd, mid);
        for (int i = 0; i < 512; ++i) { const float e = item.result->aligned.ch[0][size_t(t + i)]; const float d = bd.getSample(0, i) - e; err += d * d; sig += e * e; }
    }
    CHECK(err <= 1e-8 * sig + 1e-12);

    // the same audio again: nothing to do
    pass(*D, false);
    CHECK(dubP.session.dubs()[0].result == item.result);

    // the dub region was edited (a passage moved by 60 ms): that pass is picked up and re-aligned after the stop
    align::Audio edited = *D;
    const size_t a0 = size_t(fs * 2.0), a1 = size_t(fs * 3.0), sh = size_t(fs * 0.06);
    for (auto& c : edited.ch) for (size_t i = a1; i-- > a0;) c[i] = i >= a0 + sh ? c[i - sh] : 0.0f;
    pass(edited, false);
    const auto item1 = dubP.session.dubs()[0];
    REQUIRE(item1.state == align::DubItem::State::Done);
    CHECK(item1.result != item.result);
    CHECK(item1.audio->ch[0][a0 + sh + 100] == Catch::Approx(edited.ch[0][a0 + sh + 100]));

    // sync points in Transfer mode: re-align through the anchor, the played audio follows
    const int id = item1.id;
    dubP.session.setAnchors(id, { { 2.0, 90.0 } }, dubP.currentParams());
    REQUIRE(dubP.session.waitUntilIdle(120000));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    const auto item2 = dubP.session.dubs()[0];
    REQUIRE(item2.state == align::DubItem::State::Done);
    CHECK(item2.result->map.dubSecAt(2.0) - 2.0 == Catch::Approx(0.09).margin(0.004));

    // project state: files, sync points survive save / restore; the restored dub does not align again by itself
    juce::MemoryBlock mb; dubP.getStateInformation(mb);
    {
        AlignProcessor again; again.forceTransferForTests = true; again.prepareToPlay(fs, 512);
        again.setStateInformation(mb.getData(), int(mb.getSize()));
        for (int k = 0; k < 40 && again.session.numDubs() == 0; ++k) juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        REQUIRE(again.session.numDubs() == 1);
        REQUIRE(again.session.waitUntilIdle(120000));
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        const auto item3 = again.session.dubs()[0];
        CHECK(item3.state == align::DubItem::State::Done);
        REQUIRE(item3.anchors.size() == 1);
        CHECK(item3.anchors[0].offsetMs == Catch::Approx(90.0));
        CHECK(again.transferRole() == 0);
        CHECK(again.captureSeconds() > 5.0);                  // the restored recording is this track's recording again
        again.autoTransfer();
        CHECK(again.session.dubs()[0].result == item3.result);
    }

    // the guide track's project state: its recording comes back from the file and still serves the dubs
    juce::MemoryBlock gmb; guideP.getStateInformation(gmb);
    AlignProcessor guide2; guide2.forceTransferForTests = true; guide2.prepareToPlay(fs, 512);
    guide2.setStateInformation(gmb.getData(), int(gmb.getSize()));
    for (int k = 0; k < 40 && !guide2.session.guide().audio; ++k) juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    REQUIRE(guide2.session.guide().audio != nullptr);
    CHECK(guide2.transferRole() == 1);
    CHECK_FALSE(guide2.session.guide().analysed);
    CHECK(guide2.captureSeconds() > 5.0);
    guideP.setTransferRole(0);   // only the restored instance is a guide now
    REQUIRE(dubP.transfer().isEmpty());
    REQUIRE(waitXfer({ &dubP }));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    CHECK(dubP.session.dubs()[0].state == align::DubItem::State::Done);
    CHECK(dubP.session.guide().audio->frames() == size_t(total));

    // CLEAR RECORDING: this track starts over
    dubP.clearRecording();
    CHECK(dubP.captureSeconds() == 0.0);
    CHECK(dubP.session.numDubs() == 0);
    dubP.setPlayHead(nullptr); guideP.setPlayHead(nullptr);
}

TEST_CASE("Transfer: a new instance becomes the guide if there is none, further ones dubs", "[transfer]") {
    juce::ScopedJuceInitialiser_GUI init;
    TransferTmpDir tmpDir;
    AlignProcessor a, b, c;
    for (auto* p : { &a, &b, &c }) { p->forceTransferForTests = true; p->prepareToPlay(48000, 512); }
    a.autoTransfer(); b.autoTransfer(); c.autoTransfer();
    CHECK(a.transferRole() == 1); CHECK(b.transferRole() == 0); CHECK(c.transferRole() == 0);
    // a restored instance keeps the role from its project state (older projects without a role: DUB)
    juce::MemoryBlock mb; b.getStateInformation(mb);
    AlignProcessor d; d.forceTransferForTests = true; d.prepareToPlay(48000, 512);
    a.setTransferRole(0);   // no guide left: a fresh instance would become the guide, a restored one does not
    d.setStateInformation(mb.getData(), int(mb.getSize()));
    d.autoTransfer();
    CHECK(d.transferRole() == 0);
}

TEST_CASE("Transfer: gaps, re-align of a changed passage only, overview, guide list, export, even offset", "[transfer]") {
    juce::ScopedJuceInitialiser_GUI init;
    TransferTmpDir tmpDir;
    const auto files = makeSet(1, 20.0, 47);
    align::AlignSession rd;
    REQUIRE(rd.setGuide(files[0]).isEmpty()); REQUIRE(rd.addDub(files[1]).isEmpty());
    const auto G = rd.guide().audio; const auto D = rd.dubs()[0].audio;
    const double fs = G->rate;
    const int64_t total = int64_t(std::min(G->frames(), D->frames())) / 512 * 512;
    AlignProcessor guideP, dubP;
    guideP.forceTransferForTests = dubP.forceTransferForTests = true;
    TestPlayHead ph; guideP.setPlayHead(&ph); dubP.setPlayHead(&ph);
    guideP.prepareToPlay(fs, 512); dubP.prepareToPlay(fs, 512);
    guideP.setTransferRole(1); dubP.setTransferRole(0);
    { juce::AudioProcessor::TrackProperties t; t.name = "Lead"; guideP.updateTrackProperties(t); }
    { juce::AudioProcessor::TrackProperties t; t.name = "Dbl"; dubP.updateTrackProperties(t); }
    juce::MidiBuffer mid; juce::AudioBuffer<float> bg(2, 512), bd(2, 512);
    auto feed = [&](const align::Audio& a, int64_t t, juce::AudioBuffer<float>& b) {
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) b.setSample(c, i, a.ch[size_t(std::min(c, a.channels() - 1))][size_t(t + i)]);
    };
    auto sec = [&](double s) { return int64_t(s * fs) / 512 * 512; };
    auto play = [&](const align::Audio& dub, double from, double to) {
        ph.playing = true;
        for (int64_t t = sec(from); t < std::min(total, sec(to)); t += 512) {
            ph.t = t; feed(*G, t, bg); guideP.processBlock(bg, mid); feed(dub, t, bd); dubP.processBlock(bd, mid);
            if ((t / 512) % 8 == 0) { guideP.autoTransfer(); dubP.autoTransfer(); }   // the timer (memory ahead of the position)
        }
    };
    auto stop = [&] {
        ph.playing = false; guideP.processBlock(bg, mid); dubP.processBlock(bd, mid);
        guideP.autoTransfer(); dubP.autoTransfer();
        REQUIRE(waitXfer({ &guideP, &dubP }));
        dubP.autoTransfer();
        REQUIRE(waitXfer({ &guideP, &dubP }));
        dubP.refreshPlaySet();
    };
    // 1. everything but 15..17 s: that passage is shown as not played yet
    play(*D, 0, 15); play(*D, 17, 20); stop();
    auto gaps = dubP.unrecordedRanges(double(total) / fs);
    REQUIRE(gaps.size() == 1);
    CHECK(gaps[0].first == Catch::Approx(15.0).margin(0.03));
    CHECK(gaps[0].second == Catch::Approx(17.0).margin(0.03));
    const auto r1 = dubP.shownResult();
    REQUIRE(r1 != nullptr);
    // guide window: overview of the dub tracks; dub window: the guide tracks to choose from
    REQUIRE(guideP.transferOverview().size() == 1);
    CHECK(guideP.transferOverview()[0] == "Dbl - aligned");
    CHECK(AlignProcessor::transferGuideNames() == juce::StringArray { "Lead" });

    // 2. the missing passage is played: only that part is aligned again, the rest stays exactly as it was
    play(*D, 15, 17);
    ph.playing = false; guideP.processBlock(bg, mid); dubP.processBlock(bd, mid);
    guideP.autoTransfer(); dubP.autoTransfer();
    {   // while re-aligning, the previous alignment keeps playing (outside the passage old == new)
        dubP.refreshPlaySet();
        ph.playing = true; ph.t = sec(1.0); feed(*D, ph.t, bd); dubP.processBlock(bd, mid);
        for (int i = 0; i < 512; ++i) REQUIRE(bd.getSample(0, i) == r1->aligned.ch[0][size_t(ph.t + i)]);
        ph.playing = false; dubP.processBlock(bd, mid);
    }
    REQUIRE(waitXfer({ &guideP, &dubP }));
    dubP.autoTransfer();
    REQUIRE(waitXfer({ &guideP, &dubP }));
    dubP.refreshPlaySet();
    CHECK(dubP.unrecordedRanges(double(total) / fs).empty());
    const auto r2 = dubP.shownResult();
    REQUIRE(r2 != nullptr); CHECK(r2 != r1);
    REQUIRE_FALSE(r1->playedMs.empty());                  // the shift lane shows the offset actually played ...
    CHECK(r2->playedMs.size() == r1->playedMs.size());    // ... also after only a passage was aligned again
    for (int64_t i = 0; i < sec(10.0); ++i) REQUIRE(r2->aligned.ch[0][size_t(i)] == r1->aligned.ch[0][size_t(i)]);
    double e = 0, s = 0;   // the new passage now has audio
    for (int64_t i = sec(15.3); i < sec(16.7); ++i) { s += double(r2->aligned.ch[0][size_t(i)]) * r2->aligned.ch[0][size_t(i)]; e += double(r1->aligned.ch[0][size_t(i)]) * r1->aligned.ch[0][size_t(i)]; }
    CHECK(s > 4 * e + 1e-6);

    // 3. a region was edited (5..6 s moved 60 ms later): re-aligned there, untouched far away
    align::Audio edited = *D;
    const size_t a0 = size_t(fs * 5.0), a1 = size_t(fs * 6.0), sh = size_t(fs * 0.06);
    for (auto& c : edited.ch) for (size_t i = a1; i-- > a0;) c[i] = i >= a0 + sh ? c[i - sh] : 0.0f;
    play(edited, 4, 7); stop();
    const auto r3 = dubP.shownResult();
    REQUIRE(r3 != nullptr); CHECK(r3 != r2);
    for (int64_t i = sec(12.0); i < total; ++i) REQUIRE(r3->aligned.ch[0][size_t(i)] == r2->aligned.ch[0][size_t(i)]);
    CHECK(r3->map.offsetMsAt(5.6) - r2->map.offsetMsAt(5.6) > 30.0);

    // 4. export: from the project start, the whole aligned dub; drag file named after the track
    const auto out = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("align_export_test.wav");
    REQUIRE(dubP.exportAligned(out).isEmpty());
    CHECK(align::readWav(out.getFullPathName().toStdString()).frames() == r3->aligned.frames());
    out.deleteFile();
    const auto drag = dubP.exportForDrag();
    REQUIRE(drag.existsAsFile());
    CHECK(drag.getFileName() == "Dbl aligned.wav");
    drag.deleteFile();
    double off = 0;
    CHECK_FALSE(dubP.constantOffset(off));   // a performance with varying timing: no latency hint

    // 5. a dub that is the guide 40 ms later all through: the even shift is reported (latency hint)
    align::Audio late = *G;
    const size_t d40 = size_t(fs * 0.04);
    for (auto& c : late.ch) { c.insert(c.begin(), d40, 0.0f); c.resize(G->frames()); }
    dubP.clearRecording();
    play(late, 0, 20); stop();
    REQUIRE(dubP.shownResult() != nullptr);
    CHECK(dubP.constantOffset(off));
    CHECK(off == Catch::Approx(40.0).margin(5.0));

    // editor in Transfer mode (guide and dub window): layout, snapshots on request
    for (auto* p : { &guideP, &dubP }) {
        std::unique_ptr<AlignEditor> ed(dynamic_cast<AlignEditor*>(p->createEditor()));
        REQUIRE(ed != nullptr);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
        CHECK(ed->transferLayoutActive());
        int knobs = 0;   // every knob has the shared knob behaviour (Shift+drag fine, wheel, type / default)
        for (auto* c : ed->getChildren())
            if (auto* sl = dynamic_cast<juce::Slider*>(c); sl && sl->isVisible()) {
                ++knobs;
                CHECK(bool(sl->getProperties()["saKnob"]));
                CHECK(sl->getVelocityModeIsSwappable());
                CHECK(sl->isScrollWheelEnabled());
                CHECK(sl->isDoubleClickReturnEnabled());   // Alt/Option+click resets to the default
                if (p == &guideP) { CHECK_FALSE(sl->isEnabled()); continue; }
                // Alt+click really sets the default (and a plain double-click does not reset: it types a value)
                const double def = sl->getDoubleClickReturnValue();
                sl->setValue(sl->getMaximum(), juce::sendNotificationSync);
                const auto c = sl->getLocalBounds().getCentre().toFloat();
                const auto src = juce::Desktop::getInstance().getMainMouseSource();
                const juce::MouseEvent alt(src, c, juce::ModifierKeys(juce::ModifierKeys::altModifier | juce::ModifierKeys::leftButtonModifier),
                                           0.0f, 0.0f, 0.0f, 0.0f, 0.0f, sl, sl, juce::Time::getCurrentTime(), c, juce::Time::getCurrentTime(), 1, false);
                sl->mouseDown(alt); sl->mouseUp(alt);
                CHECK(sl->getValue() == Catch::Approx(def));
                sl->setValue(sl->getMaximum(), juce::sendNotificationSync);
                sl->mouseDoubleClick(alt.withNewPosition(c));
                CHECK(sl->getValue() == Catch::Approx(sl->getMaximum()));
                sl->hideTextBox(true); sl->setValue(def, juce::sendNotificationSync);   // leave the knob as it was
            }
        CHECK(knobs >= 5);
        // the guide window greys its settings out (each dub track aligns with its own); the dub window does not
        CHECK(ed->settingsGreyedOut() == (p == &guideP));
        auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        CHECK(img.isValid());
        if (auto* path = std::getenv("ALIGN_SNAPSHOT_XFER")) {
            juce::File f(juce::String(path) + (p == &guideP ? "_guide.png" : "_dub.png")); f.deleteFile();
            juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
        }
    }
    dubP.setPlayHead(nullptr); guideP.setPlayHead(nullptr);
}

TEST_CASE("Transfer: memory only where played, mono guide, varispeed is not recorded, track names survive", "[transfer]") {
    juce::ScopedJuceInitialiser_GUI init;
    TransferTmpDir tmpDir;
    const double fs = 48000;
    AlignProcessor guideP, dubP;
    guideP.forceTransferForTests = dubP.forceTransferForTests = true;
    TestPlayHead ph; guideP.setPlayHead(&ph); dubP.setPlayHead(&ph);
    guideP.prepareToPlay(fs, 512); dubP.prepareToPlay(fs, 512);
    guideP.setTransferRole(1); dubP.setTransferRole(0);
    { juce::AudioProcessor::TrackProperties t; t.name = "Lead Vox"; guideP.updateTrackProperties(t); }
    { juce::AudioProcessor::TrackProperties t; t.name = "Double L"; dubP.updateTrackProperties(t); }
    juce::MidiBuffer mid; juce::AudioBuffer<float> b(2, 512);
    juce::Random rnd(7);
    auto block = [&](AlignProcessor& p) { for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) b.setSample(c, i, 0.3f * (rnd.nextFloat() - 0.5f)); p.processBlock(b, mid); };
    // nothing played yet: memory for the start only (5 s chunks), the guide records mono
    guideP.autoTransfer(); dubP.autoTransfer();
    const size_t chunkMono = size_t(fs * 5.0) * sizeof(float);
    CHECK(guideP.captureBytes() <= 8 * chunkMono);           // the start + around the last host position
    CHECK(dubP.captureBytes() <= 2 * 8 * chunkMono);
    // play 10 s from 60 s: memory follows the position, far less than the 10 minutes it can hold
    ph.playing = true;
    for (int64_t t = int64_t(fs * 60); t < int64_t(fs * 70); t += 512) {
        ph.t = t; block(guideP); block(dubP);
        if ((t / 512) % 8 == 0) { guideP.autoTransfer(); dubP.autoTransfer(); }
    }
    CHECK(guideP.captureBytes() <= 18 * chunkMono);
    CHECK(guideP.captureBytes() < size_t(fs * 600) * sizeof(float) / 6);
    // the limit is 10 minutes: a block at 9:50 is recorded
    ph.t = int64_t(fs * 590); block(guideP); guideP.autoTransfer();
    for (int k = 0; k < 4; ++k) { ph.t += 512; block(guideP); }
    bool at59003 = true;
    for (auto [a, z] : guideP.unrecordedRanges(600.0)) if (590.03 >= a && 590.03 < z) at59003 = false;
    CHECK(at59003);
    CHECK(guideP.captureSeconds() > 9.5);   // the first block at 60 s may miss (memory added by the timer), the rest is there
    CHECK(dubP.captureSeconds() > 9.5);
    // varispeed: the position runs 1.5x faster than the audio arrives -> nothing recorded, flag set
    const double before = dubP.captureSeconds();
    for (int64_t t = int64_t(fs * 100), k = 0; k < 200; ++k, t += 768) {
        ph.t = t; block(dubP); if (k % 8 == 0) dubP.autoTransfer();
    }
    CHECK(dubP.varispeedDetected());
    CHECK(dubP.captureSeconds() < before + 0.1);
    // normal speed again: recorded, the flag goes away
    for (int64_t t = int64_t(fs * 120), k = 0; k < 200; ++k, t += 512) {
        ph.t = t; block(dubP); if (k % 8 == 0) dubP.autoTransfer();
    }
    CHECK_FALSE(dubP.varispeedDetected());
    CHECK(dubP.captureSeconds() > before + 1.5);
    // stop: aligned; the project state keeps the track names (not the file names)
    ph.playing = false; block(guideP); block(dubP);
    guideP.autoTransfer(); dubP.autoTransfer();
    REQUIRE(waitXfer({ &guideP, &dubP }));
    dubP.autoTransfer(); REQUIRE(waitXfer({ &guideP, &dubP }));
    REQUIRE(dubP.session.numDubs() == 1);
    CHECK(dubP.session.guide().name == "Lead Vox");
    CHECK(dubP.session.dubs()[0].name == "Double L");
    REQUIRE(guideP.session.guide().audio != nullptr);
    CHECK(guideP.session.guide().audio->channels() == 1);
    juce::MemoryBlock mb; dubP.getStateInformation(mb);
    AlignProcessor again; again.forceTransferForTests = true; again.prepareToPlay(fs, 512);
    again.setStateInformation(mb.getData(), int(mb.getSize()));
    for (int k = 0; k < 40 && again.session.numDubs() == 0; ++k) juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    REQUIRE(again.session.numDubs() == 1);
    CHECK(again.session.guide().name == "Lead Vox");
    CHECK(again.session.dubs()[0].name == "Double L");
    // the recordings went to the test folder, not the user's application-data folder
    CHECK(AlignProcessor::transferDirOverride.findChildFiles(juce::File::findFiles, false, "*.wav").size() >= 2);
    REQUIRE(waitXfer({ &again, &dubP, &guideP }));
    dubP.setPlayHead(nullptr); guideP.setPlayHead(nullptr);
}
