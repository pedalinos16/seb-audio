#include "AlignView.h"
#include "AlignFormat.h"
#include "gui/PeqLookAndFeel.h"
#include <cmath>

using namespace peq::ui;

namespace align::ui {

AlignView::AlignView(AlignProcessor& p) : proc(p) {
    source = [this] {
        ViewData v;
        const auto g = proc.session.guide();
        v.guidePeaks = g.peaks; v.guideName = g.name;
        v.guideFeatures = proc.session.guideFeatures(); v.guidePitch = proc.session.guidePitch();
        for (const auto& d : proc.session.dubs())
            if (d.id == proc.selectedDub()) {
                v.hasDub = true; v.dubPeaks = d.peaks; v.alignedPeaks = d.alignedPeaks; v.result = d.result; v.dubName = d.name;
                v.anchors = d.anchors; v.canEditAnchors = d.result != nullptr;
            }
        v.maxShiftMs = proc.currentParams().maxShiftMs;
        v.length = proc.length(); v.position = proc.position(); v.changeCount = proc.session.changeCount.load();
        v.emptyText = proc.transferMode() ? "Play the song - this track is recorded while the host plays"
                                          : "Drop a guide and one or more dubs here (WAV, AIFF, FLAC)";
        v.unrecorded = proc.unrecordedRanges(v.length);
        return v;
    };
    onSeek = [this](double t) { proc.seek(t); };
    onAnchorsChanged = [this](std::vector<Anchor> a) {
        if (proc.selectedDub() > 0) proc.session.setAnchors(proc.selectedDub(), std::move(a), proc.currentParams());
    };
    startTimerHz(30); setOpaque(false);
}

namespace {
void verticalCaption(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> lane) {
    juce::Graphics::ScopedSaveState ss(g);
    g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, lane.getX() + 7, lane.getCentreY()));
    g.setColour(colours::gridText); g.setFont(juce::FontOptions(9.5f));
    g.drawText(text, juce::Rectangle<float>(lane.getX() + 7 - 50, lane.getCentreY() - 6, 100, 12), juce::Justification::centred);
}
float clampLabel(float y, juce::Rectangle<float> a) { return juce::jlimit(a.getY() + 6, a.getBottom() - 6, y); }
}

// lanes: waveform | shift | (pitch, only when pitch alignment is on)
bool AlignView::pitchLane() const { return proc.apvts.getRawParameterValue(align::params::kPitchMode)->load() > 0.5f; }
juce::Rectangle<float> AlignView::waveArea() const {
    auto r = getLocalBounds().toFloat().withTrimmedLeft(float(kScaleW)).withTrimmedBottom(float(kRulerH));
    return r.removeFromTop(r.getHeight() * (pitchLane() ? 0.46f : 0.68f)).reduced(0, 2);
}
juce::Rectangle<float> AlignView::warpArea() const {
    auto r = getLocalBounds().toFloat().withTrimmedLeft(float(kScaleW)).withTrimmedBottom(float(kRulerH));
    const float h = r.getHeight();
    r.removeFromTop(h * (pitchLane() ? 0.46f : 0.68f));
    if (pitchLane()) r = r.removeFromTop(h * 0.20f);
    return r.reduced(0, 6);
}
juce::Rectangle<float> AlignView::pitchArea() const {
    auto r = getLocalBounds().toFloat().withTrimmedLeft(float(kScaleW)).withTrimmedBottom(float(kRulerH));
    r.removeFromTop(r.getHeight() * 0.66f);
    return r.reduced(0, 4);
}

