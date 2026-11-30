#include "PressParameters.h"

namespace press::params {
juce::String scId(int b, const char* what) { return "sc" + juce::String(b + 1) + "_" + what; }
juce::StringArray styleNames() { juce::StringArray s; for (const auto& st : kStyles) s.add(st.name); return s; }

juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto num = [](int dec, const char* unit) { return AudioParameterFloatAttributes().withLabel(unit).withStringFromValueFunction([dec, unit](float v, int) { return String(v, dec) + (String(unit).isEmpty() ? "" : " " + String(unit)); }); };
    auto skewed = [](float a, float b, float centre) { NormalisableRange<float> r(a, b); r.setSkewForCentre(centre); return r; };
    auto logR = [](float a, float b) { return NormalisableRange<float>(a, b, [](float s, float e, float v) { return s * std::pow(e / s, v); },
                                                                      [](float s, float e, float v) { return std::log(v / s) / std::log(e / s); }); };
    auto f = [&](const String& id, const char* name, NormalisableRange<float> r, float def, AudioParameterFloatAttributes a) {
        l.add(std::make_unique<AudioParameterFloat>(ParameterID { id, 1 }, name, r, def, a)); };
    auto b = [&](const String& id, const char* name, bool def) { l.add(std::make_unique<AudioParameterBool>(ParameterID { id, 1 }, name, def)); };
    f(kThreshold, "Threshold", NormalisableRange<float>(-60.0f, 0.0f, 0.01f), -18.0f, num(1, "dB"));
    f(kRatio, "Ratio", skewed(1.0f, 100.0f, 4.0f), 4.0f, AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return v >= 99.9f ? String("inf:1") : String(v, 2) + ":1"; }));
    f(kKnee, "Knee", skewed(0.0f, 72.0f, 12.0f), 6.0f, num(1, "dB"));
    f(kRange, "Range", NormalisableRange<float>(0.0f, 60.0f, 0.01f), 60.0f, num(1, "dB"));
    f(kAttack, "Attack", skewed(0.005f, 250.0f, 10.0f), 10.0f, num(3, "ms"));
    f(kRelease, "Release", skewed(5.0f, 2500.0f, 150.0f), 150.0f, num(0, "ms"));
    b(kAutoRelease, "Auto Release", false);
    f(kHold, "Hold", skewed(0.0f, 500.0f, 50.0f), 0.0f, num(1, "ms"));
    f(kLookahead, "Lookahead", NormalisableRange<float>(0.0f, 20.0f, 0.01f), 0.0f, num(2, "ms"));
    f(kLookaheadMax, "Lookahead Max (latency)", NormalisableRange<float>(0.0f, 20.0f, 0.01f), 0.0f, num(2, "ms"));
    f(kMakeup, "Makeup", NormalisableRange<float>(-36.0f, 36.0f, 0.01f), 0.0f, num(1, "dB"));
    b(kAutoGain, "Auto Gain", false);
    f(kMix, "Dry/Wet", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f, num(0, "%"));
    f(kOut, "Output", NormalisableRange<float>(-36.0f, 36.0f, 0.01f), 0.0f, num(1, "dB"));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kStyle, 1 }, "Style", styleNames(), 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kCharacter, 1 }, "Character", kCharNames, 0));
    f(kDrive, "Drive", NormalisableRange<float>(0.0f, 24.0f, 0.01f), 6.0f, num(1, "dB"));
    b(kCharPost, "Character Post", false);
    f(kLink, "Stereo Link", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f, num(0, "%"));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kStereo, 1 }, "Stereo Mode", kStereoNames, 0));
    b(kSidechain, "External Side Chain", false); b(kScListen, "Side Chain Listen", false);
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kOversampling, 1 }, "Oversampling", StringArray { "Off", "2x", "4x", "8x", "16x", "32x" }, 0));
    b(kBypass, "Bypass", false);
    const float defF[kScBands] = { 80, 250, 1000, 3000, 8000, 15000 };
    auto hz = AudioParameterFloatAttributes().withLabel("Hz").withStringFromValueFunction([](float v, int) { return v >= 1000 ? String(v / 1000, 2) + " kHz" : String(int(v)) + " Hz"; });
    for (int k = 0; k < kScBands; ++k) {
        const String n = "SC EQ " + String(k + 1) + " ";
        l.add(std::make_unique<AudioParameterBool>(ParameterID { scId(k, "on"), 1 }, n + "On", false));
        l.add(std::make_unique<AudioParameterChoice>(ParameterID { scId(k, "type"), 1 }, n + "Type", kScTypeNames, k == 0 ? 3 : 0));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID { scId(k, "freq"), 1 }, n + "Freq", logR(10.0f, 30000.0f), defF[k], hz));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID { scId(k, "gain"), 1 }, n + "Gain", NormalisableRange<float>(-30.0f, 30.0f, 0.01f), 0.0f, num(1, "dB")));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID { scId(k, "q"), 1 }, n + "Q", logR(0.1f, 30.0f), 1.0f, num(2, "")));
        l.add(std::make_unique<AudioParameterChoice>(ParameterID { scId(k, "slope"), 1 }, n + "Slope", StringArray { "6", "12", "18", "24", "36", "48", "72", "96" }, 1));
        l.add(std::make_unique<AudioParameterChoice>(ParameterID { scId(k, "place"), 1 }, n + "Placement", kScPlaceNames, 0));
    }
    return l;
}

