#include <juce_audio_formats/juce_audio_formats.h>
#include <random>
#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include "../Source/SuiteProcessor.h"
#include "../Source/SuiteEditor.h"
#include "NoiseProcessor.h"
#include "ClipProcessor.h"

using namespace fixsuite;
static void setP(juce::AudioProcessorValueTreeState& s, const juce::String& id, float v) { auto* q = s.getParameter(id); q->setValueNotifyingHost(q->convertTo0to1(v)); }
static float getP(juce::AudioProcessorValueTreeState& s, const juce::String& id) { auto* q = s.getParameter(id); return q->convertFrom0to1(q->getValue()); }
static void settle() { juce::MessageManager::getInstance()->runDispatchLoopUntil(30); }
static std::vector<float> testSignal(int n, unsigned seed) {
    std::mt19937 rng(seed); std::normal_distribution<float> G(0, 0.02f); std::vector<float> v(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) { const double t = i / 48000.0; v[size_t(i)] = G(rng) + float(std::clamp(0.9 * std::sin(2 * 3.14159265 * 220 * t) * (std::fmod(t, 0.5) < 0.3), -0.5, 0.5)); }
    return v;
}
template <typename P> static std::vector<float> render(P& p, const std::vector<float>& x) {
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid; std::vector<float> y;
    for (size_t pos = 0; pos + 512 <= x.size(); pos += 512) { for (int c = 0; c < 2; ++c) buf.copyFrom(c, 0, x.data() + pos, 512); p.processBlock(buf, mid); y.insert(y.end(), buf.getReadPointer(0), buf.getReadPointer(0) + 512); }
    return y;
}

TEST_CASE("Fix suite: latency = sum of the active stations only", "[suite]") {
    juce::ScopedJuceInitialiser_GUI init;
    SuiteProcessor a; a.prepareToPlay(48000, 512);
    CHECK(a.getLatencySamples() == 0);
    setP(a.apvts, onId(6), 1); settle(); CHECK(a.getLatencySamples() == 2048);                 // noise
    setP(a.apvts, onId(5), 1); settle(); CHECK(a.getLatencySamples() == 2048 + 3072);          // + clip
    setP(a.apvts, onId(6), 0); settle(); CHECK(a.getLatencySamples() == 3072);
    int all = 0; for (int i = 0; i < kStations; ++i) { setP(a.apvts, onId(i), 1); all += a.station(i).getLatencySamples(); }
    settle(); CHECK(a.getLatencySamples() == all);
    std::printf("suite: all seven stations active: latency %d samples (%.0f ms)\n", all, 1000.0 * all / 48000);
}

TEST_CASE("Fix suite: one active station = the single plug-in; bypass = input delayed by the latency", "[suite]") {
    juce::ScopedJuceInitialiser_GUI init;
    const auto x = testSignal(48000 * 3, 5);
    SuiteProcessor s; s.prepareToPlay(48000, 512); setP(s.apvts, onId(5), 1); settle();
    ClipProcessor c; c.prepareToPlay(48000, 512);
    const auto ys = render(s, x), yc = render(c, x);
    double md = 0; for (size_t i = 0; i < ys.size(); ++i) md = std::max(md, double(std::abs(ys[i] - yc[i])));
    CHECK(md < 1e-7);
    setP(s.apvts, kBypass, 1); const int L = s.getLatencySamples(); REQUIRE(L == 3072);
    const auto yb = render(s, x);
    double mb = 0; for (size_t i = size_t(L) + 512; i < yb.size(); ++i) mb = std::max(mb, double(std::abs(yb[i] - x[i - size_t(L)])));
    CHECK(mb < 1e-7);
}

