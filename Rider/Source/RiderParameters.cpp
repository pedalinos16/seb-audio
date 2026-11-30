#include "RiderParameters.h"

namespace rider::params {
juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto num = [](int dec, const char* unit) { return AudioParameterFloatAttributes().withLabel(unit).withStringFromValueFunction([dec, unit](float v, int) { return String(v, dec) + " " + unit; }); };
    auto f = [&](const String& id, const char* nm, NormalisableRange<float> r, float d, AudioParameterFloatAttributes a) { l.add(std::make_unique<AudioParameterFloat>(ParameterID { id, 1 }, nm, r, d, a)); };
    f(kTarget, "Target", NormalisableRange<float>(-42.0f, 0.0f, 0.01f), -21.0f, num(1, "dB"));
    f(kVocalSens, "Vocal Sensitivity", NormalisableRange<float>(-12.0f, 12.0f, 0.01f), 0.0f, num(1, "dB"));
    f(kMusicSens, "Music Sensitivity", NormalisableRange<float>(-12.0f, 12.0f, 0.01f), 0.0f, num(1, "dB"));
    f(kRangeMin, "Range Min", NormalisableRange<float>(-24.0f, 0.0f, 0.01f), -6.0f, num(1, "dB"));
    f(kRangeMax, "Range Max", NormalisableRange<float>(0.0f, 24.0f, 0.01f), 6.0f, num(1, "dB"));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kAttack, 1 }, "Attack", StringArray { "Slow", "Fast" }, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kMode, 1 }, "Automation", StringArray { "Off", "Write", "Read" }, 0));
    f(kFader, "Rider Fader", NormalisableRange<float>(-float(kFaderRangeDb), float(kFaderRangeDb), 0.01f), 0.0f, num(2, "dB"));
    f(kLookahead, "Lookahead", NormalisableRange<float>(0.0f, 50.0f, 0.1f), 0.0f, num(1, "ms"));
    f(kOut, "Output", NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, num(1, "dB"));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kUseMusic, 1 }, "Music Side Chain", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    return l;
}
void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    target = s.getRawParameterValue(kTarget); vs = s.getRawParameterValue(kVocalSens); ms = s.getRawParameterValue(kMusicSens);
    rmin = s.getRawParameterValue(kRangeMin); rmax = s.getRawParameterValue(kRangeMax); atk = s.getRawParameterValue(kAttack);
    mode = s.getRawParameterValue(kMode); fader = s.getRawParameterValue(kFader); la = s.getRawParameterValue(kLookahead);
    out = s.getRawParameterValue(kOut); music = s.getRawParameterValue(kUseMusic); bypass = s.getRawParameterValue(kBypass);
}
RiderParams Refs::read() const noexcept {
    RiderParams p;
    p.targetDb = target->load(); p.vocalSensDb = vs->load(); p.musicSensDb = ms->load(); p.rangeMinDb = rmin->load(); p.rangeMaxDb = rmax->load();
    p.fast = atk->load() > 0.5f; p.mode = AutoMode(juce::jlimit(0, 2, int(mode->load()))); p.faderDb = fader->load();
    p.lookaheadMs = la->load(); p.outDb = out->load(); p.useMusic = music->load() > 0.5f; p.bypass = bypass->load() > 0.5f;
    return p;
}
}
