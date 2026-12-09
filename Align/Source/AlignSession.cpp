#include "AlignSession.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>

namespace align {

std::shared_ptr<const Peaks> Peaks::make(const Audio& a, int blockSize) {
    auto p = std::make_shared<Peaks>();
    p->rate = a.rate; p->blockSize = blockSize; p->frames = a.frames();
    const size_t nb = (a.frames() + size_t(blockSize) - 1) / size_t(blockSize);
    p->lo.assign(nb, 0.0f); p->hi.assign(nb, 0.0f);
    for (const auto& c : a.ch)
        for (size_t i = 0; i < c.size(); ++i) {
            const size_t b = i / size_t(blockSize);
            p->lo[b] = std::min(p->lo[b], c[i]); p->hi[b] = std::max(p->hi[b], c[i]);
        }
    return p;
}

namespace {
// any format JUCE reads (WAV, AIFF, FLAC, ...) -> Audio
std::shared_ptr<Audio> loadAudio(const juce::File& f, juce::String& err) {
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(f));
    if (!r) { err = "cannot read " + f.getFileName(); return {}; }
    if (r->lengthInSamples <= 0 || r->lengthInSamples > (int64_t(1) << 31)) { err = f.getFileName() + ": empty or too long"; return {}; }
    auto a = std::make_shared<Audio>();
    a->rate = r->sampleRate;
    const int nch = int(std::min<unsigned>(r->numChannels, 2)), n = int(r->lengthInSamples);
    juce::AudioBuffer<float> buf(nch, n);
    r->read(&buf, 0, n, 0, true, nch > 1);
    for (int c = 0; c < nch; ++c) a->ch.emplace_back(buf.getReadPointer(c), buf.getReadPointer(c) + n);
    return a;
}
} // namespace

AlignSession::AlignSession() : juce::Thread("Align worker") { startThread(juce::Thread::Priority::low); }
AlignSession::~AlignSession() {
    cancel();
    signalThreadShouldExit(); wake.signal();
    stopThread(10000);
    cancelPendingUpdate();
}

void AlignSession::changed() { ++changeCount; triggerAsyncUpdate(); }
void AlignSession::handleAsyncUpdate() { if (onChange) onChange(); }

DubItem* AlignSession::find(int id) {
    for (auto& d : items) if (d.id == id) return &d;
    return nullptr;
}

juce::String AlignSession::setGuide(const juce::File& f, bool analyse, const juce::String& name) {
    juce::String err;
    auto a = loadAudio(f, err);
    if (!a) return err;
    return setGuideAudio(f.getFullPathName(), name.isNotEmpty() ? name : f.getFileNameWithoutExtension(), a, analyse);
}

juce::String AlignSession::setGuideAudio(const juce::String& path, const juce::String& name, std::shared_ptr<Audio> a, bool analyse) {
    if (!a || a->ch.empty() || a->frames() == 0) return "empty guide";
    cancel();
    {
        std::lock_guard<std::mutex> l(m);
        g = GuideInfo{}; g.path = path; g.name = name; g.audio = a; g.peaks = Peaks::make(*a);
        aligner.reset(); guideJob = analyse;
        for (auto& d : items) {
            if (d.audio && std::fabs(d.audio->rate - a->rate) > 1e-6) d.atGuideRate = std::make_shared<Audio>(resample(*d.audio, a->rate));
            else d.atGuideRate = d.audio;
            if (d.atGuideRate) d.peaks = Peaks::make(*d.atGuideRate);
            if (d.state == DubItem::State::Done || d.state == DubItem::State::Running) d.state = DubItem::State::Stale;
        }
    }
    wake.signal(); changed();
    return {};
}

juce::String AlignSession::addDub(const juce::File& f, const juce::String& name) {
    juce::String err;
    auto a = loadAudio(f, err);
    if (!a) return err;
    return addDubAudio(f.getFullPathName(), name.isNotEmpty() ? name : f.getFileNameWithoutExtension(), a);
}

juce::String AlignSession::addDubAudio(const juce::String& path, const juce::String& name, std::shared_ptr<Audio> a) {
    if (!a || a->ch.empty() || a->frames() == 0) return "empty dub";
    DubItem d; d.path = path; d.name = name; d.audio = a;
    {
        std::lock_guard<std::mutex> l(m);
        d.id = nextId++;
        const double gr = g.audio ? g.audio->rate : a->rate;
        d.atGuideRate = std::fabs(gr - a->rate) > 1e-6 ? std::make_shared<Audio>(resample(*a, gr)) : std::shared_ptr<const Audio>(a);
        d.peaks = Peaks::make(*d.atGuideRate);
        items.push_back(std::move(d));
    }
    changed();
    return {};
}

