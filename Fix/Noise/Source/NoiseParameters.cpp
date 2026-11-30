#include "NoiseParameters.h"
#include "dsp/NoiseTuning.h"

namespace fixnoise::params {
juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto unit = [](const char* u, int dec) { return AudioParameterFloatAttributes().withLabel(u).withStringFromValueFunction([u, dec](float v, int) { return String(v, dec) + " " + u; }); };
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kMode, 1 }, "Mode", StringArray { "Adaptive", "Learned" }, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kReduction, 1 }, "Reduction", NormalisableRange<float>(0.0f, 40.0f, 0.1f), 12.0f, unit("dB", 1)));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kTonal, 1 }, "Tonal Reduction", NormalisableRange<float>(0.0f, 40.0f, 0.1f), 20.0f, unit("dB", 1)));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kThreshold, 1 }, "Threshold", NormalisableRange<float>(-10.0f, 10.0f, 0.1f), 0.0f, unit("dB", 1)));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kArtifact, 1 }, "Artifact Control", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 50.0f, unit("%", 0)));
    for (int i = 0; i < 8; ++i) {
        const double hz = tuning::kCurveHz[i];
        const String nm = "Curve " + (hz >= 1000 ? String(hz / 1000.0, 1) + " kHz" : String(int(hz)) + " Hz");
        l.add(std::make_unique<AudioParameterFloat>(ParameterID { curveId(i), 1 }, nm, NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f, unit("dB", 1)));
    }
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kDelta, 1 }, "Output Noise Only", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    return l;
}

void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    mode = s.getRawParameterValue(kMode); reduction = s.getRawParameterValue(kReduction); tonal = s.getRawParameterValue(kTonal);
    threshold = s.getRawParameterValue(kThreshold); artifact = s.getRawParameterValue(kArtifact);
    for (int i = 0; i < 8; ++i) curve[size_t(i)] = s.getRawParameterValue(curveId(i));
    delta = s.getRawParameterValue(kDelta); bypass = s.getRawParameterValue(kBypass);
}

Params Refs::read() const noexcept {
    Params p; p.mode = mode->load() > 0.5f ? Mode::Learned : Mode::Adaptive;
    p.reductionDb = reduction->load(); p.tonalReductionDb = tonal->load(); p.thresholdDb = threshold->load(); p.artifactControl = artifact->load();
    for (int i = 0; i < 8; ++i) p.curveDb[size_t(i)] = curve[size_t(i)]->load();
    p.deltaOnly = delta->load() > 0.5f; p.bypass = bypass->load() > 0.5f;
    return p;
}
} // namespace fixnoise::params
