#include "BreathParameters.h"

namespace fixbreath::params {
juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto db = [](const char* unit) { return AudioParameterFloatAttributes().withLabel(unit).withStringFromValueFunction([unit](float v, int) { return String(v, 1) + " " + unit; }); };
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kMode, 1 }, "Mode", StringArray { "Gain", "Target" }, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kGain, 1 }, "Breath Gain", NormalisableRange<float>(-40.0f, -3.0f, 0.1f), -15.0f, db("dB")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kTarget, 1 }, "Target Level", NormalisableRange<float>(-80.0f, -20.0f, 0.1f), -50.0f, db("dBFS")));
    NormalisableRange<float> fr(5.0f, 100.0f, 0.1f); fr.setSkewForCentre(30.0f);
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kFade, 1 }, "Fade", fr, 30.0f,
        AudioParameterFloatAttributes().withLabel("ms").withStringFromValueFunction([](float v, int) { return String(int(std::lround(v))) + " ms"; })));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kSensitivity, 1 }, "Sensitivity", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 50.0f,
        AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction([](float v, int) { return String(int(std::lround(v))) + " %"; })));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kDelta, 1 }, "Output Removed Only", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    return l;
}

void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    mode = s.getRawParameterValue(kMode); gain = s.getRawParameterValue(kGain); target = s.getRawParameterValue(kTarget); fade = s.getRawParameterValue(kFade);
    sens = s.getRawParameterValue(kSensitivity); delta = s.getRawParameterValue(kDelta); bypass = s.getRawParameterValue(kBypass);
}

Params Refs::read() const noexcept {
    Params p; p.mode = mode->load() > 0.5f ? Mode::Target : Mode::Gain; p.gainDb = gain->load(); p.targetDb = target->load(); p.fadeMs = fade->load();
    p.sensitivity = sens->load(); p.deltaOnly = delta->load() > 0.5f; p.bypass = bypass->load() > 0.5f;
    return p;
}
} // namespace fixbreath::params