void AlignSession::removeDub(int id) {
    {
        std::lock_guard<std::mutex> l(m);
        if (runningId.load() == id) cancelFlag = true;
        queue.erase(std::remove_if(queue.begin(), queue.end(), [id](auto& q) { return q.first == id; }), queue.end());
        items.erase(std::remove_if(items.begin(), items.end(), [id](auto& d) { return d.id == id; }), items.end());
    }
    changed();
}

void AlignSession::clear() {
    cancel();
    { std::lock_guard<std::mutex> l(m); items.clear(); g = GuideInfo{}; aligner.reset(); guideJob = false; }
    changed();
}

void AlignSession::process(const AlignParams& p, bool onlyChanged) {
    {
        std::lock_guard<std::mutex> l(m);
        for (auto& d : items) {
            auto pd = p; pd.anchors = d.anchors;
            const bool same = d.state == DubItem::State::Done && d.used.sameResult(pd);
            if (onlyChanged && same) continue;
            const bool queued = std::any_of(queue.begin(), queue.end(), [&](auto& q) { return q.first == d.id; });
            if (queued) { for (auto& q : queue) if (q.first == d.id) q.second = pd; continue; }
            if (runningId.load() == d.id) continue;
            queue.push_back({ d.id, pd });
            d.state = DubItem::State::Waiting; d.progress = 0; d.error.clear();
        }
    }
    wake.signal(); changed();
}

void AlignSession::processOne(int id, const AlignParams& p) {
    {
        std::lock_guard<std::mutex> l(m);
        auto* d = find(id); if (!d) return;
        auto pd = p; pd.anchors = d->anchors;
        queue.erase(std::remove_if(queue.begin(), queue.end(), [id](auto& q) { return q.first == id; }), queue.end());
        queue.push_back({ id, pd }); d->state = DubItem::State::Waiting; d->progress = 0;
    }
    wake.signal(); changed();
}

void AlignSession::realignRange(int id, const juce::String& path, std::shared_ptr<const Audio> audio, double fromSec, double toSec,
                                const AlignParams& p, const juce::String& guidePath, std::shared_ptr<const Audio> newGuide) {
    {
        std::lock_guard<std::mutex> l(m);
        auto* d = find(id); if (!d || !audio) return;
        RangeJob j; j.id = id; j.p = p; j.p.anchors = d->anchors; j.audio = std::move(audio); j.path = path; j.from = fromSec; j.to = toSec;
        j.guide = std::move(newGuide); j.guidePath = guidePath;
        queue.erase(std::remove_if(queue.begin(), queue.end(), [id](auto& q) { return q.first == id; }), queue.end());
        rangeQueue.erase(std::remove_if(rangeQueue.begin(), rangeQueue.end(), [id](auto& q) { return q.id == id; }), rangeQueue.end());
        rangeQueue.push_back(std::move(j));
        d->state = DubItem::State::Waiting; d->progress = 0;
    }
    wake.signal(); changed();
}

