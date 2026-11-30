#include "BandsParameters.h"

namespace bands::params {
juce::String bandId(int b, const char* what) { return "b" + juce::String(b + 1) + "_" + what; }

juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto num = [](int dec, const char* unit) { return AudioParameterFloatAttributes().withLabel(unit).withStringFromValueFunction([dec, unit](float v, int) { return String(v, dec) + (String(unit).isEmpty() ? "" : " " + String(unit)); }); };
    auto logR = [](float a, float b) { return NormalisableRange<float>(a, b, [](float s, float e, float v) { return s * std::pow(e / s, v); },
                                                                      [](float s, float e, float v) { return std::log(v / s) / std::log(e / s); }); };
    auto skewed = [](float a, float b, float centre) { NormalisableRange<float> r(a, b); r.setSkewForCentre(centre); return r; };
    auto hz = AudioParameterFloatAttributes().withLabel("Hz").withStringFromValueFunction([](float v, int) { return v >= 1000 ? String(v / 1000, 2) + " kHz" : String(int(v)) + " Hz"; });
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kPhase, 1 }, "Processing", StringArray { "Dynamic Phase", "Linear Phase", "Minimum Phase" }, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kOversampling, 1 }, "Oversampling", StringArray { "1x", "2x", "4x" }, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kMix, 1 }, "Mix", NormalisableRange<float>(0.0f, 200.0f, 0.1f), 100.0f, num(0, "%")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kOut, 1 }, "Out Gain", NormalisableRange<float>(-36.0f, 36.0f, 0.01f), 0.0f, num(1, "dB")));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    // sensible default layout: 4 bands available, the first 3 placed like a classic crossover split
    const float defLo[] = { 20, 150, 1200, 6000, 400, 3000 }, defHi[] = { 150, 1200, 6000, 20000, 1200, 8000 };
    for (int b = 0; b < kMaxBands; ++b) {
        const String n = "Band " + String(b + 1) + " ";
        auto f = [&](const char* id, const String& nm, NormalisableRange<float> r, float def, AudioParameterFloatAttributes a) {
            l.add(std::make_unique<AudioParameterFloat>(ParameterID { bandId(b, id), 1 }, n + nm, r, def, a)); };
        auto bl = [&](const char* id, const String& nm, bool def) { l.add(std::make_unique<AudioParameterBool>(ParameterID { bandId(b, id), 1 }, n + nm, def)); };
        bl("on", "On", false);
        f("lo", "Low Freq", logR(10.0f, 30000.0f), defLo[b], hz);
        f("hi", "High Freq", logR(10.0f, 30000.0f), defHi[b], hz);
        l.add(std::make_unique<AudioParameterChoice>(ParameterID { bandId(b, "slope"), 1 }, n + "Slope", kSlopeNames, 3));
        l.add(std::make_unique<AudioParameterChoice>(ParameterID { bandId(b, "mode"), 1 }, n + "Mode", kModes, 0));
        f("thresh", "Threshold", NormalisableRange<float>(-80.0f, 0.0f, 0.01f), -20.0f, num(1, "dB"));
        f("ratio", "Ratio", skewed(1.0f, 100.0f, 4.0f), 4.0f, AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return v >= 99.9f ? String("inf:1") : String(v, 2) + ":1"; }));
        f("range", "Range", NormalisableRange<float>(0.0f, 30.0f, 0.01f), 24.0f, num(1, "dB"));
        f("knee", "Knee", NormalisableRange<float>(0.0f, 30.0f, 0.01f), 6.0f, num(1, "dB"));
        f("attack", "Attack", skewed(0.1f, 500.0f, 15.0f), 10.0f, num(1, "ms"));
        f("release", "Release", skewed(5.0f, 5000.0f, 200.0f), 100.0f, num(0, "ms"));
        f("lookahead", "Lookahead", NormalisableRange<float>(0.0f, 20.0f, 0.01f), 0.0f, num(1, "ms"));
        f("gain", "Output Gain", NormalisableRange<float>(-30.0f, 30.0f, 0.01f), 0.0f, num(1, "dB"));
        f("link", "Stereo Link", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f, num(0, "%"));
        l.add(std::make_unique<AudioParameterChoice>(ParameterID { bandId(b, "stereo"), 1 }, n + "Stereo", kStereo, 0));
        bl("trig", "Separate Trigger", false);
        f("tlo", "Trigger Low", logR(10.0f, 30000.0f), defLo[b] < 25 ? 40.0f : defLo[b], hz);
        f("thi", "Trigger High", logR(10.0f, 30000.0f), defHi[b] > 19000 ? 16000.0f : defHi[b], hz);
        bl("sc", "External Sidechain", false);
        bl("solo", "Solo", false); bl("mute", "Mute", false); bl("bypass", "Bypass", false);
    }
    return l;
}

