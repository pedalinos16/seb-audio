// C interface of maskcore for tools/validate_model.py (ctypes). Not used by the plug-in.
#include "MaskEngine.h"
#include <cstring>
#include <string>

using namespace maskcore;

namespace {
MaskTuning g;
struct NamedParam { const char* name; double* ptr; };
std::vector<NamedParam> params() {
    return {{"fullScaleSineDbSpl", &g.fullScaleSineDbSpl}, {"hopMs", &g.hopMs}, {"camLo", &g.camLo},
            {"camStep", &g.camStep}, {"plSlope", &g.plSlope}, {"C", &g.C}, {"kHighDb", &g.kHighDb},
            {"tonalOffsetDb", &g.tonalOffsetDb}, {"dioticDetectionDb", &g.dioticDetectionDb}, {"cNoise", &g.cNoise}, {"cTone", &g.cTone},
            {"tonalityTauMs", &g.tonalityTauMs}, {"fwdA", &g.fwdA}, {"fwdB", &g.fwdB}, {"fwdC", &g.fwdC},
            {"bwdA", &g.bwdA}, {"bwdB", &g.bwdB}, {"bwdC", &g.bwdC}, {"bwdLookaheadMs", &g.bwdLookaheadMs},
            {"stlAttackMs", &g.stlAttackMs}, {"stlReleaseMs", &g.stlReleaseMs}, {"barkStep", &g.barkStep},
            {"barkMaskOffsetDb", &g.barkMaskOffsetDb}, {"loudCamLo", &g.loudCamLo}, {"loudCamHi", &g.loudCamHi}};
}
ExcitationBank& bank() {
    static ExcitationBank b; static std::string key;
    const std::string k = std::to_string(g.camLo) + "/" + std::to_string(g.camStep) + "/" + std::to_string(g.numChannels)
        + "/" + std::to_string(g.plSlope) + "/" + std::to_string(g.C) + "/" + std::to_string(g.kHighDb)
        + "/" + std::to_string(g.loudCamLo) + "/" + std::to_string(g.loudCamHi);
    if (k != key) { b.init(g, 24000); key = k; }
    return b;
}
} // namespace

