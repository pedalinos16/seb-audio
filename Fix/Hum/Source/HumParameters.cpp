#include "HumParameters.h"

namespace fixhum::params {
juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto db = AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v, int) { return String(v, 1) + " dB"; });
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kBase, 1 }, "Hum Frequency", StringArray { "Auto", "50 Hz", "60 Hz", "Manual" }, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kManualHz, 1 }, "Manual Frequency", NormalisableRange<float>(40.0f, 70.0f, 0.01f), 50.0f,
        AudioParameterFloatAttributes().withLabel("Hz").withStringFromValueFunction([](float v, int) { return String(v, 2) + " Hz"; })));
    l.add(std::make_unique<AudioParameterInt>(ParameterID { kHarmonics, 1 }, "Harmonics", 1, kMaxHarmonics, 16,
        AudioParameterIntAttributes().withStringFromValueFunction([](int v, int) { return String(v) + (v == 1 ? " line" : " lines"); })));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kFundamental, 1 }, "Fundamental Reduction", NormalisableRange<float>(0.0f, 60.0f, 0.1f), 50.0f, db));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kHarmonicsDb, 1 }, "Harmonics Reduction", NormalisableRange<float>(0.0f, 60.0f, 0.1f), 40.0f, db));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kSlope, 1 }, "Harmonics Slope", NormalisableRange<float>(-6.0f, 12.0f, 0.1f), 2.0f,
        AudioParameterFloatAttributes().withLabel("dB/oct").withStringFromValueFunction([](float v, int) { return String(v, 1) + " dB/oct"; })));
    NormalisableRange<float> qr(5.0f, 100.0f, 0.1f); qr.setSkewForCentre(25.0f);
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kQ, 1 }, "Notch Q", qr, 25.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) { return "Q " + String(v, v < 10 ? 1 : 0); })));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kProtect, 1 }, "Protect Music", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kLinear, 1 }, "Linear Phase", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kDelta, 1 }, "Output Removed Only", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    return l;
}

void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    base = s.getRawParameterValue(kBase); manual = s.getRawParameterValue(kManualHz); harm = s.getRawParameterValue(kHarmonics);
    fund = s.getRawParameterValue(kFundamental); harmDb = s.getRawParameterValue(kHarmonicsDb); slope = s.getRawParameterValue(kSlope);
    q = s.getRawParameterValue(kQ); protect = s.getRawParameterValue(kProtect); linear = s.getRawParameterValue(kLinear);
    delta = s.getRawParameterValue(kDelta); bypass = s.getRawParameterValue(kBypass);
}

Params Refs::read() const noexcept {
    Params p;
    p.base = Base(juce::jlimit(0, 3, int(base->load()))); p.manualHz = manual->load();
    p.harmonics = juce::jlimit(1, kMaxHarmonics, int(harm->load()));
    p.fundamentalDb = fund->load(); p.harmonicsDb = harmDb->load(); p.slopeDbPerOct = slope->load(); p.q = q->load();
    p.protect = protect->load() > 0.5f; p.linearPhase = linear->load() > 0.5f; p.deltaOnly = delta->load() > 0.5f; p.bypass = bypass->load() > 0.5f;
    return p;
}
} // namespace fixhum::params
