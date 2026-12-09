#include "RevealGraph.h"
#include "../RevealProcessor.h"
#include "gui/PeqLookAndFeel.h"
#include "maskcore/RevealFormat.h"

namespace reveal::ui {
using namespace peq::ui;
namespace {
const juce::Colour kTarget { 0xffff8ad8 }, kMasker = colours::reference, kThr { 0xfff2f4f8 }, kMasked { 0xffff5a4f };
double channelHz(const RevealProcessor& p, int i) {
    const auto& b = p.analysis.bank();
    return i < b.channels() ? b.fc(i) : maskcore::camToHz(0.75 + 0.5 * i);
}
juce::String uiStr(const std::string& s) { return juce::String(s); }
}

RevealGraph::RevealGraph(RevealProcessor& p) : proc(p) { tDb.fill(kMinDb); mDb.fill(kMinDb); thDb.fill(kMinDb); }

Axis RevealGraph::axis() const { return Axis(juce::jlimit(0, 2, int(proc.uiState.getProperty("axis", 0)))); }
float RevealGraph::xFor(double f) const { return exc.getX() + exc.getWidth() * axisPos(axis(), f); }

void RevealGraph::resized() {
    auto r = getLocalBounds().toFloat().reduced(6);
    r.removeFromLeft(38); r.removeFromRight(44); r.removeFromTop(22); r.removeFromBottom(16);
    loss = r.removeFromBottom(r.getHeight() * 0.24f);
    r.removeFromBottom(16);
    exc = r;
    loss.setX(exc.getX()); loss.setWidth(exc.getWidth());
}

void RevealGraph::setFrame(const maskcore::DisplayFrame& d, double dt, bool targetActive) {
    nch = d.nch; hasData = true;
    // curves: fast attack, ~150 ms fall for readability
    const float aAvg = float(1.0 - std::exp(-dt / kAvgSec)), fall = float(kPeakFallDbPerSec * dt);
    for (int i = 0; i < nch; ++i) {
        auto follow = [](float& s, float v) { s = v > s ? v : s + 0.25f * (v - s); };
        follow(tDb[size_t(i)], d.targetDb[i]); follow(mDb[size_t(i)], d.maskerDb[i]);
        thDb[size_t(i)] = d.thresholdDb[i]; mgDb[size_t(i)] = d.marginDb[i]; follow(lDb[size_t(i)], d.lossDb[i]);
        // loss lane: average over ~2 s of target activity (bars) and a slowly falling peak (line): readable values
        // instead of the frame-by-frame loss, which changes with every syllable
        const float l = std::min(d.lossDb[i], kLossMax);
        if (targetActive) avgL[size_t(i)] += aAvg * (l - avgL[size_t(i)]);
        peakL[size_t(i)] = std::max(targetActive ? l : 0.0f, peakL[size_t(i)] - fall);
    }
}

void RevealGraph::setOverlay(const maskcore::MultiFrame& m, int target, const std::vector<juce::Colour>& cols) {
    nOver = 0;
    for (int t = 0; t < m.nTracks && nOver <= maskcore::kMaxTracks; ++t) {
        if (t == target || !m.tracks[t].aligned) continue;
        auto& o = over[size_t(nOver)];
        for (int i = 0; i < m.nch; ++i) o[size_t(i)] = float(maskcore::powToDb(m.tracks[t].E[i]));
        overCol[size_t(nOver)] = t < int(cols.size()) ? cols[size_t(t)] : colours::band(t);
        ++nOver;
    }
}

void RevealGraph::decay() {
    for (int i = 0; i < nch; ++i) { tDb[size_t(i)] -= 1.0f; mDb[size_t(i)] -= 1.0f; lDb[size_t(i)] *= 0.9f; peakL[size_t(i)] = std::max(0.0f, peakL[size_t(i)] - 0.15f); }
}

void RevealGraph::paint(juce::Graphics& g) {
    drawGraphBackground(g, getLocalBounds().toFloat(), 8.0f);
    const auto ax = axis();
    auto yFor = [&](float db) { return exc.getBottom() - exc.getHeight() * (juce::jlimit(kMinDb, kMaxDb, db) - kMinDb) / (kMaxDb - kMinDb); };
    auto yLoss = [&](float db) { return loss.getBottom() - loss.getHeight() * juce::jlimit(0.0f, 1.0f, db / kLossMax); };
    g.setFont(juce::FontOptions(10.0f));
    // frequency grid (labels in Hz / kHz, scale name in the corner)
    float lastX = -1000.0f;
    for (double f : kTicks) {
        const float x = xFor(f);
        g.setColour(colours::grid); g.drawVerticalLine(int(x), exc.getY(), exc.getBottom()); g.drawVerticalLine(int(x), loss.getY(), loss.getBottom());
        if (x - lastX < 26.0f) continue;
        lastX = x;
        g.setColour(colours::gridText); g.drawText(tickLabel(f), int(x) - 16, int(loss.getBottom()) + 2, 32, 12, juce::Justification::centred);
    }
    // excitation scale (left)
    for (int db = 0; db <= 100; db += 10) {
        const float y = yFor(float(db));
        g.setColour(colours::grid); g.drawHorizontalLine(int(y), exc.getX(), exc.getRight());
        g.setColour(colours::gridText); g.drawText(juce::String(db), int(exc.getX()) - 36, int(y) - 6, 30, 12, juce::Justification::centredRight);
    }
    g.drawText("dB", int(exc.getX()) - 36, int(exc.getY()) - 18, 30, 12, juce::Justification::centredRight);
    g.drawText(juce::String("excitation    frequency axis: ") + (ax == Axis::Erb ? "ERB-number" : ax == Axis::Bark ? "Bark" : "log Hz") + ", labels in Hz",
               int(exc.getX()) + 4, int(exc.getY()) - 18, 360, 12, juce::Justification::centredLeft);
    // loss scale (right)
    for (int db = 0; db <= int(kLossMax); db += 10) {
        const float y = yLoss(float(db));
        g.setColour(colours::grid); g.drawHorizontalLine(int(y), loss.getX(), loss.getRight());
        g.setColour(colours::gridText); g.drawText(uiStr(fmt::db(db, 0)), int(loss.getRight()) + 4, int(y) - 6, 40, 12, juce::Justification::centredLeft);
    }
    g.drawText("loudness loss of the target   bars: average (2 s)   line: recent peak", int(loss.getX()) + 4, int(loss.getY()) - 14, 420, 12, juce::Justification::centredLeft);
    if (!hasData || nch == 0) {
        g.setColour(colours::gridText); g.setFont(juce::FontOptions(13.0f));
        g.drawText("waiting for audio (play the session; the target comes from the side chain in Cut Masker mode)", exc, juce::Justification::centred);
        return;
    }
    // masker: filled
    juce::Path mp; mp.startNewSubPath(xFor(channelHz(proc, 0)), exc.getBottom());
    for (int i = 0; i < nch; ++i) mp.lineTo(xFor(channelHz(proc, i)), yFor(mDb[size_t(i)]));
    mp.lineTo(xFor(channelHz(proc, nch - 1)), exc.getBottom()); mp.closeSubPath();
    g.setGradientFill(juce::ColourGradient(kMasker.withAlpha(0.45f), 0, exc.getY(), kMasker.withAlpha(0.06f), 0, exc.getBottom(), false));
    g.fillPath(mp); g.setColour(kMasker.withAlpha(0.8f)); g.strokePath(mp, juce::PathStrokeType(1.0f));
    // session view: every other track as a thin line in its colour
    for (int k = 0; k < nOver; ++k) {
        juce::Path op;
        for (int i = 0; i < nch; ++i) { const float x = xFor(channelHz(proc, i)), y = yFor(over[size_t(k)][size_t(i)]); i == 0 ? op.startNewSubPath(x, y) : op.lineTo(x, y); }
        g.setColour(overCol[size_t(k)].withAlpha(0.7f)); g.strokePath(op, juce::PathStrokeType(1.0f));
    }
    // masked threshold of the target: dashed
    juce::Path tp;
    for (int i = 0; i < nch; ++i) { const float x = xFor(channelHz(proc, i)), y = yFor(thDb[size_t(i)]); i == 0 ? tp.startNewSubPath(x, y) : tp.lineTo(x, y); }
    juce::Path dashed; const float dashLen[] = { 5.0f, 4.0f };
    juce::PathStrokeType(1.3f).createDashedStroke(dashed, tp, dashLen, 2);
    g.setColour(kThr.withAlpha(0.75f)); g.fillPath(dashed);
    // target: highlighted line
    juce::Path tg;
    for (int i = 0; i < nch; ++i) { const float x = xFor(channelHz(proc, i)), y = yFor(tDb[size_t(i)]); i == 0 ? tg.startNewSubPath(x, y) : tg.lineTo(x, y); }
    strokeGlow(g, tg, kTarget, 2.0f);
    // masked parts of the target: masked now (margin < 0) and regularly (average loss >= 1.5 dB) - stable marks
    for (int i = 0; i < nch; ++i)
        if (mgDb[size_t(i)] < 0.0f && tDb[size_t(i)] > 0.0f && avgL[size_t(i)] >= 1.5f) {
            g.setColour(kMasked.withAlpha(0.85f));
            g.fillEllipse(xFor(channelHz(proc, i)) - 2.5f, yFor(tDb[size_t(i)]) - 2.5f, 5.0f, 5.0f);
        }
    // loss lane: average as bars, recent peak as a thin line
    juce::Path pk;
    for (int i = 0; i < nch; ++i) {
        const double fl = i > 0 ? std::sqrt(channelHz(proc, i - 1) * channelHz(proc, i)) : channelHz(proc, i) * 0.97;
        const double fh = i + 1 < nch ? std::sqrt(channelHz(proc, i + 1) * channelHz(proc, i)) : channelHz(proc, i) * 1.03;
        const float x0 = xFor(fl), x1 = xFor(fh);
        const float yp = yLoss(peakL[size_t(i)]);
        i == 0 ? pk.startNewSubPath(x0, yp) : pk.lineTo(x0, yp);
        pk.lineTo(x1, yp);
        if (avgL[size_t(i)] < 0.05f) continue;
        const float y = yLoss(avgL[size_t(i)]);
        g.setColour(lossColour(avgL[size_t(i)])); g.fillRect(juce::Rectangle<float>(x0 + 0.5f, y, std::max(1.0f, x1 - x0 - 1.0f), loss.getBottom() - y));
    }
    g.setColour(colours::curve.withAlpha(0.55f)); g.strokePath(pk, juce::PathStrokeType(1.0f));
    // legend
    auto lg = juce::Rectangle<float>(exc.getRight() - 470, exc.getY() + 4, 466, 16);
    g.setFont(juce::FontOptions(11.0f));
    auto item = [&](juce::Colour c, const juce::String& t, float w, bool dash) {
        auto r = lg.removeFromLeft(w);
        g.setColour(c); if (dash) for (int k = 0; k < 3; ++k) g.fillRect(r.getX() + k * 6.0f, r.getCentreY() - 0.75f, 4.0f, 1.5f); else g.fillRect(r.getX(), r.getCentreY() - 1.0f, 16.0f, 2.0f);
        g.setColour(colours::curve.withAlpha(0.85f)); g.drawText(t, r.withTrimmedLeft(20), juce::Justification::centredLeft);
    };
    item(kTarget, "target: " + targetName, 150, false); item(kMasker, "masker: " + maskerName, 150, false); item(kThr, "masked threshold", 120, true);
    g.setColour(kMasked); g.fillEllipse(lg.getX(), lg.getCentreY() - 2.5f, 5.0f, 5.0f);
    g.setColour(colours::curve.withAlpha(0.85f)); g.drawText("masked", lg.withTrimmedLeft(9), juce::Justification::centredLeft);
}

// ---- heatmap ---------------------------------------------------------------------------------------------------------
RevealHeatmap::RevealHeatmap(RevealProcessor& p) : proc(p) {}

void RevealHeatmap::resized() {
    auto r = getLocalBounds().toFloat().reduced(6);
    r.removeFromLeft(38); r.removeFromTop(16); r.removeFromBottom(14);
    bar = r.removeFromRight(44).withTrimmedLeft(12).withTrimmedRight(18);
    map = r;
}

void RevealHeatmap::addColumn(const maskcore::DisplayFrame& d) {
    if (++sub % decim) return;
    nch = d.nch;
    for (int i = 0; i < nch; ++i) img.setPixelAt(writeCol, nch - 1 - i, lossColour(d.lossDb[i], d.lossDb[i] < 0.3f ? 0.0f : 1.0f));
    writeCol = (writeCol + 1) % kCols;
}

void RevealHeatmap::paint(juce::Graphics& g) {
    drawGraphBackground(g, getLocalBounds().toFloat(), 8.0f);
    const Axis ax = Axis(juce::jlimit(0, 2, int(proc.uiState.getProperty("axis", 0))));
    g.setFont(juce::FontOptions(10.0f));
    g.setColour(colours::gridText);
    g.drawText("masking over time (loudness loss of the target)", int(map.getX()) + 2, int(map.getY()) - 15, 300, 12, juce::Justification::centredLeft);
    auto yFor = [&](double f) { return map.getBottom() - map.getHeight() * axisPos(ax, f); };
    // rows: each channel spans half-way to its neighbours on the current axis
    if (nch > 0) {
        const auto& b = proc.analysis.bank();
        g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        for (int i = 0; i < nch && i < b.channels(); ++i) {
            const double fl = i > 0 ? std::sqrt(b.fc(i - 1) * b.fc(i)) : b.fc(i) * 0.97;
            const double fh = i + 1 < nch ? std::sqrt(b.fc(i + 1) * b.fc(i)) : b.fc(i) * 1.03;
            const float y0 = yFor(fh), y1 = yFor(fl);
            if (y1 < map.getY() || y0 > map.getBottom()) continue;
            const int row = nch - 1 - i;
            // oldest column at the left: [writeCol, kCols) then [0, writeCol)
            const float wA = map.getWidth() * float(kCols - writeCol) / kCols;
            g.drawImage(img, int(map.getX()), int(y0), int(wA) + 1, std::max(1, int(y1 - y0) + 1), writeCol, row, kCols - writeCol, 1);
            if (writeCol > 0)
                g.drawImage(img, int(map.getX() + wA), int(y0), int(map.getWidth() - wA) + 1, std::max(1, int(y1 - y0) + 1), 0, row, writeCol, 1);
        }
    }
    float lastY = 1.0e9f;
    for (double f : kTicks) {
        const float y = yFor(f);
        g.setColour(colours::grid.withAlpha(0.6f)); g.drawHorizontalLine(int(y), map.getX(), map.getRight());
        if (lastY - y < 12.0f) continue;
        lastY = y;
        g.setColour(colours::gridText); g.drawText(tickLabel(f), int(map.getX()) - 36, int(y) - 6, 30, 12, juce::Justification::centredRight);
    }
    g.drawText("Hz", int(map.getX()) - 36, int(map.getY()) - 15, 30, 12, juce::Justification::centredRight);
    const int secs = int(seconds());
    for (int s = 0; s <= secs; s += secs / 3) {
        const float x = map.getRight() - map.getWidth() * float(s) / float(secs);
        g.drawText(s == 0 ? juce::String("now") : "-" + juce::String(s) + " s", int(x) - 20, int(map.getBottom()) + 1, 40, 12, juce::Justification::centred);
    }
    // colour scale
    for (int k = 0; k < int(bar.getHeight()); ++k) {
        g.setColour(lossColour(24.0f * (1.0f - float(k) / bar.getHeight())));
        g.fillRect(bar.getX(), bar.getY() + float(k), bar.getWidth(), 1.0f);
    }
    g.setColour(colours::gridText);
    for (int db : { 0, 6, 12, 18, 24 }) {
        const float y = bar.getBottom() - bar.getHeight() * float(db) / 24.0f;
        g.drawText(juce::String(fmt::db(db, 0)), int(bar.getRight()) + 2, int(y) - 6, 40, 12, juce::Justification::centredLeft);
    }
}
} // namespace reveal::ui

