#include "AnalysisWorker.h"
#include "SessionAnalysis.h"
#include <algorithm>
#include <chrono>
#include <cstring>

namespace maskcore {

// ---- SampleRing -----------------------------------------------------------------------------------------------------
void SampleRing::allocate(int capacityFrames) {
    cap = 1; while (cap < capacityFrames) cap <<= 1;
    buf.assign(size_t(cap) * kWidth, 0.0f);
    w.store(0); r.store(0);
}
int SampleRing::writable() const noexcept { return cap - int(w.load(std::memory_order_relaxed) - r.load(std::memory_order_acquire)); }
int SampleRing::readable() const noexcept { return int(w.load(std::memory_order_acquire) - r.load(std::memory_order_relaxed)); }

int SampleRing::write(const float* const* main, int mainCh, const float* const* sc, int scCh, int n) noexcept {
    const int m = std::min(n, writable());
    int64_t pos = w.load(std::memory_order_relaxed);
    const int mask = cap - 1;
    for (int i = 0; i < m; ++i, ++pos) {
        float* d = &buf[size_t(pos & mask) * kWidth];
        const float l = mainCh > 0 ? main[0][i] : 0.0f, rr = mainCh > 1 ? main[1][i] : l;
        const float sl = scCh > 0 ? sc[0][i] : 0.0f, sr = scCh > 1 ? sc[1][i] : sl;
        d[0] = l; d[1] = rr; d[2] = sl; d[3] = sr;
    }
    w.store(pos, std::memory_order_release);
    return m;
}

int SampleRing::read(float* dst, int n) noexcept {
    const int m = std::min(n, readable());
    int64_t pos = r.load(std::memory_order_relaxed);
    const int mask = cap - 1;
    for (int i = 0; i < m; ++i, ++pos) std::copy_n(&buf[size_t(pos & mask) * kWidth], kWidth, dst + size_t(i) * kWidth);
    r.store(pos, std::memory_order_release);
    return m;
}

// ---- LoudnessMeter --------------------------------------------------------------------------------------------------
void LoudnessMeter::prepare(const MaskTuning& t, double sampleRate, int hop) {
    tune = t; tune.numChannels = std::min(t.numChannels, kFrameChannels);
    bank.init(tune, sampleRate / 2);
    const double hopMs = 1000.0 * hop / sampleRate;
    aA = 1.0 - std::exp(-hopMs / t.stlAttackMs); aR = 1.0 - std::exp(-hopMs / t.stlReleaseMs);
    stl = 0;
}
double LoudnessMeter::push(const AnalysisFrame& f, double earFactor) noexcept {
    double n = 0;
    for (int i = 0; i < std::min(f.nch, bank.channels()); ++i) n += bank.law(i).specific(f.E[i], tune) * bank.loudWeight(i);
    n *= earFactor;
    stl += (n > stl ? aA : aR) * (n - stl);
    return stl;
}

// ---- AnalysisWorker -------------------------------------------------------------------------------------------------
AnalysisWorker::AnalysisWorker()
    : sessionAna(std::make_unique<SessionAnalysis>()), sessionOut(std::make_unique<ess::SpscRing<SessionFrame, 4>>()),
      sf(std::make_unique<SessionFrame>()) {}
AnalysisWorker::~AnalysisWorker() { stop(); }
SessionAnalysis& AnalysisWorker::session() noexcept { return *sessionAna; }
ess::SpscRing<SessionFrame, 4>& AnalysisWorker::sessionFrames() noexcept { return *sessionOut; }

void AnalysisWorker::prepare(double sampleRate, int maxBlock, const MaskTuning& t, bool withThread) {
    stop();
    tune = t; fs = sampleRate;
    for (int c = 0; c < 2; ++c) {
        anaMain[c].prepare(fs, t); anaSc[c].prepare(fs, t);
        ev[c].prepare(t, fs, anaMain[c].hopSamples(), 2.0);
        mMeter[c].prepare(t, fs, anaMain[c].hopSamples());
    }
    H = anaMain[0].hopSamples();
    anaBus.prepare(fs, t);
    remotes.clear(); remotes.resize(size_t(bus::kSlots));
    infos.assign(size_t(bus::kSlots), {});
    readBuf.assign(size_t(bus::kRing), {});
    ownAl.reset(); ownCount = 0; ownHead = 0;
    sessionAna->prepare(t, fs, 4 * H);
    ring.allocate(std::max(int(fs * 2.0), 8 * maxBlock));
    maxChunk = 2048;
    chunk.assign(size_t(maxChunk) * SampleRing::kWidth, 0.0f);
    for (auto& v : x) v.assign(size_t(maxChunk), 0.0f);
    const int maxFrames = maxChunk / H + 4;
    for (int c = 0; c < 2; ++c) { fMain[c].assign(size_t(maxFrames), {}); fSc[c].assign(size_t(maxFrames), {}); }
    fBus.assign(size_t(maxFrames), {}); xBus.assign(size_t(maxChunk), 0.0f);
    ownScDb.assign(size_t(maxFrames), -100.0f); scCum.assign(size_t(kScRing), 0.0); scTotal = 0;
    BlockStamp s; while (stamps.pop(s)) {}
    DisplayFrame d; while (display.pop(d)) {}
    stampCount = 0; written = 0; consumed = 0; curStereo = -1;
    prepared = true;
    if (withThread) startThread();
}

void AnalysisWorker::startThread() {
    if (running.load() || !prepared) return;
    running = true;
    thread = std::thread([this] { run(); });
}

void AnalysisWorker::stop() {
    if (running.exchange(false) && thread.joinable()) thread.join();
}

int AnalysisWorker::analysisDelaySamples() const noexcept {
    return anaMain[0].centreDelaySamples() + ev[0].lookaheadFrames() * H;
}

void AnalysisWorker::pushAudio(const float* const* main, int mainCh, const float* const* sc, int scCh, int n,
                               int64_t hostPos, bool playing) noexcept {
    if (!prepared) return;
    stamps.push({ written, hostPos, bus::monotonicNs(), playing });
    const int m = ring.write(main, mainCh, sc, scCh, n);
    if (m < n) overruns.fetch_add(1, std::memory_order_relaxed);
    written += m;
}

void AnalysisWorker::run() {
    while (running.load(std::memory_order_relaxed)) {
        if (!runOnce()) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

void AnalysisWorker::configure(int st, bool tMain, float spl) noexcept {
    if (st != curStereo || tMain != curTargetMain) {
        const double earF = st == int(StereoAnalysis::LeftRight) ? 1.0 : 2.0;
        for (int c = 0; c < 2; ++c) {
            anaMain[c].reset(); anaSc[c].reset(); mMeter[c].reset();
            ev[c].setEarFactor(earF); ev[c].reset();
        }
        frameCount = 0;
        curStereo = st; curTargetMain = tMain;
    }
    const int flags = (headphones.load() ? 1 : 0) | (levelModel.load() ? 2 : 0);
    if (flags != curFlags) {
        for (int c = 0; c < 2; ++c) {
            for (auto* a : { &anaMain[c], &anaSc[c] }) { a->setDiffuseField(flags & 1); a->setLevelModel(flags & 2); }
            ev[c].setLevelModel(flags & 2); ev[c].reset();
        }
        anaBus.setDiffuseField(flags & 1); anaBus.setLevelModel(flags & 2);
        sessionAna->levelModel = (flags & 2) != 0;
        curFlags = flags;
    }
    if (spl != curSpl) {
        for (int c = 0; c < 2; ++c) { anaMain[c].setFullScaleDbSpl(spl); anaSc[c].setFullScaleDbSpl(spl); }
        anaBus.setFullScaleDbSpl(spl);
        curSpl = spl;
    }
}

bool AnalysisWorker::runOnce() {
    const int avail = ring.readable();
    if (avail < H) return false;
    configure(stereo.load(), targetIsMain.load(), fullScaleDbSpl.load());
    const int n = ring.read(chunk.data(), std::min(avail, maxChunk));
    // stamps: keep the most recent ones (stream position -> host position)
    BlockStamp s;
    while (stamps.pop(s)) {
        if (stampCount < 64) stampHist[stampCount++] = s;
        else { std::move(stampHist + 1, stampHist + 64, stampHist); stampHist[63] = s; }
    }
    // ---- broadcast: mono sum of the main input, every role ----
    for (int i = 0; i < n; ++i) {
        const float* f = &chunk[size_t(i) * SampleRing::kWidth];
        xBus[size_t(i)] = 0.5f * (f[0] + f[1]);
        const double sm = 0.5 * (double(f[2]) + double(f[3]));
        scTotal += sm * sm;
        scCum[size_t((consumed + i + 1) & (kScRing - 1))] = scTotal;   // sum of the side-chain power before this index
    }
    const int kb = anaBus.process(xBus.data(), n, fBus.data(), int(fBus.size()));
    const int64_t off = hostOffset.load(std::memory_order_relaxed);
    const bool scOn = sidechainConnected.load(std::memory_order_relaxed);
    for (int j = 0; j < kb; ++j) {
        int64_t host = 0, wall = 0; bool play = false;
        stampFor(fBus[size_t(j)].pos, host, wall, play);
        // side-chain level over the 10 ms before the frame centre, dBFS re a full-scale sine
        const int64_t e = std::min<int64_t>(fBus[size_t(j)].pos, consumed + n);
        const int64_t b0 = std::max<int64_t>({ e - int64_t(0.01 * fs), consumed + n - kScRing + 1, 0 });
        const double ms = e > b0 ? (scCum[size_t(e & (kScRing - 1))] - scCum[size_t(b0 & (kScRing - 1))]) / double(e - b0) : 0.0;
        const float scDb = float(std::max(-100.0, 10.0 * std::log10(std::max(0.0, ms) / 0.5 + 1e-12)));
        ownScDb[size_t(j)] = scDb;
        if (busPtr) busPtr->publish(fBus[size_t(j)], host - off, play, wall, scOn, scDb);
    }
    if (role.load(std::memory_order_relaxed) == int(bus::Role::Track)) { consumed += n; return true; }   // broadcast only
    multiTrack(fBus.data(), kb);
    const int nAna = curStereo == int(StereoAnalysis::Mono) ? 1 : 2;
    for (int i = 0; i < n; ++i) {
        const float* f = &chunk[size_t(i) * SampleRing::kWidth];
        if (curStereo == int(StereoAnalysis::Mono)) {
            x[0][size_t(i)] = 0.5f * (f[0] + f[1]); x[2][size_t(i)] = 0.5f * (f[2] + f[3]);
        } else if (curStereo == int(StereoAnalysis::MidSide)) {
            x[0][size_t(i)] = 0.5f * (f[0] + f[1]); x[1][size_t(i)] = 0.5f * (f[0] - f[1]);
            x[2][size_t(i)] = 0.5f * (f[2] + f[3]); x[3][size_t(i)] = 0.5f * (f[2] - f[3]);
        } else {
            x[0][size_t(i)] = f[0]; x[1][size_t(i)] = f[1]; x[2][size_t(i)] = f[2]; x[3][size_t(i)] = f[3];
        }
    }
    int k = 0;
    for (int c = 0; c < nAna; ++c) {
        k = anaMain[c].process(x[size_t(c)].data(), n, fMain[c].data(), int(fMain[c].size()));
        const int ks = anaSc[c].process(x[size_t(2 + c)].data(), n, fSc[c].data(), int(fSc[c].size()));
        if (c == 0 && ks > 0) { lastSc = fSc[0][size_t(ks - 1)]; lastScValid = true; }
    }
    consumed += n;
    const double earF = curStereo == int(StereoAnalysis::LeftRight) ? 1.0 : 2.0;
    for (int j = 0; j < k; ++j) {
        bool ok = true;
        for (int c = 0; c < nAna; ++c) {
            const AnalysisFrame& tg = curTargetMain ? fMain[c][size_t(j)] : fSc[c][size_t(j)];
            const AnalysisFrame* mk = curTargetMain ? &fSc[c][size_t(j)] : &fMain[c][size_t(j)];
            const double ms = mMeter[c].push(*mk, earF);
            auto& h = hist[size_t(frameCount % kHist)];
            h.mStl[c] = ms; h.tLvl[c] = tg.levelDb; h.mLvl[c] = mk->levelDb;
            ok &= ev[c].push(tg, &mk, 1, eOut[c]);
        }
        ++frameCount;
        if (ok) emit(nAna);
    }
    return true;
}

void AnalysisWorker::emit(int nAna) noexcept {
    DisplayFrame d;
    const int nch = eOut[0].nch;
    d.nch = nch; d.stream = eOut[0].pos;
    // host position: the latest block stamp at or before this stream position
    { int64_t w = 0; stampFor(d.stream, d.host, w, d.playing); }
    const auto& b = ev[0].bank();
    const double inv = 1.0 / nAna;
    for (int i = 0; i < nch; ++i) {
        double t = 0, m = 0, th = 0, mg = -1e9, nA = 0, nP = 0, ton = 0;
        for (int c = 0; c < nAna; ++c) {
            const auto& e = eOut[c];
            t += dbToPow(e.targetDb[i]); m += dbToPow(e.maskerDb[i]); th += dbToPow(e.thresholdDb[i]);
            mg = std::max(mg, double(e.marginDb[i])); nA += e.nAlone[i]; nP += e.nPartial[i]; ton += e.maskerTonality[i];
        }
        d.targetDb[i] = float(powToDb(t * inv)); d.maskerDb[i] = float(powToDb(m * inv)); d.thresholdDb[i] = float(powToDb(th * inv));
        d.marginDb[i] = float(std::max(-200.0, mg)); d.maskerTonality[i] = float(ton * inv);
        double loss = 0;
        // loss only where the target is audible on its own (excitation above the internal threshold)
        if (nA * inv > 1e-6 && t * inv > b.law(i).eThrq) {
            const auto& law = b.law(i);
            loss = nP * inv <= 1e-9 ? 60.0
                 : std::clamp(10.0 * std::log10(law.inverseSpecific(nA * inv, tune) / law.inverseSpecific(nP * inv, tune)), 0.0, 60.0);
        }
        d.lossDb[i] = float(loss);
    }
    // loudness: L/R = one ear each (sum), mono / M/S = both ears (the evaluators already apply the ear factor)
    const auto& h = hist[size_t((frameCount - 1 - ev[0].lookaheadFrames() + 64 * kHist) % kHist)];   // same frame
    double sT = 0, sP = 0, sM = 0, lT = 0, lM = 0;
    for (int c = 0; c < nAna; ++c) {
        sT += eOut[c].stlAlone; sP += eOut[c].stlPartial; sM += h.mStl[c];
        lT += dbToPow(h.tLvl[c]); lM += dbToPow(h.mLvl[c]);
    }
    d.targetLevelDb = float(powToDb(lT * inv)); d.maskerLevelDb = float(powToDb(lM * inv));
    d.stlTarget = float(sT); d.stlPartial = float(sP); d.stlMasker = float(sM);
    const auto& ph = ev[0].phon();
    d.phonTarget = float(ph.phonFromSone(sT)); d.phonPartial = float(ph.phonFromSone(sP)); d.phonMasker = float(ph.phonFromSone(sM));
    d.lossPercent = sT > 1e-4 ? float(std::clamp(100.0 * (1.0 - sP / sT), 0.0, 100.0)) : 0.0f;
    d.lossPhon = sT > 1e-4 ? std::max(0.0f, d.phonTarget - d.phonPartial) : 0.0f;
    if (!display.push(d)) { /* GUI not reading: drop */ }
}

} // namespace maskcore

namespace maskcore {
bool AnalysisWorker::stampFor(int64_t stream, int64_t& host, int64_t& wallNs, bool& playing) const noexcept {
    for (int i = stampCount - 1; i >= 0; --i)
        if (stampHist[i].stream <= stream) {
            const int64_t d = stream - stampHist[i].stream;
            host = stampHist[i].host + d; wallNs = stampHist[i].wallNs + int64_t(double(d) * 1.0e9 / fs);
            playing = stampHist[i].playing; return true;
        }
    host = stream; wallNs = bus::monotonicNs(); playing = false;
    return false;
}

void AnalysisWorker::multiTrack(const AnalysisFrame* own, int nOwn) noexcept {
    bus::SharedBus* b = busPtr;
    const double hopNs = 1.0e9 * H / fs;
    // own frames into a short queue: the multi-track snapshot of a frame is made kOwnDelay frames later
    const int64_t off = hostOffset.load(std::memory_order_relaxed);
    for (int j = 0; j < nOwn; ++j) {
        bus::FrameCopy c; int64_t host = 0, wall = 0; bool play = false;
        stampFor(own[j].pos, host, wall, play);
        c.host = host - off; c.wallNs = wall; c.playing = play; c.levelDb = own[j].levelDb; c.nch = own[j].nch;
        c.scConnected = sidechainConnected.load(std::memory_order_relaxed); c.scLevelDb = ownScDb[size_t(j)];
        std::copy_n(own[j].E, c.nch, c.E); std::copy_n(own[j].tonality, c.nch, c.tonality);
        ownQ[ownHead] = c; ownHead = (ownHead + 1) % 64; ownCount = std::min(ownCount + 1, 64);
    }
    if (!b || !b->region()) return;
    // instance list (every ~100 ms) and new frames of every other live instance
    const int64_t now = bus::monotonicNs();
    if (now - lastList > 100000000LL) {
        lastList = now;
        const int n = b->list(infos.data(), bus::kSlots);
        for (auto& r : remotes) r.info.alive = false;
        int live = 0;
        for (int k = 0; k < n; ++k) {
            auto& r = remotes[size_t(infos[size_t(k)].slot)];
            if (r.owner != infos[size_t(k)].owner) { r.owner = infos[size_t(k)].owner; r.slot = infos[size_t(k)].slot; r.cursor = infos[size_t(k)].written; r.al.reset(); }
            r.info = infos[size_t(k)];
            live += r.info.alive ? 1 : 0;
        }
        remoteCount.store(live, std::memory_order_relaxed);
    }
    for (auto& r : remotes) {
        if (r.slot < 0 || !r.info.alive) continue;
        const int m = b->read(r.slot, r.owner, &r.cursor, readBuf.data(), int(readBuf.size()));
        for (int j = 0; j < m; ++j) { r.al.push(readBuf[size_t(j)], H); r.newest = readBuf[size_t(j)].host; }
    }
    // snapshot of the frame kOwnDelay frames back, every 4th frame
    for (int j = 0; j < nOwn; ++j) {
        if (++multiSub % 4 != 0 || ownCount <= kOwnDelay) continue;
        const auto& ref = ownQ[(ownHead - 1 - kOwnDelay + 64 * 4) % 64];
        mf.host = ref.host; mf.playing = ref.playing; mf.nch = ref.nch;
        auto fill = [&](TrackSnap& t, const bus::FrameCopy* f) {
            t.aligned = f != nullptr;
            if (f) { t.levelDb = f->levelDb; std::copy_n(f->E, f->nch, t.E); std::copy_n(f->tonality, f->nch, t.tonality); std::fill(t.E + f->nch, t.E + kFrameChannels, 0.0f);
                     t.scConnected = f->scConnected; t.scLevelDb = f->scLevelDb; }
            else { std::fill(t.E, t.E + kFrameChannels, 0.0f); t.levelDb = -100; t.scLevelDb = -100; }
        };
        TrackSnap& self = mf.tracks[0];
        self.slot = b->slotIndex(); self.owner = b->token(); self.alive = true; self.role = role.load(); self.lagMs = 0;
        if (self.slot >= 0) {   // this instance's own name and colour as published on the bus
            const auto& sl = b->region()->slot[self.slot];
            std::memcpy(self.name, sl.name, sizeof self.name); self.name[sizeof self.name - 1] = 0; self.colour = sl.colour;
            self.priority = std::clamp(sl.priority, 0, 2);
        }
        fill(self, &ref);
        int nt = 1;
        for (auto& r : remotes) {
            if (r.slot < 0 || !r.info.alive || nt > kMaxTracks) continue;
            TrackSnap& t = mf.tracks[nt++];
            t.slot = r.slot; t.owner = r.owner; t.colour = r.info.colour; t.role = int32_t(r.info.role); t.alive = true;
            t.priority = int32_t(r.info.priority);
            t.otherProcess = r.info.pid != bus::currentPid();
            std::memset(t.name, 0, sizeof t.name);
            std::memcpy(t.name, r.info.name.data(), std::min(r.info.name.size(), sizeof t.name - 1));
            const auto& newestOwn = ownQ[(ownHead - 1 + 64) % 64];
            t.lagMs = float(double(newestOwn.host - r.newest) * 1000.0 / fs);   // > 0: the other instance is behind
            fill(t, r.al.find(ref.host, ref.wallNs, ref.playing, H, hopNs));
        }
        mf.nTracks = nt;
        {   // mix excitation for the automatic listening level: all aligned tracks (+ the side chain when alone)
            float mixE[kFrameChannels] {};
            for (int t = 0; t < nt; ++t) if (mf.tracks[t].aligned) for (int i = 0; i < mf.nch; ++i) mixE[i] += mf.tracks[t].E[i];
            if (nt == 1 && sidechainConnected.load() && lastScValid) for (int i = 0; i < mf.nch; ++i) mixE[i] += lastSc.E[i];
            autoLevel(mixE, mf.nch);
        }
        multi.push(mf);
        if (sessionAna->push(mf, *sf)) sessionOut->push(*sf);
    }
}
} // namespace maskcore

namespace maskcore {
void AnalysisWorker::autoLevel(const float* mixE, int nch) noexcept {
    const float target = autoTargetPhon.load(std::memory_order_relaxed);
    const auto& b = ev[0].bank();
    double n = 0;
    for (int i = 0; i < std::min(nch, b.channels()); ++i) n += b.law(i).specific(mixE[i], tune) * b.loudWeight(i);
    n *= 2.0;
    if (n < 0.3) return;                               // silence / pauses do not move the estimate
    const double ln = std::log(n);
    if (!mixInit) { mixLogN = ln; mixInit = true; } else mixLogN += 0.0033 * (ln - mixLogN);   // ~3 s at 10 ms
    const double ph = ev[0].phon().phonFromSone(std::exp(mixLogN));
    mixPhon.store(float(ph), std::memory_order_relaxed);
    if (target <= 0.0f) return;
    // move the calibration towards the level that makes the mix as loud as the target (1 phon ~ 1 dB for program)
    const double step = std::clamp(0.02 * (double(target) - ph), -0.2, 0.2);
    autoCal.store(float(std::clamp(double(autoCal.load()) + step, 40.0, 130.0)), std::memory_order_relaxed);
}
} // namespace maskcore