bool AlignSession::runRangeJob() {
    RangeJob j; std::shared_ptr<const AlignResult> old; std::shared_ptr<const Audio> ga; std::shared_ptr<Aligner> full;
    {
        std::lock_guard<std::mutex> l(m);
        if (rangeQueue.empty() || !g.audio) return false;
        j = std::move(rangeQueue.front()); rangeQueue.pop_front();
        auto* d = find(j.id); if (!d) return true;
        old = d->result; ga = j.guide ? j.guide : g.audio; full = j.guide ? nullptr : aligner;
        d->state = DubItem::State::Running; d->progress = 0;
        runningId = j.id; cancelFlag = false;
    }
    changed();
    const auto prog = [this, id = j.id](double x) {
        { std::lock_guard<std::mutex> l(m); if (auto* d = find(id)) d->progress = float(x); }
        return !cancelFlag.load() && !threadShouldExit();
    };
    try {
        const double rate = ga->rate, total = double(ga->frames()) / rate;
        const double margin = 3.0 + j.p.maxShiftMs / 1000.0;
        std::shared_ptr<AlignResult> res;
        bool wholeGuide = false;   // aligned against the whole (new) guide: its analysis can be kept
        const bool fits = old && old->aligned.frames() == ga->frames() && std::fabs(j.audio->rate - rate) < 1e-6 && !old->map.dubFrame.empty();
        if (!fits || (j.to - j.from) + 2 * margin > 0.6 * total) {
            if (!full) {   // the guide changed as well: analyse it here
                auto al = std::make_shared<Aligner>();
                al->setGuide(*ga, [&](double x) { return prog(0.4 * x); });
                full = al; wholeGuide = true;
                res = std::make_shared<AlignResult>(full->align(*j.audio, j.p, [&](double x) { return prog(0.4 + 0.6 * x); }));
            } else res = std::make_shared<AlignResult>(full->align(*j.audio, j.p, prog));
        } else {
            const double hop = old->map.hopSec;
            const int64_t hopS = std::max<int64_t>(1, std::llround(hop * rate));
            const int64_t f0 = std::max<int64_t>(0, int64_t(std::floor((j.from - margin) * rate)) / hopS * hopS);
            const int64_t f1 = std::min<int64_t>(int64_t(ga->frames()), int64_t(std::ceil((j.to + margin) * rate)));
            auto slice = [&](const Audio& a) {
                Audio o; o.rate = rate;
                for (const auto& c : a.ch) {
                    std::vector<float> v(size_t(f1 - f0), 0.0f);
                    for (int64_t i = f0; i < f1 && i < int64_t(c.size()); ++i) v[size_t(i - f0)] = c[size_t(i)];
                    o.ch.push_back(std::move(v));
                }
                return o;
            };
            Aligner seg;
            seg.setGuide(slice(*ga), [&](double x) { return prog(0.3 * x); });
            auto sp = j.p; sp.anchors.clear();
            const double s0 = double(f0) / rate, s1 = double(f1) / rate;
            for (const auto& a : j.p.anchors) if (a.guideSec > s0 && a.guideSec < s1) sp.anchors.push_back({ a.guideSec - s0, a.offsetMs });
            const auto r = seg.align(slice(*j.audio), sp, [&](double x) { return prog(0.3 + 0.7 * x); });
            // weight of the new passage: 0 outside, ramps inside the margins (away from the passage's forced end points)
            const double m3 = margin / 3.0;
            const double a0 = f0 == 0 ? s0 : s0 + m3, a1 = f0 == 0 ? s0 : s0 + 2 * m3;
            const double b1 = f1 == int64_t(ga->frames()) ? s1 : s1 - m3, b0 = f1 == int64_t(ga->frames()) ? s1 : s1 - 2 * m3;
            auto w = [&](double t) {
                if (t < a0 || t >= b1) return 0.0;
                if (t < a1) return (t - a0) / (a1 - a0);
                if (t >= b0) return (b1 - t) / (b1 - b0);
                return 1.0;
            };
            res = std::make_shared<AlignResult>(*old);
            for (size_t c = 0; c < res->aligned.ch.size(); ++c) {
                auto& o = res->aligned.ch[c];
                const auto& nw = r.aligned.ch[std::min(c, r.aligned.ch.size() - 1)];
                for (int64_t i = f0; i < f1; ++i) {
                    const double x = w(double(i) / rate);
                    if (x > 0 && size_t(i - f0) < nw.size()) o[size_t(i)] = float((1 - x) * o[size_t(i)] + x * nw[size_t(i - f0)]);
                }
            }
            const int64_t k0 = f0 / hopS;
            auto spliceVec = [&](std::vector<float>& o, const std::vector<float>& nw, bool hard) {
                if (o.empty() || nw.empty()) return;
                for (size_t kk = 0; kk < nw.size() && size_t(k0) + kk < o.size(); ++kk) {
                    const double x = w(double(k0 + int64_t(kk)) * hop);
                    if (hard) { if (x >= 0.5) o[size_t(k0) + kk] = nw[kk]; }
                    else o[size_t(k0) + kk] = float((1 - x) * o[size_t(k0) + kk] + x * nw[kk]);
                }
            };
            for (size_t kk = 0; kk < r.map.dubFrame.size() && size_t(k0) + kk < res->map.dubFrame.size(); ++kk) {
                const double x = w(double(k0 + int64_t(kk)) * hop);
                auto& o = res->map.dubFrame[size_t(k0) + kk];
                o = (1 - x) * o + x * (r.map.dubFrame[kk] + double(k0));
            }
            spliceVec(res->pitchCorr, r.pitchCorr, false);
            spliceVec(res->levelGain, r.levelGain, false);
            spliceVec(res->dubPitchMapped, r.dubPitchMapped, true);
            if (!res->playedMs.empty() && !r.playedMs.empty() && r.playedHopSec > 0) {   // played offset: by time
                const double ph = r.playedHopSec;
                for (size_t kk = 0; kk < r.playedMs.size(); ++kk) {
                    const double t = s0 + double(kk + 1) * ph;
                    const long gi = long(std::lround(t / res->playedHopSec)) - 1;
                    if (gi >= 0 && size_t(gi) < res->playedMs.size() && w(t) >= 0.5) res->playedMs[size_t(gi)] = r.playedMs[kk];
                }
            }
        }
        auto peaks = Peaks::make(res->aligned);
        auto dpeaks = Peaks::make(*j.audio);
        std::shared_ptr<const Peaks> gpeaks; if (j.guide) gpeaks = Peaks::make(*j.guide);
        std::lock_guard<std::mutex> l(m);
        if (j.guide) {   // the new guide recording; its analysis (display, later full alignments) follows in the background
            g.audio = j.guide; g.path = j.guidePath; g.peaks = gpeaks;
            if (wholeGuide) { aligner = full; g.analysed = true; g.progress = 1; guideJob = false; }
            else { aligner.reset(); g.analysed = false; g.progress = 0; guideJob = true; }
        }
        if (auto* d = find(j.id)) {
            d->audio = j.audio; d->atGuideRate = j.audio; d->peaks = dpeaks;
            d->path = j.path;
            d->result = res; d->alignedPeaks = peaks; d->used = j.p; d->state = DubItem::State::Done; d->progress = 1;
        }
    } catch (const Cancelled&) {
        std::lock_guard<std::mutex> l(m); if (auto* d = find(j.id)) d->state = DubItem::State::Cancelled;
    } catch (const std::exception& e) {
        std::lock_guard<std::mutex> l(m); if (auto* d = find(j.id)) { d->state = DubItem::State::Failed; d->error = e.what(); }
    }
    runningId = 0; cancelFlag = false;
    changed();
    wake.signal();
    return true;
}