namespace reveal::ui {
using namespace peq::ui;
GainView::GainView(RevealProcessor& p) : proc(p) {}
void GainView::resized() {
    auto r = getLocalBounds().toFloat().reduced(6);
    r.removeFromLeft(40); r.removeFromRight(6); r.removeFromTop(16); r.removeFromBottom(14);
    plot = r;
}
void GainView::update() {
    for (int i = 0; i < proc.unmask.channels() && i < maskcore::kFrameChannels; ++i) g[size_t(i)] = proc.unmask.gainDb[size_t(i)].load(std::memory_order_relaxed);
    repaint();
}
void GainView::paint(juce::Graphics& gr) {
    drawGraphBackground(gr, getLocalBounds().toFloat(), 8.0f);
    const Axis ax = Axis(juce::jlimit(0, 2, int(proc.uiState.getProperty("axis", 0))));
    auto xFor = [&](double f) { return plot.getX() + plot.getWidth() * axisPos(ax, f); };
    auto yFor = [&](float db) { return plot.getY() + plot.getHeight() * (kMax - juce::jlimit(kMin, kMax, db)) / (kMax - kMin); };
    gr.setFont(juce::FontOptions(10.0f));
    for (int db = int(kMin); db <= int(kMax); db += 6) {
        const float y = yFor(float(db));
        gr.setColour(db == 0 ? colours::grid.brighter(0.4f) : colours::grid); gr.drawHorizontalLine(int(y), plot.getX(), plot.getRight());
        gr.setColour(colours::gridText); gr.drawText(juce::String(fmt::dbSigned(db, 0)), int(plot.getX()) - 42, int(y) - 6, 38, 12, juce::Justification::centredRight);
    }
    float lastX = -1000.0f;
    for (double f : kTicks) {
        const float x = xFor(f);
        gr.setColour(colours::grid.withAlpha(0.6f)); gr.drawVerticalLine(int(x), plot.getY(), plot.getBottom());
        if (x - lastX < 26.0f) continue;   // keep labels readable on narrow / compressed axes
        lastX = x;
        gr.setColour(colours::gridText); gr.drawText(tickLabel(f), int(x) - 16, int(plot.getBottom()) + 1, 32, 12, juce::Justification::centred);
    }
    gr.setColour(colours::gridText);
    gr.drawText("gain change of the processor (Hz)", int(plot.getX()) + 2, int(plot.getY()) - 15, 260, 12, juce::Justification::centredLeft);
    const int n = proc.unmask.channels();
    if (n <= 1) return;
    // frequency range limits
    const float lo = proc.apvts.getRawParameterValue(reveal::params::kFreqLo)->load(), hi = proc.apvts.getRawParameterValue(reveal::params::kFreqHi)->load();
    gr.setColour(juce::Colours::black.withAlpha(0.35f));
    gr.fillRect(juce::Rectangle<float>(plot.getX(), plot.getY(), std::max(0.0f, xFor(std::min(lo, hi)) - plot.getX()), plot.getHeight()));
    const float xh = xFor(std::max(lo, hi)); gr.fillRect(juce::Rectangle<float>(xh, plot.getY(), std::max(0.0f, plot.getRight() - xh), plot.getHeight()));
    juce::Path p; const float y0 = yFor(0.0f);
    p.startNewSubPath(xFor(proc.unmask.channelHz(0)), y0);
    for (int i = 0; i < n; ++i) p.lineTo(xFor(proc.unmask.channelHz(i)), yFor(g[size_t(i)]));
    p.lineTo(xFor(proc.unmask.channelHz(n - 1)), y0); p.closeSubPath();
    const juce::Colour c = int(proc.apvts.getRawParameterValue(reveal::params::kMode)->load()) == 1 ? juce::Colour(0xff8be37a) : juce::Colour(0xffff5a4f);
    gr.setColour(c.withAlpha(0.35f)); gr.fillPath(p);
    strokeGlow(gr, p, c, 1.2f);
}
} // namespace reveal::ui
