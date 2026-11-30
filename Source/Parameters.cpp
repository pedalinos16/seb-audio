#include "Parameters.h"

namespace peq::params {

juce::String id(int band, const char* what) { return "b" + juce::String(band + 1) + "_" + what; }

juce::String freqToText(float hz, int) {
    return hz >= 1000.0f ? juce::String(hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz"
                         : juce::String(hz, hz >= 100.0f ? 0 : 1) + " Hz";
}
juce::String gainToText(float db, int) { return (db > 0 ? "+" : "") + juce::String(db, 1) + " dB"; }
juce::String qToText(float q, int) { return juce::String(q, q < 1.0f ? 3 : 2); }
float textToFreq(const juce::String& t) {
    const float v = t.getFloatValue();
    return t.containsIgnoreCase("k") ? v * 1000.0f : v;
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    auto freqRange = NormalisableRange<float>(10.0f, 30000.0f,
        [](float s, float e, float v) { return s * std::pow(e / s, v); },
        [](float s, float e, float v) { return std::log(v / s) / std::log(e / s); });
    auto qRange = NormalisableRange<float>(0.025f, 40.0f,
        [](float s, float e, float v) { return s * std::pow(e / s, v); },
        [](float s, float e, float v) { return std::log(v / s) / std::log(e / s); });

    for (int b = 0; b < kNumBands; ++b) {
        const String n = "Band " + String(b + 1) + " ";
        auto group = std::make_unique<AudioProcessorParameterGroup>("band" + String(b + 1), n.trim(), "|");
        group->addChild(std::make_unique<AudioParameterBool>(ParameterID { id(b, "on"), 1 }, n + "On", false));
        group->addChild(std::make_unique<AudioParameterChoice>(ParameterID { id(b, "type"), 1 }, n + "Type", kTypeNames, 0));
        group->addChild(std::make_unique<AudioParameterFloat>(ParameterID { id(b, "freq"), 1 }, n + "Freq", freqRange, 1000.0f,
            AudioParameterFloatAttributes().withLabel("Hz")
                .withStringFromValueFunction([](float v, int l) { return freqToText(v, l); })
                .withValueFromStringFunction([](const String& t) { return textToFreq(t); })));
        group->addChild(std::make_unique<AudioParameterFloat>(ParameterID { id(b, "gain"), 1 }, n + "Gain",
            NormalisableRange<float>(-30.0f, 30.0f), 0.0f,
            AudioParameterFloatAttributes().withLabel("dB")
                .withStringFromValueFunction([](float v, int l) { return gainToText(v, l); })));
        group->addChild(std::make_unique<AudioParameterFloat>(ParameterID { id(b, "q"), 1 }, n + "Q", qRange, 1.0f,
            AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int l) { return qToText(v, l); })));
        group->addChild(std::make_unique<AudioParameterChoice>(ParameterID { id(b, "slope"), 1 }, n + "Slope", kSlopeNames, 1));
        group->addChild(std::make_unique<AudioParameterChoice>(ParameterID { id(b, "place"), 1 }, n + "Placement", kPlaceNames, 0));
        // --- dynamic EQ (Phase B)
        auto msText = [](float v, int) { return v < 10.0f ? String(v, 1) + " ms" : String(int(v)) + " ms"; };
        group->addChild(std::make_unique<AudioParameterBool>(ParameterID { id(b, "dyn"), 1 }, n + "Dynamic", false));
        group->addChild(std::make_unique<AudioParameterFloat>(ParameterID { id(b, "range"), 1 }, n + "Dyn Range",
            NormalisableRange<float>(-30.0f, 30.0f), 0.0f,
            AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v, int l) { return gainToText(v, l); })));
        group->addChild(std::make_unique<AudioParameterFloat>(ParameterID { id(b, "thr"), 1 }, n + "Threshold",
            NormalisableRange<float>(-80.0f, 0.0f), -20.0f,
            AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v, int) { return String(v, 1) + " dB"; })));
        group->addChild(std::make_unique<AudioParameterBool>(ParameterID { id(b, "auto"), 1 }, n + "Auto Threshold", false));
        group->addChild(std::make_unique<AudioParameterFloat>(ParameterID { id(b, "atk"), 1 }, n + "Attack",
            NormalisableRange<float>(0.1f, 200.0f, 0.0f, 0.35f), 10.0f, AudioParameterFloatAttributes().withStringFromValueFunction(msText)));
        group->addChild(std::make_unique<AudioParameterFloat>(ParameterID { id(b, "rel"), 1 }, n + "Release",
            NormalisableRange<float>(5.0f, 3000.0f, 0.0f, 0.35f), 120.0f, AudioParameterFloatAttributes().withStringFromValueFunction(msText)));
        group->addChild(std::make_unique<AudioParameterFloat>(ParameterID { id(b, "knee"), 1 }, n + "Knee",
            NormalisableRange<float>(0.0f, 24.0f), 6.0f,
            AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(v, 1) + " dB"; })));
        group->addChild(std::make_unique<AudioParameterBool>(ParameterID { id(b, "sc"), 1 }, n + "External Sidechain", false));
        layout.add(std::move(group));
    }
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { kOutGain, 1 }, "Output Gain",
        NormalisableRange<float>(-36.0f, 36.0f), 0.0f,
        AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v, int l) { return gainToText(v, l); })));
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    layout.add(std::make_unique<AudioParameterChoice>(ParameterID { kPhaseMode, 1 }, "Phase Mode", kPhaseModeNames, 0));
    layout.add(std::make_unique<AudioParameterChoice>(ParameterID { kLpRes, 1 }, "Linear Phase Resolution", kLpResNames, 2));
    return layout;
}

void BandRefs::bind(juce::AudioProcessorValueTreeState& s, int b) {
    on = s.getRawParameterValue(id(b, "on")); type = s.getRawParameterValue(id(b, "type"));
    freq = s.getRawParameterValue(id(b, "freq")); gain = s.getRawParameterValue(id(b, "gain"));
    q = s.getRawParameterValue(id(b, "q")); slope = s.getRawParameterValue(id(b, "slope"));
    place = s.getRawParameterValue(id(b, "place"));
    dyn = s.getRawParameterValue(id(b, "dyn")); range = s.getRawParameterValue(id(b, "range"));
    thr = s.getRawParameterValue(id(b, "thr")); autoThr = s.getRawParameterValue(id(b, "auto"));
    atk = s.getRawParameterValue(id(b, "atk")); rel = s.getRawParameterValue(id(b, "rel"));
    knee = s.getRawParameterValue(id(b, "knee")); sc = s.getRawParameterValue(id(b, "sc"));
}

BandParams BandRefs::read() const noexcept {
    BandParams p;
    p.enabled = on->load() > 0.5f;
    p.type = BandType(juce::jlimit(0, 7, int(type->load())));
    p.freq = freq->load(); p.gainDb = gain->load(); p.q = q->load();
    p.slopeDbPerOct = kSlopes[juce::jlimit(0, 7, int(slope->load()))];
    p.placement = StereoPlacement(juce::jlimit(0, 4, int(place->load())));
    p.dyn.enabled = dyn->load() > 0.5f; p.dyn.rangeDb = range->load(); p.dyn.thresholdDb = thr->load();
    p.dyn.autoThreshold = autoThr->load() > 0.5f; p.dyn.attackMs = atk->load(); p.dyn.releaseMs = rel->load();
    p.dyn.kneeDb = knee->load(); p.dyn.sidechain = sc->load() > 0.5f;
    return p;
}

} // namespace peq::params
