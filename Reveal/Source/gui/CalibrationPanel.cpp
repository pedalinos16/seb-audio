#include "CalibrationPanel.h"
#include "../RevealProcessor.h"
#include "gui/PeqLookAndFeel.h"
#include "maskcore/RevealFormat.h"

namespace reveal::ui {
using namespace peq::ui;

CalibrationPanel::CalibrationPanel(RevealProcessor& p) : proc(p) {
    auto styleL = [this](juce::Label& l, float size) {
        l.setFont(juce::FontOptions(size)); l.setColour(juce::Label::textColourId, colours::curve.withAlpha(0.88f));
        l.setJustificationType(juce::Justification::topLeft); addAndMakeVisible(l);
    };
    stepsL.setText("1. Turn the monitors / headphones down, then press PLAY REFERENCE NOISE: Reveal outputs pink noise at -20 dBFS RMS "
                   "(both channels) instead of its input.\n"
                   "2. Raise the volume to your normal listening level.\n"
                   "3. Hold a phone with a sound level meter app (or an SPL meter) at your listening position, at ear height, "
                   "weighting C (or Z), response slow. Read the level after a few seconds and type it in below.\n"
                   "Headphones: hold the phone's microphone close to one ear cup (rough estimate).\n"
                   "Do not change the monitor volume afterwards. A phone app is usually within a few dB, which is good enough.",
                   juce::dontSendNotification);
    styleL(stepsL, 12.0f);
    splL.setText("Measured level (dB SPL)", juce::dontSendNotification); styleL(splL, 12.0f);
    styleL(resultL, 12.0f);
    resultL.setColour(juce::Label::textColourId, juce::Colour(0xff8be37a));
    splEdit.setInputRestrictions(7, "0123456789."); addAndMakeVisible(splEdit);
    splEdit.setTextToShowWhenEmpty("e.g. 72", colours::gridText);
    splEdit.setTooltip("Level you measured at the listening position while the reference noise plays, in dB SPL (50-90)");
    noiseB.setTooltip("Replace Reveal's output with pink noise at -20 dBFS RMS on both channels; click again to stop");
    applySplB.setTooltip("Calibrate from the measured level; the listening level is then set to Manual");
    closeB.setTooltip("Close the assistant and stop the reference noise");
    noiseB.setClickingTogglesState(true);
    noiseB.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffff8ad8));
    noiseB.onClick = [this] { proc.calNoise = noiseB.getToggleState(); };
    applySplB.onClick = [this] {
        const auto t = splEdit.getText().trim();
        if (t.isEmpty()) return;
        const float v = t.getFloatValue();
        if (v < 50 || v > 90) {   // calibration range 70-110 dB SPL = noise 50-90 dB SPL
            resultL.setText(v < 50 ? "Below 50 dB SPL: raise the volume (the noise must be clearly louder than the room) and measure again."
                                   : "Above 90 dB SPL: too loud for a listening level, turn the volume down and measure again.",
                            juce::dontSendNotification);
            return;
        }
        proc.applyMeasuredSpl(v);
        resultL.setText("Calibrated (" + juce::String(proc.headphones() ? "headphones" : "monitors") + "): 0 dBFS sine = "
                        + juce::String(reveal::fmt::dbSpl(v - RevealProcessor::kNoiseDbfs)) + ", listening level set to Manual.",
                        juce::dontSendNotification);
    };
    closeB.onClick = [this] { proc.calNoise = false; noiseB.setToggleState(false, juce::dontSendNotification); if (onClose) onClose(); };
    for (auto* b : { &noiseB, &applySplB, &closeB }) addAndMakeVisible(b);
}

void CalibrationPanel::update() {
    noiseB.setToggleState(proc.calNoise.load(), juce::dontSendNotification);
}

void CalibrationPanel::paint(juce::Graphics& g) {
    g.fillAll(juce::Colours::black.withAlpha(0.55f));
    auto r = getLocalBounds().reduced(40, 30).toFloat();
    drawPanel(g, r);
    g.setColour(juce::Colour(0xffff8ad8)); g.setFont(juce::FontOptions(17.0f));
    g.drawText("Calibration assistant (" + juce::String(proc.headphones() ? "headphones" : "monitors") + ")",
               r.reduced(20, 12).removeFromTop(24), juce::Justification::centredLeft);
}

void CalibrationPanel::resized() {
    auto r = getLocalBounds().reduced(40, 30).reduced(20, 12);
    r.removeFromTop(30);
    stepsL.setBounds(r.removeFromTop(96)); r.removeFromTop(6);
    noiseB.setBounds(r.removeFromTop(28).removeFromLeft(220)); r.removeFromTop(12);
    { auto row = r.removeFromTop(26); splL.setBounds(row.removeFromLeft(250)); splEdit.setBounds(row.removeFromLeft(80)); row.removeFromLeft(8); applySplB.setBounds(row.removeFromLeft(80)); }
    r.removeFromTop(10);
    resultL.setBounds(r.removeFromTop(40));
    closeB.setBounds(r.removeFromBottom(28).removeFromRight(100));
}
} // namespace reveal::ui
