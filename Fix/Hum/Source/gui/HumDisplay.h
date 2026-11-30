#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "AnalyzerFifo.h"

class HumProcessor;

namespace fixhum::ui {
// High-resolution spectrum (32768-point FFT, ~1.5 Hz bins at 48 kHz) for resolving the hum lines.
class HiResSpectrum {
public:
    static constexpr int kOrder = 15, kSize = 1 << kOrder;
    HiResSpectrum();
    bool update(peq::AnalyzerFifo&, double rate);   // true when a new frame was computed
    float levelDb(float f0, float f1) const;       // max over the bins covering [f0, f1]
private:
    juce::dsp::FFT fft { kOrder };
    std::vector<float> ring, window, work, smooth, scratch;
    int writePos = 0, fresh = 0; double fs = 48000;
};

// Hum lines with what is removed: input spectrum (grey), output (signature), per line a marker at k * f0 and the
// current reduction as a bar hanging from the top; lines left alone by "protect music" are marked green.
class HumDisplay : public juce::Component, private juce::Timer {
public:
    explicit HumDisplay(HumProcessor&);
    void paint(juce::Graphics&) override;
private:
    void timerCallback() override;
    float xFor(float f) const; float yFor(float db) const;
    HumProcessor& proc;
    HiResSpectrum in, out;
    float fMax = 1000;
};
} // namespace fixhum::ui