extern "C" {

int mc_set_param(const char* name, double v) {
    if (std::strcmp(name, "numChannels") == 0) { g.numChannels = int(v); return 1; }
    if (std::strcmp(name, "reassign") == 0) { g.reassign = v != 0; return 1; }
    for (auto& p : params()) if (std::strcmp(p.name, name) == 0) { *p.ptr = v; return 1; }
    return 0;
}
void mc_reset_params() { g = MaskTuning{}; }
int mc_num_channels() { return bank().channels(); }
void mc_channel_freqs(double* out) { for (int i = 0; i < bank().channels(); ++i) out[i] = bank().fc(i); }
void mc_channel_constants(double* eThrqDb, double* kDbOut) {
    for (int i = 0; i < bank().channels(); ++i) {
        eThrqDb[i] = 10.0 * std::log10(bank().law(i).eThrq);
        kDbOut[i] = 10.0 * std::log10(bank().law(i).K);
    }
}
double mc_ome_db(double f) { return omeDb(f); }

// steady-state loudness (diotic) of free-field components; E (dB) and N' (sone/Cam, monaural) per channel
double mc_steady_loudness(const double* f, const double* db, int n, double* eDb, double* nSpec) {
    std::vector<Component> c; freeFieldToCochlea(f, db, nullptr, n, c);
    double E[kMaxChannels], N[kMaxChannels];
    const double s = steadyLoudness(bank(), g, c, E, N);
    for (int i = 0; i < bank().channels(); ++i) { if (eDb) eDb[i] = powToDb(E[i]); if (nSpec) nSpec[i] = N[i]; }
    return s;
}

// steady-state masking of a target by a masker; maskerTonality applies to all masker components (0..1).
// out per channel: [0] margin dB, [1] threshold dB, [2] N' alone, [3] N' partial, [4] target E dB, [5] masker E dB
// totals: [0] loudness alone, [1] partial loudness (diotic sone)
void mc_steady_masking(const double* tf, const double* tdb, int tn, const double* mf, const double* mdb, int mn,
                       double maskerTonality, double* outCh, double* totals) {
    auto& b = bank(); const int nch = b.channels();
    std::vector<Component> ct, cm;
    freeFieldToCochlea(tf, tdb, nullptr, tn, ct);
    freeFieldToCochlea(mf, mdb, nullptr, mn, cm);
    double eT[kMaxChannels], eM[kMaxChannels];
    b.excite(ct.data(), int(ct.size()), eT, nullptr);
    b.excite(cm.data(), int(cm.size()), eM, nullptr);
    double la = 0, lp = 0;
    for (int i = 0; i < nch; ++i) {
        const auto& law = b.law(i);
        const double kt = law.K * dbToPow(-maskerTonality * g.tonalOffsetDb);
        const double thr = kt * eM[i] + law.eThrq;
        const double det = kt * eM[i] + law.eThrq * dbToPow(-g.dioticDetectionDb);   // diotic detection threshold
        const double nA = law.specific(eT[i], g), nP = law.partial(eT[i], eM[i], thr, g);
        double* o = outCh + 6 * i;
        o[0] = powToDb(eT[i], -200) - powToDb(det, -200); o[1] = powToDb(det); o[2] = nA; o[3] = nP;
        o[4] = powToDb(eT[i]); o[5] = powToDb(eM[i]);
        la += nA * b.loudWeight(i); lp += nP * b.loudWeight(i);
    }
    totals[0] = 2 * la; totals[1] = 2 * lp;
}

double mc_phon_from_sone(double s) {
    static PhonTable t; static std::string key;
    const std::string k = std::to_string(g.C) + std::to_string(g.camStep);
    if (k != key) { t.init(bank(), g); key = k; }
    return t.phonFromSone(s);
}

int mc_hop(double fs) { return std::max(1, int(std::lround(fs * g.hopMs / 1000.0))); }

// Time-domain run. Per frame and channel (float, layout [frame][field][channel], 9 fields): target dB, masker dB,
// threshold dB, margin dB, N' alone (short-term), N' partial (short-term), loss dB, masker tonality, target tonality.
// Totals (double, [frame][12]): time s, loud alone, loud partial, STL alone, STL partial, LTL alone, LTL partial,
// phon alone, phon partial, loss %, loss phon, target level dB SPL.
int mc_run(double fs, const float* target, const float* masker, int n, double earFactor, int maxFrames,
           float* outCh, double* outTot) {
    MaskTuning t = g;
    ExcitationAnalyzer at, am; at.prepare(fs, t); am.prepare(fs, t);
    MaskingEvaluator ev; ev.prepare(t, fs, at.hopSamples(), earFactor);
    const int nch = ev.bank().channels();
    std::vector<AnalysisFrame> ft(64), fm(64);
    EvalFrame ef;
    std::vector<float> tonT(size_t(maxFrames + ev.lookaheadFrames() + 8) * size_t(nch), 0.0f);
    std::vector<double> lvl(size_t(maxFrames + ev.lookaheadFrames() + 8), -100.0);
    int frames = 0, pushed = 0;
    const int blk = 512;
    // feed past the end so that the lookahead / centre delay is flushed
    const int tail = at.centreDelaySamples() + (ev.lookaheadFrames() + 2) * at.hopSamples();
    std::vector<float> zeros(size_t(blk), 0.0f);
    for (int pos = 0; pos < n + tail; pos += blk) {
        const int len = blk;
        const float* xt = pos < n ? target + pos : zeros.data();
        const float* xm = masker ? (pos < n ? masker + pos : zeros.data()) : zeros.data();
        std::vector<float> bt(size_t(len), 0.0f), bm(size_t(len), 0.0f);
        const int valid = std::max(0, std::min(len, n - pos));
        std::memcpy(bt.data(), xt, sizeof(float) * size_t(pos < n ? valid : 0));
        if (masker) std::memcpy(bm.data(), xm, sizeof(float) * size_t(pos < n ? valid : 0));
        const int k1 = at.process(bt.data(), len, ft.data(), int(ft.size()));
        const int k2 = am.process(bm.data(), len, fm.data(), int(fm.size()));
        for (int k = 0; k < std::min(k1, k2); ++k) {
            if (pushed < int(lvl.size())) {
                lvl[size_t(pushed)] = ft[size_t(k)].levelDb;
                for (int i = 0; i < nch; ++i) tonT[size_t(pushed) * size_t(nch) + size_t(i)] = ft[size_t(k)].tonality[i];
            }
            const AnalysisFrame* mp = &fm[size_t(k)];
            const bool ok = ev.push(ft[size_t(k)], &mp, masker ? 1 : 0, ef);
            ++pushed;
            if (!ok) continue;
            if (ef.pos >= n || frames >= maxFrames) continue;
            float* o = outCh + size_t(frames) * 9 * size_t(nch);
            for (int i = 0; i < nch; ++i) {
                o[0 * nch + i] = ef.targetDb[i]; o[1 * nch + i] = ef.maskerDb[i]; o[2 * nch + i] = ef.thresholdDb[i];
                o[3 * nch + i] = ef.marginDb[i]; o[4 * nch + i] = ef.nAlone[i]; o[5 * nch + i] = ef.nPartial[i];
                o[6 * nch + i] = ef.lossDb[i]; o[7 * nch + i] = ef.maskerTonality[i];
                o[8 * nch + i] = tonT[size_t(frames) * size_t(nch) + size_t(i)];
            }
            double* q = outTot + size_t(frames) * 12;
            q[0] = double(ef.pos) / fs; q[1] = ef.loudAlone; q[2] = ef.loudPartial; q[3] = ef.stlAlone;
            q[4] = ef.stlPartial; q[5] = ef.ltlAlone; q[6] = ef.ltlPartial; q[7] = ef.phonAlone; q[8] = ef.phonPartial;
            q[9] = ef.lossPercent; q[10] = ef.lossPhon; q[11] = lvl[size_t(frames)];
            ++frames;
        }
    }
    return frames;
}

// Bark comparison model: steady loudness (calibrated: 1 kHz, 40 dB = 1 sone) and excitation (dB) per Bark channel
int mc_bark_channels() { BarkBank b; b.init(g, 24000); return b.channels(); }
double mc_bark_loudness(const double* f, const double* db, int n, double* eDb, double* zOut) {
    BarkBank b; b.init(g, 24000);
    auto raw = [&](const double* ff, const double* dd, int nn, double* e, double* z) {
        std::vector<Component> c; freeFieldToCochlea(ff, dd, nullptr, nn, c);
        double E[kMaxBark]; b.excite(c.data(), int(c.size()), E);
        double s = 0;
        for (int i = 0; i < b.channels(); ++i) { s += b.specific(i, E[i]) * b.step(); if (e) e[i] = E[i]; if (z) z[i] = b.zc(i); }
        return s;
    };
    const double f1 = 1000, l40 = 40;
    const double cal = raw(&f1, &l40, 1, nullptr, nullptr);
    return raw(f, db, n, eDb, zOut) / cal;
}

} // extern "C"
