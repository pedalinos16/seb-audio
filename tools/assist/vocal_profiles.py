#!/usr/bin/env python3
"""Derive the vocal tonal-balance profiles of the PEQ Mixing Assist from real a cappella tracks (statistics only).

Input: the tracks fetched by tools/assist/fetch_ccmixter.py (manifest.json in the cache; audio never in the repository).
For each track, build/peq_assist_cli --ltas measures the gated long-term spectrum (LTAS) per 1/24-octave band exactly
as the plug-in does (pink noise = flat). The 1-octave smoothing of the analysis (S1) is then fitted with the profile
model of Source/assist/MixAssist.cpp (10 anchors 31.5 Hz ... 16 kHz, linear in log frequency between them) by least
squares; each track's anchors are referred to the median of its S1 over 100 Hz - 10 kHz (the overall level does not
matter). Per group (male / female / backing) the profile is the MEDIAN over the tracks of the "derive" half, with the
interquartile range (IQR) as the measure of what is normal. Tracks whose bandwidth (mp3 low-pass) ends below 17 kHz
do not vote for the 16 kHz anchor (and not for 8 kHz below 10 kHz).

It also replays the broad-region rules of MixAssist.cpp (D, Dl, region thresholds) on every clean track with the
derived profile and prints how often each rule would fire on unprocessed, finished vocals - the check for the
thresholds (cutAt / boostAt, kLocalBumpDb, kClearExcessDb).

  python3 tools/assist/vocal_profiles.py [--cli build/peq_assist_cli] [--cache ~/.cache/sebaudio-assist/ccmixter]
                                         [--split derive|check|all] [--json out.json]
"""
import argparse, json, os, subprocess, sys, tempfile
import numpy as np

ANCHORS = np.array([31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000], dtype=float)
CURRENT = {  # kProfiles before this derivation (for the comparison)
    "male": [-30, -14, -3, 0, 0, -2, -4, -7, -12, -22],
    "female": [-34, -24, -10, -2, 0, -1, -3, -6, -11, -20],
    "backing": [-36, -24, -10, -3, 0, -2, -4, -7, -12, -22],
}
REGIONS = [  # title, lo, hi, cutAt, boostAt (as in MixAssist.cpp)
    ("Muddy", 150, 450, 3.0, -99.0), ("Boxy", 450, 1100, 3.0, -99.0),
    ("Harsh", 2000, 5000, 2.5, -4.0), ("Sibilance", 5000, 10000, 3.0, -99.0)]
LOCAL_BUMP, CLEAR_EXCESS = 2.0, 1.5


