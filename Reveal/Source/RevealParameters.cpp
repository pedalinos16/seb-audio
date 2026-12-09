#include "RevealParameters.h"
#include "maskcore/RevealFormat.h"

namespace reveal::params {
juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto attr = [](std::function<std::string(float)> f, const char* unit) {
        return AudioParameterFloatAttributes().withLabel(unit).withStringFromValueFunction([f](float v, int) { return String(f(v)); });
    };
    auto skewed = [](float a, float b, float centre) { NormalisableRange<float> r(a, b); r.setSkewForCentre(centre); return r; };
    auto logRange = NormalisableRange<float>(20.0f, 20000.0f, [](float s, float e, float v) { return s * std::pow(e / s, v); },
                                             [](float s, float e, float v) { return std::log(v / s) / std::log(e / s); });
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kMode, 1 }, "Mode", kModes, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kModel, 1 }, "Model", kModels, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kLevelMode, 1 }, "Listening Level", kLevelModes, 1));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kListening, 1 }, "Listening On", kListenings, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kCalSpl, 1 }, "Calibration Monitors (0 dBFS sine)",
        NormalisableRange<float>(70.0f, 110.0f, 1.0f), 90.0f, attr([](float v) { return fmt::dbSpl(v); }, "dB SPL")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kCalSplHp, 1 }, "Calibration Headphones (0 dBFS sine)",
        NormalisableRange<float>(70.0f, 110.0f, 1.0f), 90.0f, attr([](float v) { return fmt::dbSpl(v); }, "dB SPL")));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kAnalysis, 1 }, "Stereo Analysis", kAnalysisModes, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kAmount, 1 }, "Amount", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 50.0f,
        attr([](float v) { return fmt::percent(v); }, "%")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kSensitivity, 1 }, "Sensitivity", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 50.0f,
        attr([](float v) { return fmt::percent(v); }, "%")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kAttack, 1 }, "Attack", skewed(1.0f, 200.0f, 20.0f), 20.0f,
        attr([](float v) { return fmt::ms(v); }, "ms")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kRelease, 1 }, "Release", skewed(10.0f, 2000.0f, 200.0f), 200.0f,
        attr([](float v) { return fmt::ms(v); }, "ms")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kMaxCut, 1 }, "Max Cut", NormalisableRange<float>(0.0f, 24.0f, 0.1f), 9.0f,
        attr([](float v) { return fmt::db(v); }, "dB")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kMaxLift, 1 }, "Max Lift", NormalisableRange<float>(0.0f, 12.0f, 0.1f), 4.0f,
        attr([](float v) { return fmt::db(v); }, "dB")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kFreqLo, 1 }, "Low Limit", logRange, 100.0f, attr([](float v) { return fmt::hz(v); }, "Hz")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kFreqHi, 1 }, "High Limit", logRange, 12000.0f, attr([](float v) { return fmt::hz(v); }, "Hz")));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kApply, 1 }, "Apply To", kApplyModes, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kEngine, 1 }, "Processing", kEngines, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kMix, 1 }, "Mix", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
        attr([](float v) { return fmt::percent(v); }, "%")));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kOutput, 1 }, "Output", NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f,
        attr([](float v) { return fmt::dbSigned(v); }, "dB")));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kListen, 1 }, "Listen", kListenModes, 0));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    return l;
}
void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    mode = s.getRawParameterValue(kMode); calSpl = s.getRawParameterValue(kCalSpl);
    analysis = s.getRawParameterValue(kAnalysis); bypass = s.getRawParameterValue(kBypass);
    amount = s.getRawParameterValue(kAmount); sens = s.getRawParameterValue(kSensitivity);
    attack = s.getRawParameterValue(kAttack); release = s.getRawParameterValue(kRelease);
    maxCut = s.getRawParameterValue(kMaxCut); maxLift = s.getRawParameterValue(kMaxLift);
    freqLo = s.getRawParameterValue(kFreqLo); freqHi = s.getRawParameterValue(kFreqHi);
    apply = s.getRawParameterValue(kApply); engine = s.getRawParameterValue(kEngine);
    mix = s.getRawParameterValue(kMix); output = s.getRawParameterValue(kOutput); listen = s.getRawParameterValue(kListen);
    model = s.getRawParameterValue(kModel); levelMode = s.getRawParameterValue(kLevelMode);
    listening = s.getRawParameterValue(kListening); calSplHp = s.getRawParameterValue(kCalSplHp);
}
UnmaskParams Refs::read() const noexcept {
    UnmaskParams p;
    p.mode = UnmaskMode(juce::jlimit(0, 1, int(mode->load()))); p.amount = amount->load() / 100.0;
    p.sensitivity = sens->load() / 100.0; p.attackMs = attack->load(); p.releaseMs = release->load();
    p.maxCutDb = maxCut->load(); p.maxLiftDb = maxLift->load(); p.freqLo = freqLo->load(); p.freqHi = freqHi->load();
    p.apply = ApplyTo(juce::jlimit(0, 2, int(apply->load()))); p.engine = Engine(juce::jlimit(0, 1, int(engine->load())));
    p.mix = mix->load() / 100.0; p.outDb = output->load();
    const int li = juce::jlimit(0, 3, int(listen->load()));
    p.delta = li == 1;
    p.listen = li == 2 ? Listen::TargetMasked : li == 3 ? Listen::MaskerMasking : Listen::Off;
    p.bypass = bypass->load() > 0.5f;
    p.headphones = int(listening->load()) == 1; p.levelModel = int(model->load()) == 1;
    p.fullScaleDbSpl = p.headphones ? calSplHp->load() : calSpl->load();   // the processor replaces this in Auto mode
    return p;
}
} // namespace reveal::params