void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    phase = s.getRawParameterValue(kPhase); os = s.getRawParameterValue(kOversampling); mix = s.getRawParameterValue(kMix);
    out = s.getRawParameterValue(kOut); bypass = s.getRawParameterValue(kBypass);
    for (int b = 0; b < kMaxBands; ++b) {
        auto& x = bands[b]; auto g = [&](const char* id) { return s.getRawParameterValue(bandId(b, id)); };
        x.on = g("on"); x.lo = g("lo"); x.hi = g("hi"); x.slope = g("slope"); x.mode = g("mode"); x.thr = g("thresh"); x.ratio = g("ratio");
        x.range = g("range"); x.knee = g("knee"); x.atk = g("attack"); x.rel = g("release"); x.la = g("lookahead"); x.gain = g("gain");
        x.link = g("link"); x.stereo = g("stereo"); x.trig = g("trig"); x.tlo = g("tlo"); x.thi = g("thi"); x.sc = g("sc");
        x.solo = g("solo"); x.mute = g("mute"); x.byp = g("bypass");
    }
}

BandsParams Refs::read() const noexcept {
    BandsParams p;
    p.phase = PhaseMode(juce::jlimit(0, 2, int(phase->load()))); p.oversampling = juce::jlimit(0, 2, int(os->load()));
    p.mix = mix->load() / 100.0; p.outDb = out->load(); p.bypass = bypass->load() > 0.5f;
    for (int b = 0; b < kMaxBands; ++b) {
        auto& o = p.bands[size_t(b)]; const auto& x = bands[b];
        o.enabled = x.on->load() > 0.5f;
        const double a = x.lo->load(), c = x.hi->load();
        o.loHz = std::min(a, c); o.hiHz = std::max(a, c) * (std::abs(a - c) < 1e-6 ? 1.001 : 1.0);
        o.slope = kSlopes[juce::jlimit(0, 7, int(x.slope->load()))];
        o.mode = DynMode(juce::jlimit(0, 4, int(x.mode->load())));
        o.thresholdDb = x.thr->load(); o.ratio = x.ratio->load() >= 99.9f ? 1e9 : x.ratio->load(); o.rangeDb = x.range->load(); o.kneeDb = x.knee->load();
        o.attackMs = x.atk->load(); o.releaseMs = x.rel->load(); o.lookaheadMs = x.la->load(); o.gainDb = x.gain->load();
        o.link = x.link->load() / 100.0; o.stereo = StereoMode(juce::jlimit(0, 2, int(x.stereo->load())));
        o.triggerSeparate = x.trig->load() > 0.5f;
        const double tl = x.tlo->load(), th = x.thi->load(); o.trigLoHz = std::min(tl, th); o.trigHiHz = std::max(tl, th);
        o.sidechain = x.sc->load() > 0.5f; o.solo = x.solo->load() > 0.5f; o.mute = x.mute->load() > 0.5f; o.bypass = x.byp->load() > 0.5f;
    }
    return p;
}
} // namespace bands::params
