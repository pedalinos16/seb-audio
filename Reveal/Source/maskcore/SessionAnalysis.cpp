#include "SessionAnalysis.h"
#include <algorithm>
#include <cstring>

namespace maskcore {

void SessionAnalysis::prepare(const MaskTuning& t, double sampleRate, int frameHopSamples) {
    tune = t; tune.numChannels = std::min(t.numChannels, kFrameChannels);
    fs = sampleRate; hop = frameHopSamples;
    ev.prepare(tune, fs, hop, 2.0);
    bank.init(tune, fs / 2);
    pairs.clear();   // allocated on the first push (only Analyzer instances need the pair statistics, ~7 MB)
    slotOwner.assign(size_t(bus::kSlots), 0);
    targets.assign(size_t(bus::kSlots), {});
    for (auto* v : { &nA, &noiseAll, &thrAll, &npAll, &noiseA, &thrA }) v->assign(size_t(kFrameChannels), 0.0);
    loudS.assign(size_t(bus::kSlots), 0.0);
    scStats.assign(size_t(bus::kSlots * bus::kSlots), {}); scLevel.assign(size_t(bus::kSlots), -100.0);
    reset();
}

void SessionAnalysis::reset() noexcept {
    ev.reset(); curT = curM = ~0ull; sub = 0;
    for (auto& p : pairs) p = Pair {};
    for (auto& t : targets) t = TargetStat {};
    for (auto& st : scStats) st = ScStat {};
    std::fill(scLevel.begin(), scLevel.end(), -100.0);
    std::fill(slotOwner.begin(), slotOwner.end(), 0);
}

static void toFrame(const TrackSnap& s, int nch, AnalysisFrame& f) {
    f.nch = nch; f.levelDb = s.levelDb;
    std::copy_n(s.E, nch, f.E); std::copy_n(s.tonality, nch, f.tonality);
}

bool SessionAnalysis::push(const MultiFrame& m, SessionFrame& out) noexcept {
    if (m.nTracks <= 0) return false;
    if (pairs.empty()) pairs.assign(size_t(bus::kSlots * bus::kSlots), Pair {});   // analysis thread, first use
    const int nch = std::min(m.nch, bank.channels());
    // track identity per bus slot: a new owner in a slot clears that slot's pair statistics
    for (int i = 0; i < m.nTracks; ++i) {
        const int s = m.tracks[i].slot;
        if (s < 0 || s >= bus::kSlots) continue;
        if (slotOwner[size_t(s)] != m.tracks[i].owner) {
            slotOwner[size_t(s)] = m.tracks[i].owner;
            for (int k = 0; k < bus::kSlots; ++k) { pair(s, k) = Pair {}; pair(k, s) = Pair {}; scStat(s, k) = ScStat {}; scStat(k, s) = ScStat {}; }
            scLevel[size_t(s)] = -100.0; targets[size_t(s)] = TargetStat {};
        }
    }
    // selection
    const uint64_t wantT = targetOwner.load(std::memory_order_relaxed), wantM = maskerOwner.load(std::memory_order_relaxed);
    int ti = 0, mi = -1;
    for (int i = 0; i < m.nTracks; ++i) {
        if (wantT != 0 && m.tracks[i].owner == wantT) ti = i;
        if (wantM != 0 && m.tracks[i].owner == wantM) mi = i;
    }
    if (mi == ti) mi = -1;
    // transport jump / loop or a new selection: the temporal-masking history no longer applies
    const bool jump = m.playing && lastPlaying && std::abs(double(m.host - lastHost - hop)) > 0.75 * hop;
    const bool lvl = levelModel.load(std::memory_order_relaxed);
    if (lvl != ev.levelModelOn()) { ev.setLevelModel(lvl); ev.reset(); }
    if (m.tracks[ti].owner != curT || (mi < 0 ? 0 : m.tracks[mi].owner) != curM || jump) {
        ev.reset(); curT = m.tracks[ti].owner; curM = mi < 0 ? 0 : m.tracks[mi].owner;
    }
    lastHost = m.host; lastPlaying = m.playing;
    // selected target vs. selected masker(s), full model
    toFrame(m.tracks[ti], nch, tf);
    const AnalysisFrame* mk[kMaxTracks + 1]; int nm = 0;
    for (int i = 0; i < m.nTracks; ++i) {
        if (i == ti || (mi >= 0 && i != mi) || !m.tracks[i].aligned) continue;
        toFrame(m.tracks[i], nch, mf[nm]); mk[nm] = &mf[nm]; ++nm;
    }
    const bool have = ev.push(tf, mk, nm, e);
    // pairwise matrix every 100 ms
    if (++sub % 10 == 0) updateMatrix(m);
    if (!have) return false;
    out.host = e.pos; out.nTracks = m.nTracks; out.nch = nch; out.target = ti; out.masker = mi;
    const double aA = 1.0 - std::exp(-1000.0 * hop / fs / tune.stlAttackMs), aR = 1.0 - std::exp(-1000.0 * hop / fs / tune.stlReleaseMs);
    for (int i = 0; i < m.nTracks; ++i) {
        out.owners[i] = m.tracks[i].owner; out.slots[i] = m.tracks[i].slot; out.colours[i] = m.tracks[i].colour;
        std::memcpy(out.names[i], m.tracks[i].name, bus::kNameLen);
        double l = 0;
        if (m.tracks[i].aligned) for (int c = 0; c < nch; ++c) l += bank.law(c).specific(m.tracks[i].E[c], tune) * bank.loudWeight(c);
        l *= 2.0;
        const int s2 = std::clamp(m.tracks[i].slot, 0, bus::kSlots - 1);
        loudS[size_t(s2)] += (l > loudS[size_t(s2)] ? aA : aR) * (l - loudS[size_t(s2)]);
        out.loudness[i] = float(loudS[size_t(s2)]); out.phon[i] = float(ev.phon().phonFromSone(loudS[size_t(s2)]));
        out.lossMix[i] = targets[size_t(s2)].lossMix; out.priority[i] = std::clamp(m.tracks[i].priority, 0, 2);
    }
    for (int i = 0; i < nch; ++i) {
        out.targetDb[i] = e.targetDb[i]; out.maskerDb[i] = e.maskerDb[i]; out.thresholdDb[i] = e.thresholdDb[i];
        out.marginDb[i] = e.marginDb[i]; out.lossDb[i] = e.lossDb[i];
    }
    out.targetStl = e.stlAlone; out.targetPartial = e.stlPartial; out.lossPercent = e.lossPercent;
    constexpr int N = SessionFrame::kN;
    std::fill(std::begin(out.matrix), std::end(out.matrix), 0.0f); std::fill(std::begin(out.share), std::end(out.share), 0.0f);
    for (int a = 0; a < m.nTracks; ++a)
        for (int b = 0; b < m.nTracks; ++b) {
            const int sa = m.tracks[a].slot, sb = m.tracks[b].slot;
            if (a == b || sa < 0 || sb < 0) continue;
            const auto& p = pair(sa, sb);
            out.matrix[a * N + b] = p.contrib; out.share[a * N + b] = p.share;
        }
    identifySideChains(m, out);
    findConflicts(m, out);
    return true;
}

void SessionAnalysis::identifySideChains(const MultiFrame& m, SessionFrame& out) noexcept {
    // Every 10 ms: for each track whose Reveal has a side chain, correlate the side-chain level envelope with every
    // other track's level envelope (dB, floor -80). The side chain carries one of the tracks (pre or post fader: only
    // the envelope's shape matters), so the best correlation identifies it.
    const double a = 1.0 - std::exp(-0.01 / 5.0);
    for (int i = 0; i < m.nTracks; ++i) {
        const auto& ti = m.tracks[i];
        out.scOf[i] = kScNone; out.scMatch[i] = 0;
        if (ti.slot < 0 || !ti.aligned || !ti.scConnected) continue;
        const double x = std::max(-80.0, double(ti.scLevelDb));
        auto& lv = scLevel[size_t(ti.slot)];
        lv += (x > lv ? 0.2 : a) * (x - lv);   // rises fast, falls over ~5 s
        if (lv < -70.0) { out.scOf[i] = kScSilent; continue; }
        int best = kScUnknown; double bestR = 0, second = 0;
        for (int j = 0; j < m.nTracks; ++j) {
            const auto& tj = m.tracks[j];
            if (j == i || tj.slot < 0 || !tj.aligned) continue;
            auto& st = scStat(ti.slot, tj.slot);
            const double y = std::max(-80.0, double(tj.levelDb) - 100.0);   // dB SPL -> about dBFS (offset is irrelevant)
            if (m.playing && (x > -79.0 || y > -79.0)) {   // only while something plays
                st.w += a * (1.0 - st.w);
                st.x += a * (x - st.x); st.y += a * (y - st.y);
                st.xx += a * (x * x - st.xx); st.yy += a * (y * y - st.yy); st.xy += a * (x * y - st.xy);
            }
            if (st.w < 0.5) continue;   // ~3.5 s of material
            const double mx = st.x / st.w, my = st.y / st.w;
            const double vx = st.xx / st.w - mx * mx, vy = st.yy / st.w - my * my, cxy = st.xy / st.w - mx * my;
            if (vx < 4.0 || vy < 4.0) continue;   // no level changes (< 2 dB deviation): nothing to compare
            const double r = cxy / std::sqrt(vx * vy);
            if (r > bestR) { second = bestR; bestR = r; best = j; } else if (r > second) second = r;
        }
        if (best >= 0 && bestR >= 0.6 && bestR - second >= 0.1) { out.scOf[i] = best; out.scMatch[i] = float(bestR); }
        else out.scOf[i] = kScUnknown;
    }
}

void SessionAnalysis::updateMatrix(const MultiFrame& m) noexcept {
    // Every 100 ms, for every playing target b: its partial loudness in the whole mix (all other aligned tracks as
    // maskers: noise excitations and masked thresholds add in power) and, for every masker a, the same without a
    // (leave-one-out). The difference is what a costs b in this mix. For pairs that matter, also with a cut by
    // 3 / 6 / 9 / 12 dB - the estimate behind the suggested cut. Long-term averages over the time b plays.
    const int nch = std::min(m.nch, bank.channels());
    const double dt = 0.1, a = 1.0 - std::exp(-dt / 4.0);   // 4-s averages
    const bool lvl = levelModel.load(std::memory_order_relaxed);
    const double lvlOff = dbToPow(tune.levelModelOffsetDb);
    auto partialOf = [&](int i, double eT, double noise, double thr) {   // partial specific loudness of the target in band i
        const auto& law = bank.law(size_t(i) < size_t(nch) ? i : 0);
        if (lvl) return eT > 0 ? nA[size_t(i)] / (1.0 + lvlOff * std::max(0.0, noise) / eT) : 0.0;
        return nA[size_t(i)] > 0 ? law.partial(eT, std::max(0.0, noise), std::max(0.0, thr) + law.eThrq, tune) : 0.0;
    };
    auto termOf = [&](const TrackSnap& t, int i, double& noise, double& thr) {   // one masker's share in band i
        noise = t.E[i];
        thr = lvl ? 0.0 : bank.law(i).K * dbToPow(-t.tonality[i] * tune.tonalOffsetDb) * t.E[i];
    };
    for (int b = 0; b < m.nTracks; ++b) {
        const auto& tb = m.tracks[b];
        if (!tb.aligned || tb.slot < 0) continue;
        double total = 0;
        for (int i = 0; i < nch; ++i) {
            nA[size_t(i)] = lvl ? std::pow(std::max(0.0f, tb.E[i]), 0.2f) : bank.law(i).specific(tb.E[i], tune);
            total += nA[size_t(i)] * bank.loudWeight(i);
        }
        if (lvl ? total < 1e-3 : 2.0 * total < 0.05) continue;   // b silent: no update (averages only while it plays)
        // the whole mix
        std::fill(noiseAll.begin(), noiseAll.begin() + nch, 0.0); std::fill(thrAll.begin(), thrAll.begin() + nch, 0.0);
        int nMask = 0;
        for (int ai = 0; ai < m.nTracks; ++ai) {
            const auto& ta = m.tracks[ai];
            if (ai == b || !ta.aligned || ta.slot < 0) continue;
            ++nMask;
            for (int i = 0; i < nch; ++i) { double n, t; termOf(ta, i, n, t); noiseAll[size_t(i)] += n; thrAll[size_t(i)] += t; }
        }
        if (nMask == 0) continue;
        double pAll = 0;
        for (int i = 0; i < nch; ++i) { npAll[size_t(i)] = partialOf(i, tb.E[i], noiseAll[size_t(i)], thrAll[size_t(i)]); pAll += npAll[size_t(i)] * bank.loudWeight(i); }
        auto& ts = targets[size_t(tb.slot)];
        ts.lossMix += float(a * (100.0 * std::clamp(1.0 - pAll / total, 0.0, 1.0) - ts.lossMix));
        ts.alone += a * (total - ts.alone);
        for (int i = 0; i < nch; ++i) ts.np[i] += float(a * (npAll[size_t(i)] - ts.np[i]));
        // leave-one-out per masker
        for (int ai = 0; ai < m.nTracks; ++ai) {
            const auto& ta = m.tracks[ai];
            if (ai == b || !ta.aligned || ta.slot < 0) continue;
            auto& p = pair(ta.slot, tb.slot);
            for (int i = 0; i < nch; ++i) termOf(ta, i, noiseA[size_t(i)], thrA[size_t(i)]);
            double gain = 0;
            for (int i = 0; i < nch; ++i) {
                const double g = (partialOf(i, tb.E[i], noiseAll[size_t(i)] - noiseA[size_t(i)], thrAll[size_t(i)] - thrA[size_t(i)]) - npAll[size_t(i)]) * bank.loudWeight(i);
                p.gFull[i] += float(a * (std::max(0.0, g) - p.gFull[i]));
                gain += std::max(0.0, g);
            }
            const double c = 100.0 * gain / total;
            p.contrib += float(a * (c - p.contrib));
            p.share += float(a * ((c >= 5.0 ? 1.0 : 0.0) - p.share));
            p.active += float(dt);
            // the cut estimate: only where the pair matters (CPU)
            if (p.contrib >= 3.0f || p.listed) {
                if (!p.cutsValid) {   // start the averages from the full-removal gains' scale (no slow ramp from 0)
                    for (int k = 0; k < kCuts; ++k) for (int i = 0; i < nch; ++i) p.gCut[k][i] = 0.0f;
                    p.cutsValid = true;
                }
                for (int k = 0; k < kCuts; ++k) {
                    const double keep = 1.0 - dbToPow(-kCutDb[k]);   // part of a's excitation removed by the cut
                    for (int i = 0; i < nch; ++i) {
                        const double g = (partialOf(i, tb.E[i], noiseAll[size_t(i)] - keep * noiseA[size_t(i)], thrAll[size_t(i)] - keep * thrA[size_t(i)])
                                          - npAll[size_t(i)]) * bank.loudWeight(i);
                        p.gCut[k][i] += float(a * (std::max(0.0, g) - p.gCut[k][i]));
                    }
                }
            }
        }
    }
}

void SessionAnalysis::findConflicts(const MultiFrame& m, SessionFrame& out) noexcept {
    // A conflict: masker a takes a noticeable part of the loudness of a target b that is at least as important
    // (priority a <= priority b; background tracks may be masked). Thresholds in % of b's loudness alone (leave-one-out):
    //                       listed from   audible        strong
    //   target lead         8 %           8 %, 25 %      15 %, 40 % of the time
    //   target normal       12 %          12 %, 25 %     22 %, 40 % of the time
    // A listed pair stays until it falls below 70 % of the listing threshold (hysteresis).
    const int nch = std::min(m.nch, bank.channels());
    out.nConflicts = 0;
    for (int ai = 0; ai < m.nTracks; ++ai)
        for (int b = 0; b < m.nTracks; ++b) {
            if (ai == b || m.tracks[ai].slot < 0 || m.tracks[b].slot < 0) continue;
            auto& p = pair(m.tracks[ai].slot, m.tracks[b].slot);
            const int pa = std::clamp(m.tracks[ai].priority, 0, 2), pb = std::clamp(m.tracks[b].priority, 0, 2);
            if (pb == int(bus::Priority::Background) || pa > pb || p.active < 2.0f) { p.listed = false; continue; }
            const bool lead = pb == int(bus::Priority::Lead);
            const float audible = lead ? 8.0f : 12.0f, strong = lead ? 15.0f : 22.0f;
            if (!p.listed) p.listed = p.contrib >= audible && p.share >= 0.25f;
            else p.listed = p.contrib >= 0.7f * audible && p.share >= 0.15f;
            if (!p.listed) continue;
            // mutual masking (equal priority, both directions qualify): list only one direction - lowering both tracks
            // would be wrong. The stronger one wins; it changes only when the other becomes clearly stronger (hysteresis).
            const int sa = m.tracks[ai].slot, sb = m.tracks[b].slot;
            const auto& rev = pair(sb, sa);
            const bool mutual = pa == pb && rev.listed;
            if (mutual) {
                auto& canon = pair(std::min(sa, sb), std::max(sa, sb));
                const int me = sa < sb ? 1 : -1;
                const float mine = p.contrib * p.share, other = rev.contrib * rev.share;
                if (canon.dir == 0) canon.dir = mine >= other ? me : -me;
                else if (canon.dir != me && mine > 1.25f * other) canon.dir = me;
                if (canon.dir != me) continue;   // the other direction is the listed one
            }
            Conflict c; c.masker = ai; c.target = b;
            c.mutual = mutual; c.mutualContribution = mutual ? rev.contrib : 0.0f;
            c.contribution = p.contrib; c.timeShare = p.share; c.severity = p.contrib * p.share;
            c.lossPercent = targets[size_t(m.tracks[b].slot)].lossMix;
            c.verdict = p.contrib >= strong && p.share >= 0.4f ? Verdict::Strong
                      : p.contrib >= audible && p.share >= 0.25f ? Verdict::Audible : Verdict::Slight;
            c.recommended = c.verdict != Verdict::Slight;
            // range: where removing a gives b the most loudness - contiguous bands >= 25 % of the peak band, then the
            // window of at most 2 octaves with the largest gain inside that region
            int best = -1; float peak = 0;
            for (int i = 0; i < nch; ++i) if (p.gFull[i] > peak) { peak = p.gFull[i]; best = i; }
            if (best < 0 || peak <= 0) continue;
            int lo = best, hi = best;
            while (lo > 0 && p.gFull[lo - 1] >= 0.25f * peak) --lo;
            while (hi + 1 < nch && p.gFull[hi + 1] >= 0.25f * peak) ++hi;
            auto edgeLo = [&](int i) { return i > 0 ? std::sqrt(bank.fc(i) * bank.fc(i - 1)) : bank.fc(i) * 0.95; };
            auto edgeHi = [&](int i) { return i + 1 < nch ? std::sqrt(bank.fc(i) * bank.fc(i + 1)) : bank.fc(i) * 1.05; };
            if (edgeHi(hi) / edgeLo(lo) > 4.0) {
                double bestSum = -1; int bl = best, bh = best;
                for (int s0 = lo; s0 <= hi; ++s0) {
                    double sum = 0; int e = s0;
                    for (; e <= hi && edgeHi(e) / edgeLo(s0) <= 4.0; ++e) sum += p.gFull[e];
                    if (e - 1 >= s0 && sum > bestSum) { bestSum = sum; bl = s0; bh = e - 1; }
                }
                lo = bl; hi = bh;
            }
            // hysteresis: keep the shown range while it still holds at least 90 % of the gain of the new best range, or
            // while its edges are within 1 Cam (2 channels) of the new ones
            auto sumOf = [&](int l, int h) { double t = 0; for (int i = std::max(0, l); i <= std::min(h, nch - 1); ++i) t += p.gFull[i]; return t; };
            const bool keep = p.lo >= 0 && ((std::abs(lo - p.lo) <= 2 && std::abs(hi - p.hi) <= 2) || sumOf(p.lo, p.hi) >= 0.9 * sumOf(lo, hi));
            if (!keep) { p.lo = lo; p.hi = hi; }
            lo = std::min(p.lo, nch - 1); hi = std::min(std::max(p.hi, lo), nch - 1);
            c.f1 = float(edgeLo(lo)); c.f2 = float(edgeHi(hi));
            // cut: as large as the loss (dB-equivalent) the masker causes the target in the range - a dynamic dip of that
            // size gives the target back roughly what the masker takes there. Steps of 3 dB, 3..12 dB. (The share of the
            // full-removal gain that a cut of X dB gets back is about the same at every masker level, so a "get back half"
            // rule would always give ~9 dB; the loss in dB does follow how much louder the masker is.)
            const auto& ts = targets[size_t(m.tracks[b].slot)];
            if (p.rangeDb < 0 || sub % 10 == 0) {   // inverse loudness law (bisection): every 100 ms is enough
                const bool lvl = levelModel.load(std::memory_order_relaxed);
                double num = 0, den = 0;
                for (int i = lo; i <= hi; ++i) {
                    const double w = bank.loudWeight(i);
                    if (w <= 0 || p.gFull[i] <= 0) continue;
                    const double without = ts.np[i] + p.gFull[i] / w, with = std::max(double(ts.np[i]), 1e-3 * without);
                    if (without <= 1e-9) continue;
                    auto inv = [&](double n) { return lvl ? std::pow(n, 5.0) : bank.law(i).inverseSpecific(n, tune); };
                    const double db = std::clamp(10.0 * std::log10(std::max(inv(without), 1e-30) / std::max(inv(with), 1e-30)), 0.0, 30.0);
                    num += db * p.gFull[i]; den += p.gFull[i];
                }
                p.rangeDb = den > 0 ? float(num / den) : 0.0f;
            }
            const float want = std::clamp(3.0f * std::round(p.rangeDb / 3.0f), kCutDb[0], kCutDb[kCuts - 1]);
            if (p.cut <= 0 || std::abs(p.rangeDb - p.cut) > 2.0f) p.cut = want;   // hysteresis: steps only move on a clear change
            c.cutDb = p.cut; c.rangeLossDb = p.rangeDb;
            c.cutAtLimit = p.rangeDb > kCutDb[kCuts - 1] + 1.5f;
            auto gainAt = [&](int k) { double g = 0; for (int i = lo; i <= hi; ++i) g += p.gCut[k][i]; return g; };
            int kc = 0; for (int k = 0; k < kCuts; ++k) if (std::abs(kCutDb[k] - p.cut) < 0.5f) kc = k;
            const double alone = ts.alone;
            c.recoverPercent = p.cutsValid && alone > 1e-9 ? float(100.0 * gainAt(kc) / alone) : 0.0f;
            // keep the 8 most severe
            int pos = out.nConflicts;
            if (pos < 8) ++out.nConflicts; else if (c.severity <= out.conflicts[7].severity) continue; else pos = 7;
            out.conflicts[pos] = c;
            while (pos > 0 && out.conflicts[pos].severity > out.conflicts[pos - 1].severity) { std::swap(out.conflicts[pos], out.conflicts[pos - 1]); --pos; }
        }
}

} // namespace maskcore