void AlignView::drawPitchLane(juce::Graphics& g, juce::Rectangle<float> pa) {
    drawGraphBackground(g, pa.expanded(0, 2));
    verticalCaption(g, "PITCH", juce::Rectangle<float>(0, pa.getY(), 14, pa.getHeight()));
    const PitchTrack* gp = vd.guidePitch.get();
    const AlignResult* res = vd.result.get();
    // visible range from the guide pitch (and the dub) in view
    float lo = 1e9f, hi = -1e9f;
    auto scan = [&](const std::vector<float>& c, double hop) {
        const int a = std::max(0, int(viewStart / hop)), b = std::min(int(c.size()), int((viewStart + viewLen) / hop) + 1);
        for (int i = a; i < b; ++i) if (c[size_t(i)] != kUnvoiced) { lo = std::min(lo, c[size_t(i)]); hi = std::max(hi, c[size_t(i)]); }
    };
    if (gp) scan(gp->cents, gp->hopSec);
    if (res && !res->dubPitchMapped.empty()) scan(res->dubPitchMapped, res->map.hopSec);
    if (lo > hi) { lo = 5700; hi = 6900; }
    lo = std::floor((lo - 150) / 100) * 100; hi = std::ceil((hi + 150) / 100) * 100;
    if (hi - lo < 600) { const float c = 0.5f * (lo + hi); lo = c - 300; hi = c + 300; }
    auto yOf = [&](float c) { return pa.getBottom() - (c - lo) / (hi - lo) * pa.getHeight(); };
    const int step = (hi - lo) > 2400 ? 300 : (hi - lo) > 1200 ? 200 : 100;
    g.setFont(juce::FontOptions(10.0f));
    for (int c = int(lo); c <= int(hi); c += 100) {
        const float y = yOf(float(c));
        g.setColour(c % 1200 == 0 ? colours::grid.brighter(0.2f) : colours::grid); g.drawHorizontalLine(int(y), pa.getX(), pa.getRight());
        if ((c - int(lo)) % step == 0 && y > pa.getY() + 5 && y < pa.getBottom() - 5) {
            g.setColour(colours::gridText);
            g.drawText(juce::String(fmt::note(c / 100.0)), juce::Rectangle<float>(14, y - 6, float(kScaleW) - 20, 12), juce::Justification::centredRight);
        }
    }
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(pa.toNearestInt());
    auto contour = [&](const std::vector<float>& c, double hop, const std::vector<float>* add, juce::Colour col, float w) {
        juce::Path p; bool open = false;
        const int a = std::max(0, int(viewStart / hop) - 1), b = std::min(int(c.size()), int((viewStart + viewLen) / hop) + 2);
        for (int i = a; i < b; ++i) {
            if (c[size_t(i)] == kUnvoiced) { open = false; continue; }
            const float v = c[size_t(i)] + (add && size_t(i) < add->size() ? (*add)[size_t(i)] : 0.0f);
            const float x = timeToX(i * hop), y = yOf(v);
            if (!open) { p.startNewSubPath(x, y); open = true; } else p.lineTo(x, y);
        }
        g.setColour(col); g.strokePath(p, juce::PathStrokeType(w));
    };
    if (gp) contour(gp->cents, gp->hopSec, nullptr, colours::reference, 1.6f);
    if (res && !res->dubPitchMapped.empty()) {
        if (showAfter) {
            contour(res->dubPitchMapped, res->map.hopSec, nullptr, signature.withAlpha(0.3f), 1.0f);
            contour(res->dubPitchMapped, res->map.hopSec, &res->pitchCorr, signature, 1.6f);
        } else contour(res->dubPitchMapped, res->map.hopSec, nullptr, signature, 1.6f);
    } else if (!res || res->dubPitchMapped.empty()) {
        g.setColour(colours::gridText); g.drawText("press Process to see the dub's pitch", pa.reduced(8, 4), juce::Justification::topRight);
    }
}
double AlignView::xToTime(float x) const { const auto a = waveArea(); return viewStart + double((x - a.getX()) / a.getWidth()) * viewLen; }
float AlignView::timeToX(double t) const { const auto a = waveArea(); return a.getX() + float((t - viewStart) / viewLen) * a.getWidth(); }

void AlignView::zoomToFit() { viewStart = 0; viewLen = std::max(1.0, (source ? source() : ViewData{}).length); repaint(); }

void AlignView::timerCallback() {
    const ViewData v = source ? source() : ViewData{};
    const double len = v.length;
    if (len != lastLen) { lastLen = len; zoomToFit(); }
    const int ch = v.changeCount;
    const double pos = v.position;
    if (ch != lastChange || std::fabs(pos - lastPos) > 1e-4) { lastChange = ch; lastPos = pos; repaint(); }
}

