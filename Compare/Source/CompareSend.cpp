// Compare Send: place before the plugins you want to A/B; Compare (after them) shows this signal as the "REFERENCE SEND" tab.
// Audio passes through unchanged.
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/SendRing.h"
#include "gui/PeqLookAndFeel.h"

class CompareSendProcessor : public juce::AudioProcessor {
public:
    CompareSendProcessor() : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)) { ring.open(); }
    void prepareToPlay(double, int samplesPerBlock) override { scratch.setSize(2, std::max(1, samplesPerBlock)); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
        return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) override { send(b); }
    void processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) override {
        const int n = b.getNumSamples(); if (scratch.getNumSamples() < n) return;
        for (int c = 0; c < std::min(2, b.getNumChannels()); ++c) for (int i = 0; i < n; ++i) scratch.setSample(c, i, float(b.getSample(c, i)));
        juce::AudioBuffer<float> view(scratch.getArrayOfWritePointers(), std::min(2, b.getNumChannels()), n); send(view);
    }
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Compare Send"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    std::atomic<bool> active { false };
private:
    void send(juce::AudioBuffer<float>& b) {
        bool playing = false; int64_t pos = 0;
        if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) { playing = p->getIsPlaying(); pos = p->getTimeInSamples().orFallback(0); }
        if (playing && b.getNumChannels() > 0) ring.write(b.getReadPointer(0), b.getNumChannels() > 1 ? b.getReadPointer(1) : nullptr, b.getNumSamples(), pos);
        active = playing && ring.isOpen();
    }
    compare::SendRing ring;
    juce::AudioBuffer<float> scratch;
};

class CompareSendEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit CompareSendEditor(CompareSendProcessor& p) : AudioProcessorEditor(p), proc(p) { setSize(320, 120); startTimerHz(4); }
    void paint(juce::Graphics& g) override {
        g.fillAll(peq::ui::colours::bg);
        g.setColour(peq::ui::colours::curve); g.setFont(juce::FontOptions(17.0f, juce::Font::bold));
        g.drawText("COMPARE SEND", getLocalBounds().removeFromTop(50), juce::Justification::centred);
        g.setFont(juce::FontOptions(11.5f)); g.setColour(peq::ui::colours::gridText);
        g.drawFittedText("Put this before the plugins to A/B and Compare after them.\nSelect the REFERENCE SEND tab in Compare.", getLocalBounds().withTrimmedTop(44).reduced(10, 0).withHeight(40), juce::Justification::centred, 2);
        g.setColour(proc.active.load() ? juce::Colour(0xff7ee081) : peq::ui::colours::grid);
        g.fillEllipse(12, float(getHeight() - 22), 10, 10);
        g.setColour(peq::ui::colours::gridText); g.drawText(proc.active.load() ? "sending" : "idle (start playback)", 28, getHeight() - 26, 200, 18, juce::Justification::centredLeft);
    }
private:
    void timerCallback() override { repaint(); }
    CompareSendProcessor& proc;
};
juce::AudioProcessorEditor* CompareSendProcessor::createEditor() { return new CompareSendEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CompareSendProcessor(); }