void AlignSession::setAnchors(int id, std::vector<Anchor> a, const AlignParams& p) {
    { std::lock_guard<std::mutex> l(m); auto* d = find(id); if (!d) return; d->anchors = std::move(a); }
    processOne(id, p);
}

void AlignSession::setAnchorsNoProcess(int id, std::vector<Anchor> a) {
    { std::lock_guard<std::mutex> l(m); if (auto* d = find(id)) d->anchors = std::move(a); }
    changed();
}

void AlignSession::cancel() {
    {
        std::lock_guard<std::mutex> l(m);
        for (auto& q : queue) if (auto* d = find(q.first)) d->state = DubItem::State::Cancelled;
        queue.clear();
        for (auto& q : rangeQueue) if (auto* d = find(q.id)) d->state = DubItem::State::Cancelled;
        rangeQueue.clear();
        if (runningId.load() != 0 || guideJob) cancelFlag = true;
    }
    changed();
}

void AlignSession::markStale(const AlignParams& p) {
    bool any = false;
    {
        std::lock_guard<std::mutex> l(m);
        for (auto& d : items) {
            auto pd = p; pd.anchors = d.anchors;
            if (d.state == DubItem::State::Done && !d.used.sameResult(pd)) { d.state = DubItem::State::Stale; any = true; }
            else if (d.state == DubItem::State::Stale && d.result && d.used.sameResult(pd) && g.analysed) { d.state = DubItem::State::Done; any = true; }
        }
    }
    if (any) changed();
}

bool AlignSession::isBusy() const {
    std::lock_guard<std::mutex> l(m);
    return guideJob || !queue.empty() || !rangeQueue.empty() || runningId.load() != 0;
}

bool AlignSession::waitUntilIdle(int timeoutMs) {
    const auto end = juce::Time::getMillisecondCounter() + juce::uint32(timeoutMs);
    while (isBusy()) {
        if (juce::Time::getMillisecondCounter() > end) return false;
#if JUCE_MODAL_LOOPS_PERMITTED
        if (juce::MessageManager::getInstanceWithoutCreating() && juce::MessageManager::getInstance()->isThisTheMessageThread())
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        else
#endif
            juce::Thread::sleep(10);
    }
    return true;
}

