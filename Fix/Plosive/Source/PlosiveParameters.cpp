#include "PlosiveParameters.h"

namespace fixplosive::params {
juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto pct = AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction([](float v, int) { return String(int(std::lround(v))) + " %"; });
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kSensitivity, 1 }, "Sensitivity", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 50.0f, pct));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kStrength, 1 }, "Strength", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 70.0f, pct));
    NormalisableRange<float> hz(50.0f, 500.0f, [](float s, float e, float v) { return s * std::pow(e / s, v); },
                                [](float s, float e, float v) { return std::log(v / s) / std::log(e / s); });
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kLimit, 1 }, "Frequency Limit", hz, 200.0f,
        AudioParameterFloatAttributes().withLabel("Hz").withStringFromValueFunction([](float v, int) { return String(int(std::lround(v))) + " Hz"; })));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kMode, 1 }, "Mode", StringArray { "Gentle", "Strong" }, 0));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kDelta, 1 }, "Output Removed Only", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    return l;
}

void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    sens = s.getRawParameterValue(kSensitivity); strength = s.getRawParameterValue(kStrength); limit = s.getRawParameterValue(kLimit);
    mode = s.getRawParameterValue(kMode); delta = s.getRawParameterValue(kDelta); bypass = s.getRawParameterValue(kBypass);
}

Params Refs::read() const noexcept {
    Params p; p.sensitivity = sens->load(); p.strength = strength->load(); p.freqLimitHz = limit->load();
    p.mode = mode->load() > 0.5f ? Mode::Strong : Mode::Gentle; p.deltaOnly = delta->load() > 0.5f; p.bypass = bypass->load() > 0.5f;
    return p;
}
} // namespace fixplosive::params
