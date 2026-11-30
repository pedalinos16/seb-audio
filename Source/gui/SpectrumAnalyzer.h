#pragma once
#include <juce_dsp/juce_dsp.h>
#include "../AnalyzerFifo.h"

namespace peq::ui {
// GUI-thread spectrum: FFT 8192, Hann window, 4.5 dB/oct tilt (0 dB at 1 kHz), smooth decay.
class SpectrumAnalyzer {
public:
    static constexpr int kOrder = 13, kSize = 1 << kOrder;
    SpectrumAnalyzer();
    // pulls new samples; returns true if spectrum changed
    bool update(AnalyzerFifo& fifo, double sampleRate);
    // level in dB at frequency (interpolated / max over bins covered by [f0,f1])
    float levelAt(float f0, float f1) const;
    void clear();
private:
    juce::dsp::FFT fft { kOrder };
    std::vector<float> ring, window, work, display, scratch;
    int writePos = 0, newSamples = 0;
    double fs = 48000.0;
};
} // namespace peq::ui
