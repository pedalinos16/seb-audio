#include "HumDisplay.h"
#include "../HumProcessor.h"
#include "gui/PeqLookAndFeel.h"

using namespace peq::ui;

namespace fixhum::ui {
HiResSpectrum::HiResSpectrum() : ring(kSize, 0.0f), window(kSize), work(2 * kSize), smooth(kSize / 2 + 1, -120.0f), scratch(4096) {
    for (int i = 0; i < kSize; ++i) window[size_t(i)] = 0.5f - 0.5f * std::cos(2.0f * juce::MathConstants<float>::pi * (float(i) + 0.5f) / kSize);
}

bool HiResSpectrum::update(peq::AnalyzerFifo& fifo, double rate) {
    fs = rate;
    for (int got; (got = fifo.pull(scratch.data(), int(scratch.size()))) > 0;)
        for (int i = 0; i < got; ++i) { ring[size_t(writePos)] = scratch[size_t(i)]; writePos = (writePos + 1) % kSize; ++fresh; }
    if (fresh < kSize / 8) return false;
    fresh = 0;
    for (int i = 0; i < kSize; ++i) work[size_t(i)] = ring[size_t((writePos + i) % kSize)] * window[size_t(i)];
    std::fill(work.begin() + kSize, work.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform(work.data(), true);
    const float norm = 4.0f / kSize;   // Hann, one-sided: a full-scale sine reads 0 dB
    for (int k = 0; k <= kSize / 2; ++k) {
        const float db = juce::Decibels::gainToDecibels(work[size_t(k)] * norm, -120.0f);
        smooth[size_t(k)] = db > smooth[size_t(k)] ? db : smooth[size_t(k)] + (db - smooth[size_t(k)]) * 0.35f;
    }
    return true;
}

float HiResSpectrum::levelDb(float f0, float f1) const {
    const double bin = fs / kSize;
    const int a = juce::jlimit(0, kSize / 2, int(f0 / bin)), b = juce::jlimit(a, kSize / 2, int(std::ceil(f1 / bin)));
    float m = -120.0f; for (int k = a; k <= b; ++k) m = std::max(m, smooth[size_t(k)]);
    return m;
}

HumDisplay::HumDisplay(HumProcessor& p) : proc(p) { startTimerHz(30); }

void HumDisplay::timerCallback() {
    in.update(proc.inputFifo, proc.currentRate); out.update(proc.outputFifo, proc.currentRate);
    const auto st = proc.engine.status();
    const int n = int(proc.apvts.getRawParameterValue(params::kHarmonics)->load());
    const float target = juce::jlimit(400.0f, 4000.0f, float(st.frequency) * float(n + 1.5));
    fMax += (target - fMax) * 0.2f;
    repaint();
}

float HumDisplay::xFor(float f) const { return float(getWidth()) * std::log(f / 20.0f) / std::log(fMax / 20.0f); }
float HumDisplay::yFor(float db) const { return juce::jmap(juce::jlimit(-110.0f, 0.0f, db), 0.0f, -110.0f, 18.0f, float(getHeight()) - 16.0f); }

void HumDisplay::paint(juce::Graphics& g) {
    const auto b = getLocalBounds().toFloat();
    const auto sig = juce::Colour(0xffffc061);
    drawGraphBackground(g, b, 6.0f);
    const auto st = proc.engine.status();
    const int n = int(proc.apvts.getRawParameterValue(params::kHarmonics)->load());
    const bool protect = proc.apvts.getRawParameterValue(params::kProtect)->load() > 0.5f;
    // grid
    g.setFont(juce::FontOptions(10.0f));
    for (float f : { 30.f, 50.f, 60.f, 100.f, 200.f, 300.f, 500.f, 1000.f, 2000.f, 3000.f }) {
        if (f > fMax) break;
        const float x = xFor(f);
        g.setColour(colours::grid); g.drawVerticalLine(int(x), 14, b.getHeight() - 14);
        g.setColour(colours::gridText); g.drawText(f >= 1000 ? juce::String(int(f / 1000)) + "k" : juce::String(int(f)), int(x) + 3, int(b.getHeight()) - 14, 34, 12, juce::Justification::left);
    }
    for (float db : { -20.f, -40.f, -60.f, -80.f, -100.f }) {
        g.setColour(colours::grid.withAlpha(0.5f)); g.drawHorizontalLine(int(yFor(db)), 0, b.getWidth());
        g.setColour(colours::gridText); g.drawText(juce::String(int(db)), int(b.getWidth()) - 34, int(yFor(db)) - 12, 30, 12, juce::Justification::right);
    }
    // spectra: one point per pixel column, maximum over the bins under it
    auto path = [&](const HiResSpectrum& s, bool closed) {
        juce::Path p; const int w = getWidth();
        for (int x = 0; x < w; ++x) {
            const float f0 = 20.0f * std::pow(fMax / 20.0f, float(x) / float(w)), f1 = 20.0f * std::pow(fMax / 20.0f, float(x + 1) / float(w));
            const float y = yFor(s.levelDb(f0, f1));
            if (x == 0) p.startNewSubPath(0, y); else p.lineTo(float(x), y);
        }
        if (closed) { p.lineTo(b.getWidth(), b.getHeight()); p.lineTo(0, b.getHeight()); p.closeSubPath(); }
        return p;
    };
    g.setColour(juce::Colour(0x30808a99)); g.fillPath(path(in, true));
    g.setColour(juce::Colour(0x60808a99)); g.strokePath(path(in, false), juce::PathStrokeType(1.0f));
    strokeGlow(g, path(out, false), sig, 1.4f);
    // hum lines and their reduction
    const bool active = st.locked;
    for (int k = 1; k <= n; ++k) {
        const float f = float(st.frequency) * float(k); if (f > fMax) break;
        const float x = xFor(f), red = st.appliedDb[size_t(k - 1)];
        g.setColour((active ? sig : colours::gridText).withAlpha(0.35f));
        g.drawVerticalLine(int(x), 14, b.getHeight() - 14);
        if (red > 0.5f) {
            const float h = juce::jmap(juce::jmin(60.0f, red), 0.0f, 60.0f, 0.0f, b.getHeight() * 0.45f);
            g.setColour(colours::reduction.withAlpha(0.85f)); g.fillRoundedRectangle(x - 2.5f, 14.0f, 5.0f, h, 2.0f);
        } else if (protect && active) {
            g.setColour(juce::Colour(0xff7ee081)); g.fillEllipse(x - 3.5f, 16.0f, 7.0f, 7.0f);
        }
    }
    // readout
    g.setFont(juce::FontOptions(12.5f, juce::Font::bold));
    const auto txt = active ? juce::String::formatted("%d Hz FAMILY   %.2f Hz   LOCKED   prominence %.0f dB", st.family, st.frequency, st.prominenceDb)
                            : juce::String("SEARCHING FOR HUM ...");
    g.setColour(active ? sig : colours::gridText.brighter(0.2f));
    g.drawText(txt, juce::Rectangle<float>(10, 4, b.getWidth() - 20, 16), juce::Justification::centredLeft);
    if (protect) { g.setColour(juce::Colour(0xff7ee081)); g.setFont(juce::FontOptions(11.0f)); g.drawText("green = protected (no stationary hum)", juce::Rectangle<float>(10, 4, b.getWidth() - 50, 16), juce::Justification::centredRight); }
}
} // namespace fixhum::ui
