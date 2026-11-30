#include "ClipParameters.h"

namespace fixclip::params {
juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto db = [](const char* unit) { return AudioParameterFloatAttributes().withLabel(unit).withStringFromValueFunction([unit](float v, int) { return String(v, 1) + " " + unit; }); };
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kAuto, 1 }, "Auto Threshold", true));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kThreshold, 1 }, "Threshold", NormalisableRange<float>(-24.0f, 0.0f, 0.01f), -1.0f, db("dBFS")));
    l.add(std::make_unique<AudioParameterInt>(ParameterID { kQuality, 1 }, "Quality", 1, 8, 3, AudioParameterIntAttributes().withStringFromValueFunction([](int v, int) { return String(v) + (v == 1 ? " pass" : " passes"); })));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kGain, 1 }, "Output Gain", NormalisableRange<float>(-24.0f, 0.0f, 0.01f), -3.0f, db("dB")));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kAutoGain, 1 }, "Auto Gain", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kDelta, 1 }, "Output Restored Only", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    return l;
}

void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    autoT = s.getRawParameterValue(kAuto); threshold = s.getRawParameterValue(kThreshold); quality = s.getRawParameterValue(kQuality);
    gain = s.getRawParameterValue(kGain); autoGain = s.getRawParameterValue(kAutoGain); delta = s.getRawParameterValue(kDelta); bypass = s.getRawParameterValue(kBypass);
}

Params Refs::read() const noexcept {
    Params p; p.autoThreshold = autoT->load() > 0.5f; p.thresholdDb = threshold->load(); p.quality = juce::jlimit(1, 8, int(quality->load()));
    p.outputGainDb = gain->load(); p.autoGain = autoGain->load() > 0.5f; p.deltaOnly = delta->load() > 0.5f; p.bypass = bypass->load() > 0.5f;
    return p;
}
} // namespace fixclip::params