float AlignView::offsetToY(double ms) const {
    const auto wr = warpArea();
    return wr.getCentreY() - float(juce::jlimit(-1.0, 1.0, ms / warpRange)) * (wr.getHeight() * 0.5f - 2);
}
double AlignView::yToOffset(float y) const {
    const auto wr = warpArea();
    return double((wr.getCentreY() - y) / (wr.getHeight() * 0.5f - 2)) * warpRange;
}
int AlignView::anchorAt(juce::Point<float> p) const {
    const auto& a = dragAnchor >= 0 ? editAnchors : vd.anchors;
    for (size_t i = 0; i < a.size(); ++i)
        if (p.getDistanceFrom({ timeToX(a[i].guideSec), offsetToY(a[i].offsetMs) }) < 8.0f) return int(i);
    return -1;
}
// Sync points in the SHIFT lane: double-click adds one (at the current shift) or removes the one under the mouse,
// dragging one up / down sets how far the dub is shifted there; releasing re-aligns.
void AlignView::mouseDoubleClick(const juce::MouseEvent& e) {
    if (!vd.canEditAnchors || !onAnchorsChanged || !warpArea().contains(e.position)) return;
    auto a = vd.anchors;
    if (const int i = anchorAt(e.position); i >= 0) a.erase(a.begin() + i);
    else {
        const double t = juce::jmax(0.0, xToTime(e.position.x));
        a.push_back({ t, vd.result ? vd.result->map.offsetMsAt(t) : 0.0 });
        std::sort(a.begin(), a.end(), [](const Anchor& x, const Anchor& y) { return x.guideSec < y.guideSec; });
    }
    onAnchorsChanged(a);
    dragging = true;   // no seek on the following mouse up
}
void AlignView::mouseDown(const juce::MouseEvent& e) {
    dragging = false; dragStartX = float(e.x); dragStartView = viewStart;
    dragAnchor = -1;
    if (vd.canEditAnchors && warpArea().contains(e.position)) {
        if (const int i = anchorAt(e.position); i >= 0) { dragAnchor = i; editAnchors = vd.anchors; }
    }
}
void AlignView::mouseUp(const juce::MouseEvent& e) {
    if (dragAnchor >= 0) {
        const bool moved = dragging;
        dragAnchor = -1; dragging = false;
        if (moved && onAnchorsChanged) onAnchorsChanged(editAnchors);
        repaint();
        return;
    }
    if (!dragging && waveArea().getUnion(warpArea()).getUnion(pitchLane() ? pitchArea() : warpArea()).contains(e.position) && onSeek) onSeek(juce::jmax(0.0, xToTime(e.position.x)));
    dragging = false;
}
void AlignView::mouseDrag(const juce::MouseEvent& e) {
    if (dragAnchor >= 0) {
        if (std::abs(e.getDistanceFromDragStartY()) < 2 && !dragging) return;
        dragging = true;
        editAnchors[size_t(dragAnchor)].offsetMs = juce::jlimit(-vd.maxShiftMs, vd.maxShiftMs, yToOffset(float(e.y)));
        repaint();
        return;
    }
    if (std::abs(e.getDistanceFromDragStartX()) < 4 && !dragging) return;
    dragging = true;
    const auto a = waveArea();
    viewStart = juce::jlimit(0.0, std::max(0.0, vd.length - viewLen), dragStartView - double(float(e.x) - dragStartX) / a.getWidth() * viewLen);
    repaint();
}
void AlignView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const double total = std::max(1.0, vd.length);
    if (e.mods.isShiftDown() || std::fabs(w.deltaX) > std::fabs(w.deltaY)) {
        const double d = -(std::fabs(w.deltaX) > 0 ? w.deltaX : w.deltaY) * viewLen * 0.5;
        viewStart = juce::jlimit(0.0, std::max(0.0, total - viewLen), viewStart + d);
    } else {
        const double t = xToTime(float(e.x));
        const double nl = juce::jlimit(0.2, total, viewLen * std::pow(0.8, w.deltaY * 4.0));
        viewStart = juce::jlimit(0.0, std::max(0.0, total - nl), t - (t - viewStart) * nl / viewLen);
        viewLen = nl;
    }
    repaint();
}

