#include "EssParameters.h"

namespace ess::params {
juce::String hzText(float hz) { return hz >= 1000.0f ? juce::String(hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz" : juce::String(int(hz)) + " Hz"; }

juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto dbAttr = [](int dec) { return AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([dec](float v, int) { return String(v, dec) + " dB"; }); };
    auto logRange = [](float a, float b) {
        return NormalisableRange<float>(a, b, [](float s, float e, float v) { return s * std::pow(e / s, v); },
                                        [](float s, float e, float v) { return std::log(v / s) / std::log(e / s); });
    };
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kMode, 1 }, "Mode", StringArray { "Allround", "Single Vocal" }, 1));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kThreshold, 1 }, "Threshold", NormalisableRange<float>(-80.0f, 0.0f, 0.01f), -20.0f,
        AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction([](float v, int) { return v <= -79.9f ? String("-inf dB") : String(v, 1) + " dB"; })));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kRange, 1 }, "Range", NormalisableRange<float>(0.0f, 24.0f, 0.01f), 12.0f, dbAttr(1)));
    auto hzAttr = AudioParameterFloatAttributes().withLabel("Hz").withStringFromValueFunction([](float v, int) { return hzText(v); });
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kHp, 1 }, "Detection High-Pass", logRange(2000.0f, 20000.0f), 6000.0f, hzAttr));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kLp, 1 }, "Detection Low-Pass", logRange(2000.0f, 20000.0f), 20000.0f, hzAttr));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kLookahead, 1 }, "Lookahead", NormalisableRange<float>(0.0f, 15.0f, 0.01f), 10.0f,
        AudioParameterFloatAttributes().withLabel("ms").withStringFromValueFunction([](float v, int) { return String(v, 1) + " ms"; })));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kLink, 1 }, "Stereo Link", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
        AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction([](float v, int) { return String(int(v)) + " %"; })));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kStereoMode, 1 }, "Stereo Mode", StringArray { "Stereo", "Mid", "Side" }, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kProcessing, 1 }, "Processing", StringArray { "Wide Band", "Split Band", "Spectral" }, 0));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kOversampling, 1 }, "Oversampling", StringArray { "Off", "2x", "4x" }, 0));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kSidechain, 1 }, "External Sidechain", false));
    l.add(std::make_unique<AudioParameterChoice>(ParameterID { kListen, 1 }, "Listen", StringArray { "Off", "Trigger", "Delta" }, 0));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kOutput, 1 }, "Output", NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, dbAttr(1)));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kBypass, 1 }, "Bypass", false));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kLookaheadOn, 1 }, "Lookahead Enabled", true));
    l.add(std::make_unique<AudioParameterBool>(ParameterID { kAutoThreshold, 1 }, "Auto Threshold", false));
    auto pct = AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction([](float v, int) { return String(int(v)) + " %"; });
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kSAmount, 1 }, "S Amount", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f, pct));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kShAmount, 1 }, "SH Amount", NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f, pct));
    l.add(std::make_unique<AudioParameterFloat>(ParameterID { kInput, 1 }, "Input", NormalisableRange<float>(-24.0f, 24.0f, 0.01f), 0.0f, dbAttr(1)));
    return l;
}

void Refs::bind(juce::AudioProcessorValueTreeState& s) {
    mode = s.getRawParameterValue(kMode); thr = s.getRawParameterValue(kThreshold); range = s.getRawParameterValue(kRange);
    hp = s.getRawParameterValue(kHp); lp = s.getRawParameterValue(kLp); la = s.getRawParameterValue(kLookahead);
    link = s.getRawParameterValue(kLink); sm = s.getRawParameterValue(kStereoMode); proc = s.getRawParameterValue(kProcessing);
    os = s.getRawParameterValue(kOversampling); sc = s.getRawParameterValue(kSidechain); listen = s.getRawParameterValue(kListen);
    out = s.getRawParameterValue(kOutput); bypass = s.getRawParameterValue(kBypass);
    laOn = s.getRawParameterValue(kLookaheadOn); in = s.getRawParameterValue(kInput); autoThr = s.getRawParameterValue(kAutoThreshold); sAmt = s.getRawParameterValue(kSAmount); shAmt = s.getRawParameterValue(kShAmount);
}

EssParams Refs::read() const noexcept {
    EssParams p;
    p.mode = DetectMode(juce::jlimit(0, 1, int(mode->load())));
    p.thresholdDb = thr->load(); p.rangeDb = range->load(); p.hpHz = hp->load(); p.lpHz = lp->load();
    p.lookaheadMs = la->load(); p.stereoLink = link->load() / 100.0;
    p.stereoMode = StereoMode(juce::jlimit(0, 2, int(sm->load())));
    p.processing = Processing(juce::jlimit(0, 2, int(proc->load())));
    p.oversampling = juce::jlimit(0, 2, int(os->load()));
    p.sidechain = sc->load() > 0.5f;
    p.listen = Listen(juce::jlimit(0, 2, int(listen->load())));
    p.outputDb = out->load(); p.bypass = bypass->load() > 0.5f;
    p.lookaheadOn = laOn->load() > 0.5f; p.inputDb = in->load(); p.autoThreshold = autoThr->load() > 0.5f; p.sAmount = sAmt->load() / 100.0; p.shAmount = shAmt->load() / 100.0;
    return p;
}
} // namespace ess::params
