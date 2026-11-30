#include "CalmParameters.h"

namespace calm::params {
juce::String bandId(int b, const char* what) { return "w" + juce::String(b + 1) + "_" + what; }
juce::String freezeId(int b, const char* what) { return "fz" + juce::String(b + 1) + "_" + what; }

juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto num = [](int dec, const char* unit) { return AudioParameterFloatAttributes().withLabel(unit).withStringFromValueFunction([dec, unit](float v, int) { return String(v, dec) + (String(unit).isEmpty() ? "" : " " + String(unit)); }); };
    auto skewed = [](float a, float b, float centre) { NormalisableRange<float> r(a, b); r.setSkewForCentre(centre); return r; };
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kMode, 1 }, "Mode", StringArray { "Soft", "Hard" }, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kDepth, 1 }, "Depth", NormalisableRange<float>(0.0f, 20.0f, 0.01f), 5.0f, num(2, "")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kDetail, 1 }, "Detail", NormalisableRange<float>(0.0f, 10.0f, 0.01f), 5.0f, num(2, "")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kAttack, 1 }, "Attack", skewed(0.5f, 100.0f, 8.0f), 5.0f, num(1, "ms")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kRelease, 1 }, "Release", skewed(5.0f, 500.0f, 60.0f), 60.0f, num(0, "ms")));
    for (auto [id, name] : { std::pair { kDetailTiltLo, "Detail Tilt Low" }, std::pair { kDetailTiltHi, "Detail Tilt High" },
                             std::pair { kAttackTiltLo, "Attack Tilt Low" }, std::pair { kAttackTiltHi, "Attack Tilt High" },
                             std::pair { kReleaseTiltLo, "Release Tilt Low" }, std::pair { kReleaseTiltHi, "Release Tilt High" } })
        l.add(std::make_unique<AudioParameterFloat>(ParameterID { id, 1 }, name, NormalisableRange<float>(-100.0f, 100.0f, 0.1f), 0.0f, num(0, "%")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kMaxCut, 1 }, "Max Cut", NormalisableRange<float>(0.0f, 40.0f, 0.1f), 24.0f, num(1, "dB")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kHarmonic, 1 }, "Harmonic Protect", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 50.0f, num(0, "%")));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kQuality, 1 }, "Quality", StringArray { "Normal", "High", "Ultra" }, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kPhase, 1 }, "Phase", StringArray { "Minimum Phase", "Linear Phase" }, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kFocus, 1 }, "Stereo Focus", NormalisableRange<float>(-100.0f, 100.0f, 0.1f), 0.0f, num(0, "%")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kOut, 1 }, "Out Gain", NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, num(1, "dB")));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kResolution, 1 }, "Resolution", StringArray { "Low", "Normal", "High" }, 1));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kStereoMode, 1 }, "Stereo Mode", StringArray { "Left/Right", "Mid/Side" }, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kLink, 1 }, "Stereo Link", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f, num(0, "%")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kMix, 1 }, "Mix", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f, num(0, "%")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kTrim, 1 }, "Wet Trim", NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, num(1, "dB")));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kDelta, 1 }, "Delta", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kSidechain, 1 }, "External Sidechain", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kLowLatency, 1 }, "Low Latency", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kAutoGain, 1 }, "Auto Gain", false));
    { StringArray lb { "Off" }; for (int b = 1; b <= kNumWeightBands; ++b) lb.add("Band " + String(b));
      l.add(std::make_unique<AudioParameterChoice>(ParameterID { kListenBand, 1 }, "Band Listen", lb, 0)); }
    const auto def = defaultParams();
    auto freqRange = NormalisableRange<float>(20.0f, 20000.0f, [](float s, float e, float v) { return s * std::pow(e / s, v); },
                                              [](float s, float e, float v) { return std::log(v / s) / std::log(e / s); });
    auto qRange = NormalisableRange<float>(0.1f, 10.0f, [](float s, float e, float v) { return s * std::pow(e / s, v); },
                                           [](float s, float e, float v) { return std::log(v / s) / std::log(e / s); });
    for (int b = 0; b < kNumWeightBands; ++b) {
        const auto& d = def.bands[size_t(b)];
        const String n = "Depth Band " + String(b + 1) + " ";
        l.add(std::make_unique<AudioParameterBool>(ParameterID { bandId(b, "on"), 1 }, n + "On", d.enabled));
        l.add(std::make_unique<AudioParameterChoice>(ParameterID { bandId(b, "type"), 1 }, n + "Type", kBandTypes, int(d.type)));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID { bandId(b, "freq"), 1 }, n + "Freq", freqRange, float(d.freq),
            AudioParameterFloatAttributes().withLabel("Hz").withStringFromValueFunction([](float v, int) { return v >= 1000 ? String(v / 1000, 2) + " kHz" : String(int(v)) + " Hz"; })));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID { bandId(b, "sens"), 1 }, n + "Depth", NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, num(1, "dB")));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID { bandId(b, "q"), 1 }, n + "Q", qRange, 1.0f, num(2, "")));
        l.add(std::make_unique<AudioParameterChoice>(ParameterID { bandId(b, "slope"), 1 }, n + "Slope",
            StringArray { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" }, 1));
    }
    for (int b = 0; b < kNumFreeze; ++b) {
        const String n = "Freeze " + String(b + 1) + " ";
        l.add(std::make_unique<AudioParameterBool>(ParameterID { freezeId(b, "on"), 1 }, n + "On", false));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID { freezeId(b, "freq"), 1 }, n + "Freq", freqRange, 1000.0f,
            AudioParameterFloatAttributes().withLabel("Hz").withStringFromValueFunction([](float v, int) { return v >= 1000 ? String(v / 1000, 2) + " kHz" : String(int(v)) + " Hz"; })));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID { freezeId(b, "gain"), 1 }, n + "Cut", NormalisableRange<float>(-24.0f, 0.0f, 0.01f), 0.0f, num(1, "dB")));
        l.add(std::make_unique<AudioParameterFloat>(ParameterID { freezeId(b, "q"), 1 }, n + "Q", qRange, 4.0f, num(2, "")));
    }
    return l;
}