void AlignView::drawWave(juce::Graphics& g, juce::Rectangle<float> a, const Peaks& pk, juce::Colour fill, juce::Colour line) {
    const float mid = a.getCentreY(), half = a.getHeight() * 0.5f;
    juce::Path p;
    const int W = int(a.getWidth());
    std::vector<float> hi(size_t(W), 0.0f), lo(size_t(W), 0.0f);
    for (int x = 0; x < W; ++x) {
        const double t0 = viewStart + viewLen * x / W, t1 = viewStart + viewLen * (x + 1) / W;
        long b0 = long(t0 * pk.rate / pk.blockSize), b1 = long(t1 * pk.rate / pk.blockSize);
        b0 = std::max(0L, b0); b1 = std::min(long(pk.hi.size()) - 1, std::max(b0, b1));
        float h = 0, l = 0;
        for (long b = b0; b <= b1 && b < long(pk.hi.size()); ++b) { h = std::max(h, pk.hi[size_t(b)]); l = std::min(l, pk.lo[size_t(b)]); }
        hi[size_t(x)] = h; lo[size_t(x)] = l;
    }
    p.startNewSubPath(a.getX(), mid);
    for (int x = 0; x < W; ++x) p.lineTo(a.getX() + float(x), mid - juce::jlimit(0.0f, 1.0f, hi[size_t(x)]) * half);
    for (int x = W - 1; x >= 0; --x) p.lineTo(a.getX() + float(x), mid - juce::jlimit(-1.0f, 0.0f, lo[size_t(x)]) * half);
    p.closeSubPath();
    g.setColour(fill); g.fillPath(p);
    g.setColour(line); g.strokePath(p, juce::PathStrokeType(0.8f));
}