void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    auto g = [&](const juce::String& id) { return s.getRawParameterValue(id); };
    thr = g(kThreshold); ratio = g(kRatio); knee = g(kKnee); range = g(kRange); atk = g(kAttack); rel = g(kRelease); autoRel = g(kAutoRelease);
    hold = g(kHold); la = g(kLookahead); laMax = g(kLookaheadMax); makeup = g(kMakeup); autoGain = g(kAutoGain); mix = g(kMix); out = g(kOut);
    style = g(kStyle); chr = g(kCharacter); drive = g(kDrive); post = g(kCharPost); link = g(kLink); stereo = g(kStereo); sc = g(kSidechain);
    scListen = g(kScListen); os = g(kOversampling); bypass = g(kBypass);
    for (int k = 0; k < kScBands; ++k) {
        auto& x = bands[k];
        x.on = g(scId(k, "on")); x.type = g(scId(k, "type")); x.freq = g(scId(k, "freq")); x.gain = g(scId(k, "gain"));
        x.q = g(scId(k, "q")); x.slope = g(scId(k, "slope")); x.place = g(scId(k, "place"));
    }
}

PressParams Refs::read() const noexcept {
    PressParams p;
    p.thresholdDb = thr->load(); p.ratio = ratio->load(); p.kneeDb = knee->load(); p.rangeDb = range->load();
    p.attackMs = atk->load(); p.releaseMs = rel->load(); p.autoRelease = autoRel->load() > 0.5f; p.holdMs = hold->load();
    p.lookaheadMaxMs = laMax->load(); p.lookaheadMs = std::min(la->load(), laMax->load());
    p.makeupDb = makeup->load(); p.autoGain = autoGain->load() > 0.5f; p.mix = mix->load() / 100.0; p.outDb = out->load();
    p.style = juce::jlimit(0, kNumStyles - 1, int(style->load())); p.character = Character(juce::jlimit(0, 3, int(chr->load())));
    p.driveDb = drive->load(); p.charPost = post->load() > 0.5f; p.link = link->load() / 100.0;
    p.stereo = StereoMode(juce::jlimit(0, 5, int(stereo->load()))); p.sidechain = sc->load() > 0.5f; p.scListen = scListen->load() > 0.5f;
    p.oversamplingLog2 = juce::jlimit(0, 5, int(os->load())); p.bypass = bypass->load() > 0.5f;
    for (int k = 0; k < kScBands; ++k) {
        auto& o = p.sc[size_t(k)]; const auto& x = bands[k];
        o.enabled = x.on->load() > 0.5f; o.type = ScType(juce::jlimit(0, 10, int(x.type->load())));
        o.freq = x.freq->load(); o.gainDb = x.gain->load(); o.q = x.q->load(); o.slope = kScSlopes[juce::jlimit(0, 7, int(x.slope->load()))];
        const int pl = juce::jlimit(0, 2, int(x.place->load()));
        o.placement = pl == 1 ? peq::StereoPlacement::Mid : pl == 2 ? peq::StereoPlacement::Side : peq::StereoPlacement::Stereo;
    }
    return p;
}
} // namespace press::params
