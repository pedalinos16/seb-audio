#include "CrackleParameters.h"

namespace fixcrackle::params {
juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kAmount, 1 }, "Amount", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 60.0f,
        AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction([](float v, int) { return String(int(std::lround(v))) + " %"; })));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kQuality, 1 }, "Quality", StringArray { "Low", "Medium", "High" }, 1));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kLink, 1 }, "Stereo Link", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kDelta, 1 }, "Output Crackle Only", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    return l;
}

void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    amount = s.getRawParameterValue(kAmount); quality = s.getRawParameterValue(kQuality); link = s.getRawParameterValue(kLink);
    delta = s.getRawParameterValue(kDelta); bypass = s.getRawParameterValue(kBypass);
}

Params Refs::read() const noexcept {
    Params p; p.amount = amount->load(); p.quality = Quality(juce::jlimit(0, 2, int(quality->load())));
    p.link = link->load() > 0.5f; p.deltaOnly = delta->load() > 0.5f; p.bypass = bypass->load() > 0.5f;
    return p;
}
} // namespace fixcrackle::params
