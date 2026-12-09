#include "CeilingParameters.h"

namespace ceiling::params {
juce::StringArray styleNames() { juce::StringArray s; for (const auto& st : kStyles) s.add(st.name); return s; }

juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto num = [](int dec, const char* unit) { return AudioParameterFloatAttributes().withLabel(unit).withStringFromValueFunction([dec, unit](float v, int) { return String(v, dec) + (String(unit).isEmpty() ? "" : " " + String(unit)); }); };
    auto skewed = [](float a, float b, float centre) { NormalisableRange<float> r(a, b); r.setSkewForCentre(centre); return r; };
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kGain, 1 }, "Gain", NormalisableRange<float>(0.0f, 30.0f, 0.01f), 0.0f, num(2, "dB")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kCeiling, 1 }, "Output Level", NormalisableRange<float>(-30.0f, 0.0f, 0.01f), -0.1f, num(2, "dB")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kLookahead, 1 }, "Lookahead", NormalisableRange<float>(0.0f, 5.0f, 0.01f), 1.0f, num(2, "ms")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kAttack, 1 }, "Attack", skewed(0.0f, 1000.0f, 30.0f), 274.9f, num(1, "ms")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kRelease, 1 }, "Release", skewed(1.0f, 1000.0f, 100.0f), 400.0f, num(0, "ms")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kLinkT, 1 }, "Transient Link", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 75.0f, num(0, "%")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kLinkR, 1 }, "Release Link", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f, num(0, "%")));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kStyle, 1 }, "Style", styleNames(), 5));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kTruePeak, 1 }, "True Peak", false));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kOversampling, 1 }, "Oversampling", StringArray { "Off", "2x", "4x", "8x", "16x", "32x" }, 0));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kDc, 1 }, "DC Filter", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kUnity, 1 }, "Unity Gain", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kAudition, 1 }, "Audition Limiting", false));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kDither, 1 }, "Dither", StringArray { "Off", "16 bit", "24 bit" }, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kShaping, 1 }, "Noise Shaping", StringArray { "Optimized (none)", "Moderate", "Strong" }, 0));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    return l;
}

void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    gain = s.getRawParameterValue(kGain); ceil = s.getRawParameterValue(kCeiling); la = s.getRawParameterValue(kLookahead);
    atk = s.getRawParameterValue(kAttack); rel = s.getRawParameterValue(kRelease); lt = s.getRawParameterValue(kLinkT); lr = s.getRawParameterValue(kLinkR);
    style = s.getRawParameterValue(kStyle); tp = s.getRawParameterValue(kTruePeak); os = s.getRawParameterValue(kOversampling);
    dc = s.getRawParameterValue(kDc); unity = s.getRawParameterValue(kUnity); aud = s.getRawParameterValue(kAudition);
    dither = s.getRawParameterValue(kDither); shape = s.getRawParameterValue(kShaping); bypass = s.getRawParameterValue(kBypass);
}

CeilingParams Refs::read() const noexcept {
    CeilingParams p;
    p.gainDb = gain->load(); p.ceilingDb = ceil->load(); p.lookaheadMs = la->load(); p.attackMs = atk->load(); p.releaseMs = rel->load();
    p.linkTransient = lt->load() / 100.0; p.linkRelease = lr->load() / 100.0; p.style = juce::jlimit(0, kNumStyles - 1, int(style->load()));
    p.truePeak = tp->load() > 0.5f; p.oversamplingLog2 = juce::jlimit(0, 5, int(os->load())); p.dcFilter = dc->load() > 0.5f;
    p.unityGain = unity->load() > 0.5f; p.audition = aud->load() > 0.5f;
    const int d = juce::jlimit(0, 2, int(dither->load())); p.ditherBits = d == 1 ? 16 : d == 2 ? 24 : 0;
    p.noiseShaping = juce::jlimit(0, 2, int(shape->load())); p.bypass = bypass->load() > 0.5f;
    return p;
}
} // namespace ceiling::params
