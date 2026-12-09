#!/usr/bin/env python3
"""Align verification on real speech (behaviour targets A4, A5, A12, A13 in Align/docs/behavior_targets.md).

Needs: build/Align/align-cli, the corpus (tools/align/fetch_align_corpus.py), numpy, soundfile.
Usage: python3 tools/align/verify_align.py [--cli build/Align/align-cli] [--cases knownwarp,takes,distortion,perf]
Writes tools/align/results.json and prints a summary table.
"""
import argparse, json, pathlib, subprocess, tempfile, time
import numpy as np
import soundfile as sf

ROOT = pathlib.Path(__file__).resolve().parent
CORPUS = ROOT / "corpus"
FS = 48000
VCTK = ["003", "008", "011", "016", "019", "021", "022", "023", "024"]


def run(cli, *args):
    r = subprocess.run([str(cli), *map(str, args), "--quiet"] if args[0] != "render" else [str(cli), *map(str, args)],
                       capture_output=True, text=True)
    if r.returncode: raise RuntimeError(r.stderr)
    return r.stdout


def read(p):
    x, fs = sf.read(p, always_2d=True, dtype="float64")
    assert fs == FS, (p, fs)
    return x.mean(axis=1)


def frame_db(x, hop=240, win=1536):
    n = len(x) // hop
    pad = np.pad(x, (win // 2, win))
    e = np.array([np.mean(pad[i * hop:i * hop + win] ** 2) for i in range(n)])
    return 10 * np.log10(e + 1e-12)


def voiced_mask(x, hop=240):
    db = frame_db(x, hop)
    return db > np.percentile(db, 95) - 30


def smooth_offsets_ms(rng, seconds, amp, corr=0.6):
    """same construction as the C++ tests: cosine interpolation between random knots every corr s, 1 value per ms"""
    n = int(seconds * 1000) + 1; step = int(corr * 1000)
    knots = rng.uniform(-amp, amp, n // step + 3)
    i = np.arange(n); k = i // step; f = (i % step) / step; w = 0.5 - 0.5 * np.cos(np.pi * f)
    return (1 - w) * knots[k] + w * knots[k + 1]


def write_map(path, out_s, in_s):
    np.savetxt(path, np.c_[out_s, in_s], delimiter=",", header="out_s,in_s", fmt="%.6f")


def load_map(path):
    d = np.loadtxt(path, delimiter=",", skiprows=1)
    return d[:, 0], d[:, 1]


def make_known_warp(cli, src, td, seed, amp=80.0, cents=None, gain_db=-6.0):
    """dub = source with a known smooth time warp (+-amp ms), a pitch offset (resampling + PV) and a level change.
    Returns (dub path, truth offset per ms of guide time)."""
    rng = np.random.default_rng(seed)
    x = read(src); secs = len(x) / FS
    off = smooth_offsets_ms(rng, secs, amp)
    cents = rng.uniform(-25, 25) if cents is None else cents
    p = 2 ** (cents / 1200)
    # pitch: resample by p (pitch x p, duration / p) ...
    t = np.arange(int(len(x) / p)) * p
    r = np.interp(t, np.arange(len(x)), x) * 10 ** (gain_db / 20)
    sf.write(td / "res.wav", r.astype(np.float32), FS, subtype="FLOAT")
    # ... then the phase vocoder renders dub time u from resampled time G^-1(u) / p (duration and timing restored)
    g = np.arange(len(off)) / 1000.0
    u = g + off / 1000.0
    uu = np.arange(0, u[-1], 0.001)
    ginv = np.interp(uu, u, g)
    write_map(td / "inv.csv", uu, ginv / p)
    run(cli, "render", "--in", td / "res.wav", "--map", td / "inv.csv", "--out", td / "dub.wav", "--frames", len(x), "--pv")   # exact timing (ground truth)
    # light noise floor (-55 dB re full scale)
    d = read(td / "dub.wav") + 10 ** (-55 / 20) * rng.standard_normal(len(x)) * 0.3
    sf.write(td / "dub.wav", d.astype(np.float32), FS, subtype="FLOAT")
    return td / "dub.wav", off, cents


def case_knownwarp(cli, res, names=("libri_f1", "libri_m1", "libri_f2"), key="knownwarp"):
    rows = []
    for k, name in enumerate(names):
        for seed in range(2):
            with tempfile.TemporaryDirectory() as td:
                td = pathlib.Path(td); src = CORPUS / f"{name}.wav"
                dub, off, cents = make_known_warp(cli, src, td, 100 * k + seed)
                run(cli, "--guide", src, "--map-csv", td / "map.csv", "--no-render", "--flex", 70, dub)
                gs, ds = load_map(td / "map.csv")
                vm = voiced_mask(read(src)); m = min(len(gs), len(vm)); vm = vm[:m]
                est = (ds - gs)[:m] * 1000
                truth = off[np.minimum((gs[:m] * 1000).astype(int), len(off) - 1)]
                e = np.abs(est - truth)[vm]
                before = np.abs(truth)[vm]
                rows.append({"case": f"{name}/seed{seed}", "cents": round(float(cents), 1), "median_ms": float(np.median(e)),
                             "p95_ms": float(np.percentile(e, 95)), "before_median_ms": float(np.median(before))})
    med = float(np.median([r["median_ms"] for r in rows])); p95 = float(np.max([r["p95_ms"] for r in rows]))
    res[key] = {"rows": rows, "worst_median_ms": max(r["median_ms"] for r in rows), "worst_p95_ms": p95,
                        "pass": all(r["median_ms"] < 10 and r["p95_ms"] < 25 for r in rows)}


def case_singing(cli, res):
    names = [f"ccm_singing_{c}" for c in "abcd" if (CORPUS / f"ccm_singing_{c}.wav").exists()]
    if not names: res["knownwarp_singing"] = {"skipped": "no ccMixter files (fetch_align_corpus.py)", "pass": True}; return
    case_knownwarp(cli, res, names, "knownwarp_singing")


def onsets(x, hop=240):
    """independent onset detector (not aligncore's): log-energy rise in 4 bands, peak picking, 50 ms spacing"""
    win = 1024; n = len(x) // hop
    pad = np.pad(x, (win // 2, win)); w = np.hanning(win)
    fr = np.stack([pad[i * hop:i * hop + win] * w for i in range(n)])
    S = np.abs(np.fft.rfft(fr, axis=1)) ** 2
    f = np.fft.rfftfreq(win, 1 / FS)
    bands = [(100, 500), (500, 1500), (1500, 4000), (4000, 8000)]
    E = np.stack([10 * np.log10(S[:, (f >= a) & (f < b)].sum(axis=1) + 1e-10) for a, b in bands], axis=1)
    E = np.maximum(E, E.max(axis=0) - 50)
    flux = np.maximum(0, E[2:] - E[:-2]).sum(axis=1)
    flux = np.r_[0, flux, 0]
    db = frame_db(x, hop)[:n]; loud = np.percentile(db, 95)
    thr = np.percentile(flux, 90)
    out, last = [], -100
    for i in range(1, n - 1):
        if flux[i] > thr and flux[i] >= flux[i - 1] and flux[i] >= flux[i + 1] and db[min(n - 1, i + 4)] > loud - 30:
            if i - last >= 10: out.append(i * hop / FS); last = i
            elif flux[i] > flux[int(round(out[-1] * FS / hop))]: out[-1] = i * hop / FS; last = i
    return np.array(out)


def onset_error(go, do, tol=0.06):
    if len(go) == 0 or len(do) == 0: return np.array([]), 0.0
    d = np.array([np.min(np.abs(do - t)) for t in go])
    return d[d < tol] * 1000, float(np.mean(d < tol))


def trim(x, margin=0.1):
    db = frame_db(x); act = np.where(db > db.max() - 40)[0]
    a = max(0, act[0] * 240 - int(margin * FS)); b = min(len(x), act[-1] * 240 + int(margin * FS))
    return x[a:b]


def case_takes(cli, res):
    rows = []
    for s in VCTK:
        for gspk, dspk in (("p225", "p228"), ("p228", "p225")):
            with tempfile.TemporaryDirectory() as td:
                td = pathlib.Path(td)
                g = trim(read(CORPUS / f"vctk_{gspk}_{s}.wav")); d = trim(read(CORPUS / f"vctk_{dspk}_{s}.wav"))
                sf.write(td / "g.wav", g.astype(np.float32), FS, subtype="FLOAT"); sf.write(td / "d.wav", d.astype(np.float32), FS, subtype="FLOAT")
                run(cli, "--guide", td / "g.wav", "--out", td / "a.wav", "--flex", 100, "--max-shift", 1000, td / "d.wav")
                a = read(td / "a.wav")
                go = onsets(g)
                eb, mb = onset_error(go, onsets(d)); ea, ma = onset_error(go, onsets(a))
                rows.append({"case": f"{s} {gspk}<-{dspk}", "guide_onsets": len(go),
                             "before_median_ms": float(np.median(eb)) if len(eb) else None, "before_matched": round(mb, 2),
                             "after_median_ms": float(np.median(ea)) if len(ea) else None, "after_matched": round(ma, 2),
                             "len_ratio": round(len(d) / len(g), 2)})
    allerr = [r["after_median_ms"] for r in rows if r["after_median_ms"] is not None]
    res["takes"] = {"rows": rows, "median_of_medians_ms": float(np.median(allerr)),
                    "mean_matched_after": float(np.mean([r["after_matched"] for r in rows])),
                    "mean_matched_before": float(np.mean([r["before_matched"] for r in rows])),
                    "pass": float(np.median(allerr)) < 20}


def case_distortion(cli, res):
    """Stretch by a constant rate and compare each output frame with the original frame at the corresponding position.
    Primary measure: log-spectral distance of 40 mel bands (spectral envelope, 50 Hz - 8 kHz). The full-resolution LSD is
    also reported, with its floor: the original against itself shifted by 2.5 ms (half an analysis hop) already gives
    ~3 dB, because the fine structure of speech changes within milliseconds. Rate 1 must give 0 dB.
    The renderer keeps the voice untouched and only splices, so its timing may differ from the exact map by up to the hold
    tolerance (12 ms): the pass criterion is the timbre measure that allows +-10 ms ("mel_lsd_lag_median_db"); the
    measure at the exact position is reported as well."""
    x = read(CORPUS / "libri_f1.wav")[: 10 * FS]
    win, hop = 2048, 512
    w = np.hanning(win); f = np.fft.rfftfreq(win, 1 / FS); sel = (f > 50) & (f < 8000)
    mel = lambda h: 2595 * np.log10(1 + h / 700)
    ehz = 700 * (10 ** (np.linspace(mel(50), mel(8000), 42) / 2595) - 1)
    bidx = [(f >= ehz[k]) & (f < ehz[k + 2]) for k in range(40)]
    thr = 10 * np.log10((x ** 2).max() * win) - 45

    def melv(s):
        A = np.abs(np.fft.rfft(s * w)) ** 2
        return 10 * np.log10(np.array([A[m].sum() for m in bidx]) + 1e-10)

    def measure_lag(y, rate):
        env = []
        for i in range(2, len(y) // hop - 6):
            a = y[i * hop:i * hop + win]; c = int(round((i * hop + win / 2) * rate - win / 2))
            if c - 480 < 0 or c + 480 + win > len(x): continue
            if 10 * np.log10((np.abs(np.fft.rfft(x[c:c + win] * w)) ** 2).sum() + 1e-12) < thr: continue
            A = melv(a)
            env.append(min(np.sqrt(np.mean((A - melv(x[c + s:c + s + win])) ** 2)) for s in range(-480, 481, 120)))
        return float(np.median(env)), float(np.percentile(env, 90))

    def measure(y, rate, shift=0):
        fine, env = [], []
        for i in range(2, len(y) // hop - 6):
            a = y[i * hop:i * hop + win]; c = int(round((i * hop + win / 2) * rate - win / 2)) + shift; b = x[c:c + win]
            if len(b) < win or c < 0: break
            A = np.abs(np.fft.rfft(a * w)) ** 2; B = np.abs(np.fft.rfft(b * w)) ** 2
            if 10 * np.log10(B.sum() + 1e-12) < thr: continue
            fine.append(np.sqrt(np.mean((10 * np.log10(A[sel] + 1e-10) - 10 * np.log10(B[sel] + 1e-10)) ** 2)))
            Ab = np.array([A[m].sum() for m in bidx]); Bb = np.array([B[m].sum() for m in bidx])
            env.append(np.sqrt(np.mean((10 * np.log10(Ab + 1e-10) - 10 * np.log10(Bb + 1e-10)) ** 2)))
        return float(np.median(env)), float(np.percentile(env, 90)), float(np.median(fine))

    base = measure(x, 1.0, 120)
    rows = [{"rate": "original shifted 2.5 ms (floor)", "mel_lsd_median_db": base[0], "mel_lsd_p90_db": base[1], "fine_lsd_median_db": base[2]}]
    for rate in (0.8, 0.9, 1.0, 1.1, 1.25):
        with tempfile.TemporaryDirectory() as td:
            td = pathlib.Path(td)
            sf.write(td / "x.wav", x.astype(np.float32), FS, subtype="FLOAT")
            outn = int(len(x) / rate) - FS // 10
            u = np.arange(0, outn / FS + 0.01, 0.001)
            write_map(td / "m.csv", u, u * rate)
            run(cli, "render", "--in", td / "x.wav", "--map", td / "m.csv", "--out", td / "y.wav", "--frames", outn)
            y = read(td / "y.wav"); m = measure(y, rate); ml = measure_lag(y, rate)
            rows.append({"rate": rate, "mel_lsd_median_db": m[0], "mel_lsd_p90_db": m[1], "fine_lsd_median_db": m[2],
                         "mel_lsd_lag_median_db": ml[0], "mel_lsd_lag_p90_db": ml[1]})
    res["distortion"] = {"rows": rows, "pass": all(r.get("mel_lsd_lag_median_db", 0.0) < 2.0 for r in rows)}


def case_perf(cli, res):
    parts = [read(CORPUS / f"{n}.wav") for n in ("libri_f1", "libri_m1", "libri_f2")]
    x = np.concatenate(parts * 5)[: 180 * FS]
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        sf.write(td / "g.wav", x.astype(np.float32), FS, subtype="FLOAT")
        rng = np.random.default_rng(7); off = smooth_offsets_ms(rng, 180, 60)
        d = np.interp(np.arange(len(x)) / FS - np.interp(np.arange(len(x)) / FS, np.arange(len(off)) / 1000, off) / 1000,
                      np.arange(len(x)) / FS, x)   # varispeed warp (perf only)
        sf.write(td / "d.wav", d.astype(np.float32), FS, subtype="FLOAT")
        t0 = time.time()
        out = json.loads(run(cli, "--guide", td / "g.wav", "--out", td / "a.wav", td / "d.wav"))
        wall = time.time() - t0
    res["perf"] = {"seconds_audio": 180, "wall_s": round(wall, 2), "guide_analysis_s": out[0]["guide_analysis_s"],
                   "dub_analysis_dtw_s": out[0]["analysis_s"], "render_s": out[0]["render_s"], "multiscale": out[0]["multiscale"],
                   "machine": "Linux container (4 vCPU); Apple Silicon figure: to be measured on the user's Mac"}


def load_pitch(path):
    d = np.loadtxt(path, delimiter=",", skiprows=1)
    return d[:, 1], d[:, 2], d[:, 3]


def case_pitch(cli, res):
    """C1/C2 on real speech: two speakers, same sentence. Output pitch is measured by aligning the output to the guide
    again (Flexibility 100 %) and reading the dub pitch from --pitch-csv (same tracker as the guide)."""
    rows = []
    for s in VCTK[:6]:
        with tempfile.TemporaryDirectory() as td:
            td = pathlib.Path(td)
            g = trim(read(CORPUS / f"vctk_p225_{s}.wav")); d = trim(read(CORPUS / f"vctk_p228_{s}.wav"))
            sf.write(td / "g.wav", g.astype(np.float32), FS, subtype="FLOAT"); sf.write(td / "d.wav", d.astype(np.float32), FS, subtype="FLOAT")
            row = {"case": s}
            for mode in ("contour", "notes"):
                run(cli, "--guide", td / "g.wav", "--out", td / "a.wav", "--flex", 100, "--max-shift", 1000, "--pitch", mode, "--pitch-range", 1200, "--pitch-csv", td / "p.csv", td / "d.wav")
                gc, dc, corr = load_pitch(td / "p.csv")
                run(cli, "--guide", td / "g.wav", "--no-render", "--flex", 100, "--max-shift", 100, "--pitch", "contour", "--pitch-csv", td / "q.csv", td / "a.wav")
                _, oc, _ = load_pitch(td / "q.csv")
                n = min(len(gc), len(dc), len(oc)); v = (gc[:n] > 0) & (dc[:n] > 0) & (oc[:n] > 0)
                before = np.abs(gc[:n] - dc[:n])[v]; after = np.abs(gc[:n] - oc[:n])[v]
                row[mode] = {"before_median_ct": float(np.median(before)), "after_median_ct": float(np.median(after)), "frames": int(v.sum())}
            rows.append(row)
    res["pitch"] = {"rows": rows, "contour_median_of_medians_ct": float(np.median([r["contour"]["after_median_ct"] for r in rows])),
                    "pass": float(np.median([r["contour"]["after_median_ct"] for r in rows])) < 10}


def case_pitch_singing(cli, res):
    """Pitch on real singing (ccMixter): the dub is the same performance with a known pitch offset (+-30..90 ct) and time warp;
    after alignment (Contour) its pitch must match the guide again."""
    # ccm_singing_a is left out: its excerpt is tracked at the 55 Hz lower limit of the tracker (bass / drone, no clear voice)
    names = [f"ccm_singing_{c}" for c in "bcd" if (CORPUS / f"ccm_singing_{c}.wav").exists()]
    if not names: res["pitch_singing"] = {"skipped": "no ccMixter files", "pass": True}; return
    rows = []
    for k, name in enumerate(names):
        for j, cents in enumerate((60.0, -90.0)):
            with tempfile.TemporaryDirectory() as td:
                td = pathlib.Path(td); src = CORPUS / f"{name}.wav"
                dub, _, _ = make_known_warp(cli, src, td, 300 + 10 * k + j, amp=40.0, cents=cents)
                row = {"case": f"{name}/{cents:+.0f}ct"}
                for mode in ("contour", "notes"):
                    run(cli, "--guide", src, "--out", td / "a.wav", "--flex", 100, "--max-shift", 200, "--pitch", mode, "--pitch-range", 300,
                        "--pitch-csv", td / "p.csv", dub)
                    gc, dc, _ = load_pitch(td / "p.csv")
                    run(cli, "--guide", src, "--no-render", "--flex", 100, "--max-shift", 100, "--pitch", "contour", "--pitch-csv", td / "q.csv", td / "a.wav")
                    _, oc, _ = load_pitch(td / "q.csv")
                    n = min(len(gc), len(dc), len(oc)); v = (gc[:n] > 0) & (dc[:n] > 0) & (oc[:n] > 0)
                    row[mode] = {"before_median_ct": float(np.median(np.abs(gc[:n] - dc[:n])[v])),
                                 "after_median_ct": float(np.median(np.abs(gc[:n] - oc[:n])[v])), "frames": int(v.sum())}
                rows.append(row)
    med = float(np.median([r["contour"]["after_median_ct"] for r in rows]))
    res["pitch_singing"] = {"rows": rows, "contour_median_of_medians_ct": med, "pass": med < 10}


def case_level(cli, res):
    rows = []
    for s in VCTK[:6]:
        with tempfile.TemporaryDirectory() as td:
            td = pathlib.Path(td)
            g = trim(read(CORPUS / f"vctk_p225_{s}.wav")); d = trim(read(CORPUS / f"vctk_p228_{s}.wav")) * 0.4
            sf.write(td / "g.wav", g.astype(np.float32), FS, subtype="FLOAT"); sf.write(td / "d.wav", d.astype(np.float32), FS, subtype="FLOAT")
            row = {"case": s}
            for lvl in (0, 100):
                run(cli, "--guide", td / "g.wav", "--out", td / "a.wav", "--flex", 100, "--max-shift", 1000, "--level", lvl, td / "d.wav")
                a = read(td / "a.wav")
                win = int(0.03 * FS); hop = 240
                def rms(x): return np.array([10 * np.log10(np.mean(x[max(0, i * hop - win // 2): i * hop + win // 2] ** 2) + 1e-14) for i in range(len(x) // hop)])
                gl, al = rms(g), rms(a); n = min(len(gl), len(al))
                v = (gl[:n] > gl.max() - 35) & (al[:n] > al.max() - 45)
                row[f"level{lvl}_median_db"] = float(np.median(np.abs(gl[:n] - al[:n])[v]))
            rows.append(row)
    res["level"] = {"rows": rows, "median_match100_db": float(np.median([r["level100_median_db"] for r in rows]))}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", default=str(ROOT.parents[1] / "build" / "Align" / "align-cli"))
    ap.add_argument("--cases", default="knownwarp,takes,distortion,perf,pitch,level")
    o = ap.parse_args()
    res = json.loads((ROOT / "results.json").read_text()) if (ROOT / "results.json").exists() else {}   # merge with earlier cases
    for c in o.cases.split(","):
        t = time.time(); globals()["case_" + c](o.cli, res); print(f"{c}: done in {time.time() - t:.1f} s")
    (ROOT / "results.json").write_text(json.dumps(res, indent=1))
    print(json.dumps({k: {kk: vv for kk, vv in v.items() if kk != "rows"} for k, v in res.items()}, indent=1))


if __name__ == "__main__":
    main()
