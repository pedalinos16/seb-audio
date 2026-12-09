#include "AlignParameters.h"
#include "AlignFormat.h"

namespace align::params {
juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto pct = AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction([](float v, int) { return String(fmt::percent(v)); });
    auto msA = AudioParameterFloatAttributes().withLabel("ms").withStringFromValueFunction([](float v, int) { return String(fmt::ms(v)); });
    auto dbA = AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v, int) { return String(fmt::db(v)); });
    NormalisableRange<float> shift(10.0f, 1000.0f, 1.0f); shift.setSkewForCentre(150.0f);
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kFlex, 1 }, "Flexibility", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 50.0f, pct));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kMaxShift, 1 }, "Max Shift", shift, 250.0f, msA));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kTransient, 1 }, "Transient Protection", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 50.0f, pct));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kPitchMode, 1 }, "Pitch Alignment", kPitchModeNames, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kPitchAmount, 1 }, "Pitch Amount", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 100.0f, pct));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kLevel, 1 }, "Level Match", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 0.0f, pct));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kMonitor, 1 }, "Monitor", kMonitorNames, GuideAligned));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kVolume, 1 }, "Volume", NormalisableRange<float>(-60.0f, 6.0f, 0.1f), 0.0f, dbA));
    return l;
}
}