def load_mono48(path, max_s):
    import soundfile as sf
    from scipy.signal import resample_poly
    try:
        x, fs = sf.read(path, dtype="float32", always_2d=True)
    except Exception:   # decoder fallback
        out = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-ac", "1", "-ar", "48000", "-f", "f32le", "-"],
                             check=True, capture_output=True).stdout
        return np.frombuffer(out, dtype=np.float32)[: int(max_s * 48000)], 48000
    x = x.mean(axis=1)
    x = x[: int(max_s * fs)]
    if fs != 48000:
        from math import gcd
        g = gcd(int(fs), 48000); x = resample_poly(x, 48000 // g, int(fs) // g).astype(np.float32)
    return x, 48000


def measure(cli, cache, e, max_s):
    out = os.path.join(cache, "ltas_" + e["file"] + ".json")
    if os.path.exists(out):
        return json.load(open(out))
    x, fs = load_mono48(os.path.join(cache, e["file"]), max_s)
    with tempfile.NamedTemporaryFile(suffix=".f32", delete=False) as f:
        x.astype(np.float32).tofile(f); name = f.name
    try:
        r = json.loads(subprocess.run([cli, "--ltas", name, str(fs)], check=True, capture_output=True, text=True).stdout)
    finally:
        os.unlink(name)
    json.dump(r, open(out, "w"))
    return r


def smooth(L, half):   # power mean over +-half bands (smoothDb in MixAssist.cpp)
    p = 10 ** (np.asarray(L) / 10); n = len(p); o = np.empty(n)
    for i in range(n):
        o[i] = 10 * np.log10(max(1e-30, p[max(0, i - half): min(n, i + half + 1)].mean()))
    return o


def basis(fc):
    """interpolation weights of the 10 anchors per band (same clamped log interpolation as the plug-in)"""
    B = np.zeros((len(fc), 10))
    for k, f in enumerate(fc):
        i = 0
        while i < 8 and f > ANCHORS[i + 1]: i += 1
        t = np.clip(np.log2(f / ANCHORS[i]) / np.log2(ANCHORS[i + 1] / ANCHORS[i]), 0, 1)
        B[k, i] += 1 - t; B[k, i + 1] += t
    return B


def bandwidth(fc, L):
    """top of the recording: highest band within 30 dB of the 2 - 8 kHz level (mp3 low-pass shows as a cliff)"""
    ref = np.median(L[(fc >= 2000) & (fc <= 8000)])
    ok = np.where(L >= ref - 30)[0]
    return float(fc[ok.max()]) if len(ok) else 0.0


def anchors_of(r):
    fc = np.array(r["centres"]); L = np.array(r["ltasDb"]); S1 = smooth(L, 12)
    bw = bandwidth(fc, L)
    top = min(16000.0, bw / 2 ** (1 / 6))     # the 1-octave smoothing reaches half an octave above a band
    sel = (fc >= ANCHORS[0]) & (fc <= top)
    B = basis(fc)
    use = np.ones(10, bool)
    if bw < 17000: use[9] = False
    if bw < 10000: use[8] = False
    a = np.full(10, np.nan)
    sol, *_ = np.linalg.lstsq(B[sel][:, use], S1[sel], rcond=None)
    a[use] = sol
    a -= np.median(S1[(fc >= 100) & (fc <= 10000)])
    return a, bw


def region_hits(r, prof, cut_shift=0.0, local_bump=LOCAL_BUMP, clear_excess=CLEAR_EXCESS, add_db=None):
    """replay rule 3 of MixAssist.cpp (broad regions) with profile prof; returns {title: ('cut'|'boost', D)}.
    add_db: optional dB curve per band added to the LTAS (a linear EQ problem changes the LTAS by exactly |H|^2)."""
    fc = np.array(r["centres"]); L = np.array(r["ltasDb"]); nb = len(fc)
    if add_db is not None: L = L + add_db
    S1 = smooth(L, 12)
    T = basis(fc) @ np.asarray(prof, float)
    band = lambda f: int(np.clip(round(np.log2(f / 20.0) * 24), 0, nb - 1))
    rng = slice(band(100), band(10000) + 1)
    D = S1 - T; D -= np.median(D[rng])
    Dl = np.zeros(nb)
    for b in range(nb):
        k = np.array([k for k in range(b - 48, b + 49) if 0 <= k < nb and abs(k - b) >= 18])
        if len(k) < 8: continue
        A = np.vstack([k - b, np.ones(len(k))]).T
        slope, icpt = np.linalg.lstsq(A, D[k], rcond=None)[0]
        Dl[b] = D[b] - icpt
    hits = {}
    for title, lo, hi, cutAt, boostAt in REGIONS:
        cutAt += cut_shift
        a, z = band(lo), band(hi)
        if fc[z] < hi * 0.9: continue
        seg = range(a, z + 1)
        bu = max(seg, key=lambda b: Dl[b]); di = min(seg, key=lambda b: Dl[b]); hb = max(seg, key=lambda b: D[b])
        bump = Dl[bu] >= local_bump and D[bu] >= cutAt
        cut = bump or D[hb] >= cutAt + clear_excess
        boost = not cut and Dl[di] <= -local_bump and D[di] <= boostAt
        if cut: hits[title] = ("cut", float(D[bu] if bump else D[hb]))
        elif boost: hits[title] = ("boost", float(D[di]))
    return hits, float(np.median(np.abs(D[rng])))


def air_mean(r, prof, add_db=None):
    """rule 4 of MixAssist.cpp: mean D over 10 - 16 kHz (None when the recording has no top octave)"""
    fc = np.array(r["centres"]); L = np.array(r["ltasDb"]); nb = len(fc)
    if add_db is not None: L = L + add_db
    if fc[-1] < 15000: return None
    S1 = smooth(L, 12); T = basis(fc) @ np.asarray(prof, float)
    band = lambda f: int(np.clip(round(np.log2(f / 20.0) * 24), 0, nb - 1))
    D = S1 - T; D -= np.median(D[band(100): band(10000) + 1])
    return float(np.mean(D[band(10000): band(16000) + 1]))


def shelf_db(fc, f0, g, fs=48000.0, q=0.71):
    """magnitude (dB) of the RBJ high shelf used by eval_real.py ('dull')"""
    A = 10 ** (g / 40); w = 2 * np.pi * f0 / fs; al = np.sin(w) / (2 * q); c = np.cos(w); sq = 2 * np.sqrt(A) * al
    b = np.array([A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq)])
    a = np.array([(A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq])
    z = np.exp(-1j * 2 * np.pi * np.asarray(fc) / fs)
    return 20 * np.log10(np.abs((b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)))


def bell_db(fc, f0, q, g, fs=48000.0):
    """magnitude (dB) of the RBJ peaking filter used by eval_real.py"""
    A = 10 ** (g / 40); w = 2 * np.pi * f0 / fs; al = np.sin(w) / (2 * q); c = np.cos(w)
    b = np.array([1 + al * A, -2 * c, 1 - al * A]); a = np.array([1 + al / A, -2 * c, 1 - al / A])
    z = np.exp(-1j * 2 * np.pi * np.asarray(fc) / fs)
    H = (b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)
    return 20 * np.log10(np.abs(H))


def sweep(rows_by_group, profiles):
    """threshold variants on the derive half: false alarms on the clean tracks vs. hits on +6 dB problems"""
    probs = {"Muddy": (300, 1.0), "Harsh": (3500, 1.2)}
    print("\nthreshold sweep (derive half; clean = broad cuts per track; hit = mud / harsh +6 dB reported as Muddy / Harsh cut)")
    for dc in (-0.5, 0.0, 0.5, 1.0, 1.5):
        for lb in (1.5, 2.0, 2.5):
            for ce in (1.0, 1.5, 2.0, 3.0):
                fa = n = hit = hn = 0
                for g, rows in rows_by_group.items():
                    for e, r, *_ in rows:
                        if e["split"] != "derive": continue
                        h, _ = region_hits(r, profiles[g], dc, lb, ce)
                        fa += sum(1 for k in h.values() if k[0] == "cut"); n += 1
                        for t, (f0, q) in probs.items():
                            h2, _ = region_hits(r, profiles[g], dc, lb, ce, bell_db(r["centres"], f0, q, 6.0))
                            hit += t in h2 and h2[t][0] == "cut"; hn += 1
                mark = "  <- current" if (dc, lb, ce) == (0.0, LOCAL_BUMP, CLEAR_EXCESS) else ""
                print(f"  cutAt{dc:+.1f}  localBump {lb:.1f}  clearExcess {ce:.1f}:  clean {fa / n:.2f} cuts/track, hits {hit}/{hn} ({hit / hn:.0%}){mark}")
    print("\nAir threshold (derive half; clean = share of clean tracks with an Air proposal; hit = 'dull' (-9 dB shelf from 6 kHz) gets Air)")
    for thr in (-4.0, -5.0, -6.0, -7.0, -8.0):
        fa = n = hit = 0
        for g, rows in rows_by_group.items():
            for e, r, *_ in rows:
                if e["split"] != "derive": continue
                m = air_mean(r, profiles[g])
                if m is None: continue
                n += 1; fa += m <= thr
                hit += air_mean(r, profiles[g], shelf_db(r["centres"], 6000, -9.0)) <= thr
        print(f"  air at {thr:+.0f} dB: clean {fa}/{n} ({fa / n:.0%}), hits {hit}/{n} ({hit / n:.0%})" + ("  <- current" if thr == -5.0 else ""))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", default="build/peq_assist_cli")
    ap.add_argument("--cache", default=os.path.expanduser("~/.cache/sebaudio-assist/ccmixter"))
    ap.add_argument("--split", default="derive")
    ap.add_argument("--max-seconds", type=float, default=240.0)
    ap.add_argument("--json", default="")
    ap.add_argument("--sweep", action="store_true", help="also sweep the region thresholds on the derive half")
    a = ap.parse_args()
    man = json.load(open(os.path.join(a.cache, "manifest.json")))["accepted"]
    res, allrows = {}, {}
    for g in ("male", "female", "backing"):
        tracks = [e for e in man if e["group"] == g]
        rows = []
        for e in tracks:
            r = measure(a.cli, a.cache, e, a.max_seconds)
            if r["activeSeconds"] < 10: print(f"  skip {e['file']}: only {r['activeSeconds']:.0f} s active", file=sys.stderr); continue
            an, bw = anchors_of(r)
            rows.append((e, r, an, bw))
        allrows[g] = rows
        der = [x for x in rows if a.split == "all" or x[0]["split"] == a.split]
        A = np.array([x[2] for x in der])
        med = np.nanmedian(A, axis=0); q1, q3 = np.nanpercentile(A, 25, axis=0), np.nanpercentile(A, 75, axis=0)
        shift = np.nanmax(med); med, q1, q3 = med - shift, q1 - shift, q3 - shift
        nvote = np.sum(~np.isnan(A), axis=0)
        prof = np.round(med).astype(int).tolist()
        res[g] = {"n": len(der), "n_votes": nvote.tolist(), "median": med.round(2).tolist(), "iqr": (q3 - q1).round(2).tolist(),
                  "profile": prof, "low_f0": [x[1]["lowF0"] for x in der], "bandwidth": [x[3] for x in der]}
        print(f"\n== {g}: {len(der)} tracks ({a.split}), {len(rows)} measured in total")
        print("anchor Hz     " + " ".join(f"{f:>6.0f}" for f in ANCHORS))
        print("median dB     " + " ".join(f"{v:6.1f}" for v in med))
        print("IQR dB        " + " ".join(f"{v:6.1f}" for v in q3 - q1))
        print("votes         " + " ".join(f"{v:6d}" for v in nvote))
        print("current       " + " ".join(f"{v:6d}" for v in CURRENT[g]))
        lf = [x[1]["lowF0"] for x in der if x[1]["lowF0"] > 0]
        if lf: print(f"lowest note (10th pct of voiced frames): median {np.median(lf):.0f} Hz, range {min(lf):.0f} - {max(lf):.0f} Hz")
        # thresholds: how often the broad-region rules fire on these finished vocals (current vs derived profile)
        for name, p in (("current", CURRENT[g]), ("derived", prof)):
            for sp in ("derive", "check"):
                sub = [x for x in rows if x[0]["split"] == sp]
                if not sub: continue
                cnt, mm = {}, []
                for x in sub:
                    h, m = region_hits(x[1], p); mm.append(m)
                    for t, (kind, d) in h.items(): cnt[f"{t} {kind}"] = cnt.get(f"{t} {kind}", 0) + 1
                fired = sum(cnt.values())
                print(f"  {name:8s} on {sp:6s} half ({len(sub):2d}): mismatch median {np.median(mm):.2f} dB, "
                      f"broad proposals {fired / len(sub):.2f} per track  {dict(sorted(cnt.items()))}")
                res[g][f"{name}_{sp}"] = {"n": len(sub), "mismatch_median": float(np.median(mm)), "broad_per_track": fired / len(sub), "fired": cnt}
    if a.sweep:
        sweep(allrows, {g: res[g]["profile"] for g in res})
    if a.json:
        json.dump(res, open(a.json, "w"), indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
