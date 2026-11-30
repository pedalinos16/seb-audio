#include "ClickParameters.h"

namespace fixclick::params {
juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kMode, 1 }, "Mode", StringArray { "Clicks", "Mouth Clicks" }, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kSensitivity, 1 }, "Sensitivity", NormalisableRange<float>(0.0f, 10.0f, 0.01f), 5.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return String(v, 1); })));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kWiden, 1 }, "Click Widening", NormalisableRange<float>(0.0f, 2.0f, 0.01f), 0.1f,
        AudioParameterFloatAttributes().withLabel("ms").withStringFromValueFunction([](float v, int) { return String(v, 2) + " ms"; })));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kSkew, 1 }, "Frequency Skew", NormalisableRange<float>(-100.0f, 100.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction([](float v, int) { return (v > 0.05f ? "+" : "") + String(int(std::lround(v))) + " %"; })));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kLink, 1 }, "Stereo Link", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kDelta, 1 }, "Output Clicks Only", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    return l;
}

void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    mode = s.getRawParameterValue(kMode); sens = s.getRawParameterValue(kSensitivity); widen = s.getRawParameterValue(kWiden); skew = s.getRawParameterValue(kSkew);
    link = s.getRawParameterValue(kLink); delta = s.getRawParameterValue(kDelta); bypass = s.getRawParameterValue(kBypass);
}

Params Refs::read() const noexcept {
    Params p;
    p.mode = mode->load() > 0.5f ? Mode::Mouth : Mode::Clicks;
    p.maxLenMs = p.mode == Mode::Mouth ? 5.0 : 2.0;   // mouth clicks / lip smacks last longer
    p.sensitivity = sens->load(); p.widenMs = widen->load(); p.skew = skew->load() / 100.0; p.link = link->load() > 0.5f;
    p.listen = delta->load() > 0.5f ? Listen::Clicks : Listen::Off; p.bypass = bypass->load() > 0.5f;
    return p;
}
} // namespace fixclick::params