AlignSession::GuideInfo AlignSession::guide() const { std::lock_guard<std::mutex> l(m); return g; }
std::vector<DubItem> AlignSession::dubs() const { std::lock_guard<std::mutex> l(m); return items; }
int AlignSession::numDubs() const { std::lock_guard<std::mutex> l(m); return int(items.size()); }
std::shared_ptr<const Features> AlignSession::guideFeatures() const {
    std::lock_guard<std::mutex> l(m);
    if (!aligner) return {};
    return std::shared_ptr<const Features>(aligner, &aligner->guideFeatures());
}

std::shared_ptr<const PitchTrack> AlignSession::guidePitch() const {
    std::lock_guard<std::mutex> l(m);
    if (!aligner) return {};
    return std::shared_ptr<const PitchTrack>(aligner, &aligner->guidePitch());
}

int AlignSession::exportAligned(const juce::File& dir, int bits, juce::String& err, int onlyId) const {
    const auto list = dubs();
    if (!dir.isDirectory() && !dir.createDirectory()) { err = "cannot create " + dir.getFullPathName(); return 0; }
    int n = 0;
    for (const auto& d : list) {
        if ((onlyId >= 0 && d.id != onlyId) || d.state != DubItem::State::Done || !d.result) continue;
        const auto f = dir.getChildFile(d.name + "_aligned.wav");
        try { writeWav(f.getFullPathName().toStdString(), d.result->aligned, bits); ++n; }
        catch (const std::exception& e) { err = e.what(); }
    }
    return n;
}

void AlignSession::run() {
    while (!threadShouldExit()) {
        wake.wait(100);
        if (threadShouldExit()) break;
        // 1. guide analysis
        std::shared_ptr<const Audio> ga;
        { std::lock_guard<std::mutex> l(m); if (guideJob) { ga = g.audio; cancelFlag = false; } }
        if (ga) {
            auto al = std::make_shared<Aligner>();
            try {
                al->setGuide(*ga, [this](double x) {
                    { std::lock_guard<std::mutex> l(m); g.progress = float(x); }
                    return !cancelFlag.load() && !threadShouldExit();
                });
                std::lock_guard<std::mutex> l(m);
                if (g.audio == ga) { aligner = al; g.analysed = true; g.progress = 1; guideJob = false; }
            } catch (const Cancelled&) {
                std::lock_guard<std::mutex> l(m); if (g.audio == ga) guideJob = false;
            } catch (const std::exception& e) {
                std::lock_guard<std::mutex> l(m); g.error = e.what(); guideJob = false;
            }
            cancelFlag = false;
            changed();
            continue;
        }
        // 2. a re-recorded passage (Transfer)
        { bool ready; { std::lock_guard<std::mutex> l(m); ready = !rangeQueue.empty() && aligner != nullptr; }
          if (ready && runRangeJob()) continue; }
        // 3. next dub
        std::shared_ptr<Aligner> al; std::shared_ptr<const Audio> audio; AlignParams p; int id = 0;
        {
            std::lock_guard<std::mutex> l(m);
            if (queue.empty() || !aligner) continue;
            id = queue.front().first; p = queue.front().second; queue.pop_front();
            auto* d = find(id); if (!d) continue;
            al = aligner; audio = d->audio; d->state = DubItem::State::Running; d->progress = 0;
            runningId = id; cancelFlag = false;
        }
        changed();
        int lastPct = -1;
        try {
            auto res = std::make_shared<AlignResult>(al->align(*audio, p, [&](double x) {
                const int pc = int(x * 100);
                if (pc != lastPct) {
                    lastPct = pc;
                    { std::lock_guard<std::mutex> l(m); if (auto* d = find(id)) d->progress = float(x); }
                    changed();
                }
                return !cancelFlag.load() && !threadShouldExit();
            }));
            auto peaks = Peaks::make(res->aligned);
            std::lock_guard<std::mutex> l(m);
            if (auto* d = find(id)) {
                d->result = res; d->alignedPeaks = peaks; d->used = p; d->state = DubItem::State::Done; d->progress = 1;
            }
        } catch (const Cancelled&) {
            std::lock_guard<std::mutex> l(m); if (auto* d = find(id)) d->state = DubItem::State::Cancelled;
        } catch (const std::exception& e) {
            std::lock_guard<std::mutex> l(m); if (auto* d = find(id)) { d->state = DubItem::State::Failed; d->error = e.what(); }
        }
        runningId = 0; cancelFlag = false;
        changed();
        wake.signal();
    }
}
}