void AlignView::paint(juce::Graphics& g) {
    const auto wa = waveArea(), wr = warpArea();
    drawGraphBackground(g, wa.expanded(0, 2));
    drawGraphBackground(g, wr.expanded(0, 4));
    g.setFont(juce::FontOptions(10.0f));
    vd = source ? source() : ViewData{};

    // ---- amplitude scale (dB) ----
    const float mid = wa.getCentreY(), half = wa.getHeight() * 0.5f;
    for (auto [lin, label] : { std::pair { 1.0f, "0 dB" }, std::pair { 0.5f, "-6 dB" }, std::pair { 0.25f, "-12 dB" }, std::pair { 0.0f, "-inf" } }) {
        for (int s : { -1, 1 }) {
            if (lin == 0.0f && s < 0) continue;
            const float y = mid - s * lin * half;
            g.setColour(colours::grid); g.drawHorizontalLine(int(y), wa.getX(), wa.getRight());
            g.setColour(colours::gridText);
            g.drawText(label, juce::Rectangle<float>(14, clampLabel(y, wa) - 6, float(kScaleW) - 20, 12), juce::Justification::centredRight);
        }
    }
    verticalCaption(g, "LEVEL", juce::Rectangle<float>(0, wa.getY(), 14, wa.getHeight()));

    // ---- waveforms: guide behind, dub (before / after) on top ----
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(wa.toNearestInt());
        if (vd.guidePeaks) drawWave(g, wa, *vd.guidePeaks, colours::reference.withAlpha(0.30f), colours::reference.withAlpha(0.75f));
        if (vd.hasDub) {
            const bool after = showAfter && vd.alignedPeaks && proc.apvts.getRawParameterValue(align::params::kBypass)->load() < 0.5f;
            const auto* pk = after ? vd.alignedPeaks.get() : vd.dubPeaks.get();
            if (pk) drawWave(g, wa, *pk, signature.withAlpha(0.28f), signature.withAlpha(0.9f));
        }
        // Transfer: passages not played yet (hatched)
        if (vd.guidePeaks || vd.hasDub)
            for (auto [t0, t1] : vd.unrecorded) {
                const float x0 = std::max(wa.getX(), timeToX(t0)), x1 = std::min(wa.getRight(), timeToX(t1));
                if (x1 - x0 < 1.0f) continue;
                const juce::Rectangle<float> r(x0, wa.getY(), x1 - x0, wa.getHeight());
                g.setColour(colours::grid.withAlpha(0.35f)); g.fillRect(r);
                {
                    juce::Graphics::ScopedSaveState s2(g); g.reduceClipRegion(r.toNearestInt());
                    g.setColour(colours::gridText.withAlpha(0.25f));
                    for (float x = x0 - wa.getHeight(); x < x1; x += 10.0f) g.drawLine(x, wa.getBottom(), x + wa.getHeight(), wa.getY(), 1.0f);
                }
                if (x1 - x0 > 90) { g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.5f));
                                    g.drawText("not played yet", r.withTrimmedTop(r.getHeight() - 22), juce::Justification::centred); }
            }
        if (!vd.guidePeaks && !vd.hasDub) {
            g.setColour(colours::gridText); g.setFont(juce::FontOptions(14.0f));
            g.drawFittedText(vd.emptyText, wa.reduced(20).toNearestInt(), juce::Justification::centred, 3);
        }
    }
    // legend
    {
        g.setFont(juce::FontOptions(10.5f));
        auto lg = wa.reduced(8, 6).removeFromTop(14);
        g.setColour(colours::reference); g.fillRoundedRectangle(lg.removeFromLeft(10).withSizeKeepingCentre(10, 4), 2);
        lg.removeFromLeft(4); g.drawText("Guide" + (vd.guideName.isEmpty() ? juce::String() : ": " + vd.guideName), lg.removeFromLeft(220), juce::Justification::centredLeft);
        if (vd.hasDub) {
            const bool after = showAfter && vd.alignedPeaks;
            g.setColour(signature); g.fillRoundedRectangle(lg.removeFromLeft(10).withSizeKeepingCentre(10, 4), 2);
            lg.removeFromLeft(4); g.drawText((after ? "Aligned: " : "Dub: ") + vd.dubName, lg.removeFromLeft(260), juce::Justification::centredLeft);
        }
    }

    // ---- warp lane: shift of the dub (ms) ----
    double range = 50;
    const AlignResult* res = vd.result.get();
    if (res) {
        double mx = 0;
        for (size_t i = 0; i < res->map.dubFrame.size(); ++i) mx = std::max(mx, std::fabs(res->map.dubFrame[i] - double(i)) * res->map.hopSec * 1000.0);
        for (float v : res->playedMs) if (!std::isnan(v)) mx = std::max(mx, double(std::fabs(v)));
        for (const auto& a : vd.anchors) mx = std::max(mx, std::fabs(a.offsetMs));
        if (dragAnchor >= 0) for (const auto& a : editAnchors) mx = std::max(mx, std::fabs(a.offsetMs));
        range = mx <= 25 ? 25 : mx <= 50 ? 50 : mx <= 100 ? 100 : mx <= 250 ? 250 : mx <= 500 ? 500 : 1000;
    }
    if (dragAnchor < 0) warpRange = range; else range = warpRange;   // keep the scale while dragging
    const float wmid = wr.getCentreY(), wh = wr.getHeight() * 0.5f - 2;
    for (double v : { range, range / 2, 0.0, -range / 2, -range }) {
        const float y = wmid - float(v / range) * wh;
        g.setColour(v == 0 ? colours::grid.brighter(0.25f) : colours::grid); g.drawHorizontalLine(int(y), wr.getX(), wr.getRight());
        g.setColour(colours::gridText);
        g.drawText(juce::String(fmt::signedMs(v)), juce::Rectangle<float>(14, clampLabel(y, wr) - 6, float(kScaleW) - 20, 12), juce::Justification::centredRight);
    }
    verticalCaption(g, "SHIFT", juce::Rectangle<float>(0, wr.getY(), 14, wr.getHeight()));
    if (res) {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(wr.toNearestInt());
        // guide voice activity (where alignment happens) as faint bands
        if (auto f = vd.guideFeatures) {
            g.setColour(colours::reference.withAlpha(0.07f));
            for (int i = 0; i < f->n;) {
                if (!f->vadMask[size_t(i)]) { ++i; continue; }
                int j = i; while (j < f->n && f->vadMask[size_t(j)]) ++j;
                const float x0 = timeToX(i * f->hopSec()), x1 = timeToX(j * f->hopSec());
                g.fillRect(juce::Rectangle<float>(x0, wr.getY(), x1 - x0, wr.getHeight()));
                i = j;
            }
        }
        juce::Path p; bool started = false;
        const int W = int(wr.getWidth());
        for (int x = 0; x <= W; x += 1) {
            const double t = viewStart + viewLen * x / W;
            const double off = res->map.offsetMsAt(t);
            const float y = wmid - float(juce::jlimit(-1.0, 1.0, off / range)) * wh;
            if (!started) { p.startNewSubPath(wr.getX() + float(x), y); started = true; } else p.lineTo(wr.getX() + float(x), y);
        }
        if (res->playedMs.empty() || res->playedHopSec <= 0) strokeGlow(g, p, signature, 1.6f);
        else {
            // computed target: dashed; what is actually played: solid steps (flat = untouched original, a step = a splice)
            juce::Path dashed; const float dl[] = { 5.0f, 4.0f };
            juce::PathStrokeType(1.2f).createDashedStroke(dashed, p, dl, 2);
            g.setColour(signature.withAlpha(0.75f)); g.fillPath(dashed);
            juce::Path q; bool open = false;
            const double ph = res->playedHopSec;
            const long i0 = std::max(0L, long(viewStart / ph) - 2), i1 = std::min(long(res->playedMs.size()), long((viewStart + viewLen) / ph) + 2);
            for (long i = i0; i < i1; ++i) {
                const float v = res->playedMs[size_t(i)];
                if (std::isnan(v)) { open = false; continue; }
                const float x0 = timeToX(double(i + 1) * ph - 0.5 * ph), x1 = timeToX(double(i + 1) * ph + 0.5 * ph);
                const float y = wmid - float(juce::jlimit(-1.0, 1.0, double(v) / range)) * wh;
                if (!open) { q.startNewSubPath(x0, y); open = true; } else q.lineTo(x0, y);
                q.lineTo(x1, y);
            }
            strokeGlow(g, q, playedColour, 1.6f);
            // legend
            auto lg = wr.reduced(8, 3).removeFromBottom(13).removeFromLeft(260);
            g.setFont(juce::FontOptions(10.0f));
            g.setColour(playedColour); g.fillRect(lg.removeFromLeft(14).withSizeKeepingCentre(14, 2)); lg.removeFromLeft(4);
            g.setColour(colours::gridText); g.drawText("played", lg.removeFromLeft(44), juce::Justification::centredLeft);
            for (int k = 0; k < 3; ++k) { g.setColour(signature); g.fillRect(lg.removeFromLeft(4).withSizeKeepingCentre(4, 2)); lg.removeFromLeft(2); }
            lg.removeFromLeft(4);
            g.setColour(colours::gridText); g.drawText("computed target", lg, juce::Justification::centredLeft);
        }
        // sync points
        for (const auto& a : (dragAnchor >= 0 ? editAnchors : vd.anchors)) {
            const juce::Point<float> c { timeToX(a.guideSec), offsetToY(a.offsetMs) };
            g.setColour(colours::curve); g.fillEllipse(juce::Rectangle<float>(9, 9).withCentre(c));
            g.setColour(signature); g.drawEllipse(juce::Rectangle<float>(9, 9).withCentre(c), 2.0f);
        }
        g.setColour(colours::gridText.withAlpha(0.8f)); g.setFont(juce::FontOptions(10.0f));
        g.drawText(vd.canEditAnchors ? "double-click: add / remove sync point, drag a point up / down  -  + = dub was late"
                                     : "+ = dub material taken later (dub was late)", wr.reduced(8, 3), juce::Justification::topRight);
    }

    if (pitchLane()) drawPitchLane(g, pitchArea());

    // ---- time ruler ----
    const auto rl = juce::Rectangle<float>(wa.getX(), float(getHeight() - kRulerH), wa.getWidth(), float(kRulerH));
    double step = 0.1; for (double s : { 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 20.0, 30.0, 60.0 }) { step = s; if (viewLen / s <= 12) break; }
    g.setColour(colours::gridText); g.setFont(juce::FontOptions(10.0f));
    for (double t = std::ceil(viewStart / step) * step; t <= viewStart + viewLen + 1e-9; t += step) {
        const float x = timeToX(t);
        g.setColour(colours::grid); g.drawVerticalLine(int(x), wa.getY(), wa.getBottom()); g.drawVerticalLine(int(x), wr.getY(), wr.getBottom());
        if (pitchLane()) g.drawVerticalLine(int(x), pitchArea().getY(), pitchArea().getBottom());
        g.setColour(colours::gridText);
        const float lx = juce::jlimit(rl.getX(), rl.getRight() - 60.0f, x - 30);
        g.drawText(juce::String(fmt::seconds(t, step)), juce::Rectangle<float>(lx, rl.getY() + 3, 60, 14),
                   lx > x - 30 ? juce::Justification::centredLeft : lx < x - 30 ? juce::Justification::centredRight : juce::Justification::centred);
    }
    g.drawText("TIME", juce::Rectangle<float>(14, rl.getY() + 3, float(kScaleW) - 20, 14), juce::Justification::centredRight);

    // ---- playhead ----
    const float px = timeToX(vd.position);
    if (px >= wa.getX() && px <= wa.getRight()) {
        g.setColour(colours::curve.withAlpha(0.85f));
        g.drawLine(px, wa.getY(), px, pitchLane() ? pitchArea().getBottom() : wr.getBottom(), 1.2f);
    }
}
}
