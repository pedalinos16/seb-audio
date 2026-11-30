#include "SpectrumAnalyzer.h"

namespace peq::ui {
SpectrumAnalyzer::SpectrumAnalyzer()
    : ring(size_t(kSize), 0.0f), window(size_t(kSize)), work(size_t(2 * kSize)), display(size_t(kSize / 2 + 1), -120.0f), scratch(size_t(AnalyzerFifo::kSize)) {
    for (int i = 0; i < kSize; ++i) window.data()[i] = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * float(i) / float(kSize));
}

void SpectrumAnalyzer::clear() { std::fill(display.begin(), display.end(), -120.0f); }

bool SpectrumAnalyzer::update(AnalyzerFifo& fifo, double sampleRate) {
    fs = sampleRate;
    const int got = fifo.pull(scratch.data(), (int) scratch.size());
    for (int i = 0; i < got; ++i) { ring.data()[writePos] = scratch.data()[i]; writePos = (writePos + 1) & (kSize - 1); }
    newSamples += got;
    // decay ~ 30 dB/s at 60 fps
    const float decay = 0.5f;
    if (newSamples < kSize / 8) {
        for (auto& d : display) d = juce::jmax(-120.0f, d - decay);
        return got > 0;
    }
    newSamples = 0;
    for (int i = 0; i < kSize; ++i) work.data()[i] = ring.data()[(writePos + i) & (kSize - 1)] * window.data()[i];
    std::fill(work.data() + kSize, work.data() + 2 * kSize, 0.0f);
    fft.performFrequencyOnlyForwardTransform(work.data(), true);
    const float norm = 4.0f / float(kSize); // Hann coherent gain 0.5, one-sided x2
    for (int k = 1; k <= kSize / 2; ++k) {
        const float f = float(k * fs / kSize);
        const float db = juce::Decibels::gainToDecibels(work.data()[k] * norm, -140.0f) + 4.5f * std::log2(f / 1000.0f);
        auto* d = display.data(); d[k] = db > d[k] ? db : juce::jmax(db, d[k] - decay);
    }
    return true;
}

float SpectrumAnalyzer::levelAt(float f0, float f1) const {
    const float binHz = float(fs / kSize);
    int k0 = juce::jlimit(1, kSize / 2, int(f0 / binHz)), k1 = juce::jlimit(1, kSize / 2, int(f1 / binHz));
    if (k1 <= k0) {
        const float x = juce::jlimit(1.0f, float(kSize / 2 - 1), f0 / binHz);
        const int k = int(x); const float t = x - float(k);
        const auto* d = display.data(); return d[k] + t * (d[k + 1] - d[k]);
    }
    float m = -140.0f; for (int k = k0; k <= k1; ++k) m = juce::jmax(m, display.data()[k]);
    return m;
}
} // namespace peq::ui