void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    mode = s.getRawParameterValue(kMode); depth = s.getRawParameterValue(kDepth); detail = s.getRawParameterValue(kDetail);
    attack = s.getRawParameterValue(kAttack); release = s.getRawParameterValue(kRelease);
    dtl = s.getRawParameterValue(kDetailTiltLo); dth = s.getRawParameterValue(kDetailTiltHi); atl = s.getRawParameterValue(kAttackTiltLo);
    ath = s.getRawParameterValue(kAttackTiltHi); rtl = s.getRawParameterValue(kReleaseTiltLo); rth = s.getRawParameterValue(kReleaseTiltHi);
    out = s.getRawParameterValue(kOut); quality = s.getRawParameterValue(kQuality); phase = s.getRawParameterValue(kPhase); focus = s.getRawParameterValue(kFocus); harm = s.getRawParameterValue(kHarmonic); autoGain = s.getRawParameterValue(kAutoGain); listenBand = s.getRawParameterValue(kListenBand);
    maxcut = s.getRawParameterValue(kMaxCut); res = s.getRawParameterValue(kResolution); sm = s.getRawParameterValue(kStereoMode);
    link = s.getRawParameterValue(kLink); mix = s.getRawParameterValue(kMix); trim = s.getRawParameterValue(kTrim);
    delta = s.getRawParameterValue(kDelta); bypass = s.getRawParameterValue(kBypass); sc = s.getRawParameterValue(kSidechain); lowLat = s.getRawParameterValue(kLowLatency);
    for (int b = 0; b < kNumWeightBands; ++b) {
        auto& x = bands[b];
        x.on = s.getRawParameterValue(bandId(b, "on")); x.type = s.getRawParameterValue(bandId(b, "type"));
        x.freq = s.getRawParameterValue(bandId(b, "freq")); x.sens = s.getRawParameterValue(bandId(b, "sens"));
        x.q = s.getRawParameterValue(bandId(b, "q")); x.slope = s.getRawParameterValue(bandId(b, "slope"));
    }
    for (int b = 0; b < kNumFreeze; ++b) {
        auto& z = frz[b];
        z.on = s.getRawParameterValue(freezeId(b, "on")); z.freq = s.getRawParameterValue(freezeId(b, "freq"));
        z.gain = s.getRawParameterValue(freezeId(b, "gain")); z.q = s.getRawParameterValue(freezeId(b, "q"));
    }
}

CalmParams Refs::read() const noexcept {
    CalmParams p = defaultParams();
    p.mode = Mode(juce::jlimit(0, 1, int(mode->load()))); p.depth = depth->load(); p.detail = detail->load();
    p.attackMs = attack->load(); p.releaseMs = release->load(); p.maxCutDb = maxcut->load();
    p.detailTiltLow = dtl->load() / 100.0; p.detailTiltHigh = dth->load() / 100.0; p.attackTiltLow = atl->load() / 100.0;
    p.attackTiltHigh = ath->load() / 100.0; p.releaseTiltLow = rtl->load() / 100.0; p.releaseTiltHigh = rth->load() / 100.0;
    p.quality = juce::jlimit(0, 2, int(quality->load())); p.phase = Phase(juce::jlimit(0, 1, int(phase->load())));
    p.focus = focus->load() / 100.0; p.outDb = out->load(); p.harmonicProtect = harm->load() / 100.0; p.autoGain = autoGain->load() > 0.5f; p.listenBand = juce::jlimit(0, kNumWeightBands, int(listenBand->load()));
    p.resolution = juce::jlimit(0, 2, int(res->load())); p.stereoMode = StereoMode(juce::jlimit(0, 1, int(sm->load())));
    p.link = link->load() / 100.0; p.mix = mix->load() / 100.0; p.trimDb = trim->load();
    p.delta = delta->load() > 0.5f; p.bypass = bypass->load() > 0.5f; p.sidechain = sc->load() > 0.5f; p.lowLatency = lowLat->load() > 0.5f;
    for (int b = 0; b < kNumWeightBands; ++b) {
        auto& o = p.bands[size_t(b)]; const auto& x = bands[b];
        o.enabled = x.on->load() > 0.5f; o.type = peq::BandType(juce::jlimit(0, 7, int(x.type->load())));
        o.freq = x.freq->load(); o.gainDb = x.sens->load(); o.q = x.q->load();
        o.slopeDbPerOct = kSlopes[juce::jlimit(0, 5, int(x.slope->load()))];
    }
    for (int b = 0; b < kNumFreeze; ++b) {
        auto& o = p.freeze[size_t(b)]; const auto& z = frz[b];
        o.enabled = z.on->load() > 0.5f; o.type = peq::BandType::Bell; o.freq = z.freq->load(); o.gainDb = z.gain->load(); o.q = z.q->load();
    }
    return p;
}
} // namespace calm::params