TEST_CASE("Fix suite: the chain order is the processing order", "[suite]") {
    juce::ScopedJuceInitialiser_GUI init;
    const auto x = testSignal(48000 * 3, 6);
    auto run = [&](std::array<int, kStations> o) { SuiteProcessor s; s.prepareToPlay(48000, 512); s.setOrder(o); setP(s.apvts, onId(5), 1); setP(s.apvts, onId(6), 1); settle(); return render(s, x); };
    auto o1 = kDefaultOrder; auto o2 = kDefaultOrder;
    auto i5 = std::find(o2.begin(), o2.end(), 5), i6 = std::find(o2.begin(), o2.end(), 6); std::iter_swap(i5, i6);   // noise before clip
    const auto a = run(o1), b = run(o2);
    double d = 0; for (size_t i = 0; i < a.size(); ++i) d = std::max(d, double(std::abs(a[i] - b[i])));
    CHECK(d > 1e-4);
    SuiteProcessor s; s.setOrder({ 0, 0, 1, 2, 3, 4, 5 }); CHECK(s.order() == kDefaultOrder);   // not a permutation: ignored
    s.move(kDefaultOrder[0], -1); CHECK(s.order() == kDefaultOrder); s.move(kDefaultOrder[0], +1); CHECK(s.order()[0] == kDefaultOrder[1]);
}

TEST_CASE("Fix suite state: stations, order and the module settings", "[state]") {
    juce::ScopedJuceInitialiser_GUI init;
    SuiteProcessor a; a.prepareToPlay(48000, 512);
    setP(a.apvts, onId(0), 1); setP(a.apvts, onId(6), 1);
    auto o = kDefaultOrder; std::reverse(o.begin(), o.end()); a.setOrder(o);
    auto& nz = static_cast<NoiseProcessor&>(a.station(6)); setP(nz.apvts, fixnoise::params::kReduction, 18.5f);
    auto& cl = static_cast<ClipProcessor&>(a.station(5)); setP(cl.apvts, fixclip::params::kQuality, 6);
    a.uiState.setProperty("page", 6, nullptr); a.uiState.setProperty("width", 1301, nullptr);
    juce::MemoryBlock mb; a.getStateInformation(mb);
    SuiteProcessor b; b.setStateInformation(mb.getData(), int(mb.getSize())); settle();
    CHECK(b.isOn(0)); CHECK(b.isOn(6)); CHECK(!b.isOn(5)); CHECK(b.order() == o);
    CHECK(std::abs(getP(static_cast<NoiseProcessor&>(b.station(6)).apvts, fixnoise::params::kReduction) - 18.5f) < 0.01f);
    CHECK(int(getP(static_cast<ClipProcessor&>(b.station(5)).apvts, fixclip::params::kQuality)) == 6);
    CHECK(int(b.uiState.getProperty("page")) == 6); CHECK(int(b.uiState.getProperty("width")) == 1301);
    b.prepareToPlay(48000, 512); settle(); CHECK(b.getLatencySamples() == b.station(0).getLatencySamples() + 2048);
}

TEST_CASE("Fix suite factory presets valid", "[presets]") {
    juce::ScopedJuceInitialiser_GUI init;
    SuiteProcessor a;
    const auto probs = a.presetBank.problems(a); for (auto& x : probs) UNSCOPED_INFO(x.toStdString());
    CHECK(probs.isEmpty()); CHECK(a.getNumPrograms() > 5);
    REQUIRE(a.presetBank.apply(a, 2)); int n = 0; for (int i = 0; i < kStations; ++i) n += a.isOn(i); CHECK(n == 4);
}

TEST_CASE("Fix suite editor renders every page (snapshot)", "[gui]") {
    juce::ScopedJuceInitialiser_GUI init;
    SuiteProcessor a; a.prepareToPlay(48000, 512);
    setP(a.apvts, onId(0), 1); setP(a.apvts, onId(6), 1); setP(a.apvts, onId(1), 1); settle();
    std::unique_ptr<juce::AudioProcessorEditor> ed(a.createEditor()); ed->setSize(1220, 720);
    auto& se = static_cast<SuiteEditor&>(*ed);
    const auto x = testSignal(48000 * 4, 7);
    for (int s = 0; s < kStations; ++s) { se.showPage(s); CHECK(se.currentPage() == s); settle(); auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f); CHECK(img.isValid()); }
    se.showPage(6);
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer mid;
    for (size_t pos = 0; pos + 512 <= x.size(); pos += 512) { for (int c = 0; c < 2; ++c) buf.copyFrom(c, 0, x.data() + pos, 512); a.processBlock(buf, mid); if ((pos / 512) % 4 == 0) settle(); }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f); CHECK(img.isValid());
    if (auto* path = std::getenv("FIXSUITE_SNAPSHOT")) { juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os); }
}

int main(int argc, char** argv) { return Catch::Session().run(argc, argv); }
