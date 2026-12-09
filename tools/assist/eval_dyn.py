#!/usr/bin/env python3
"""Sanity check of the dynamics Mixing Assists (Press, Ceiling, Bands) on real recordings.

Runs build/peq_assist_cli --dyn on the ccMixter a cappellas fetched by tools/assist/fetch_ccmixter.py (CHECK half; audio stays in
~/.cache/sebaudio-assist, never in the repository) and on the full mixes of the librosa example data (tools/assist/eval_real.py
fetches them). For every track and plug-in it checks that the proposals are inside the plug-in's parameter ranges, and prints
what the assist measured and proposed. Press: the gain reduction the proposal aims at is reported (should be close to the
profile's target); Ceiling: the loudness gain and the peaks it leaves; Bands: which bands were proposed.

  python3 tools/assist/eval_dyn.py [--cli build/peq_assist_cli] [--cache ~/.cache/sebaudio-assist] [--max-seconds 60]
"""
import argparse, json, os, subprocess, sys, tempfile
import numpy as np
import soundfile as sf

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from eval_real import load_ccmixter, CORPUS   # noqa: E402

LIMITS = {  # parameter id -> (min, max); band parameters are matched without the "bN_" prefix
    "threshold": (-60, 0), "ratio": (1, 100), "knee": (0, 72), "attack": (0.005, 250), "release": (5, 2500), "style": (0, 13),
    "auto_release": (0, 1), "auto_gain": (0, 1), "gain": (0, 30), "ceiling": (-30, 0), "true_peak": (0, 1), "oversampling": (0, 5),
    "dither": (0, 2), "noise_shaping": (0, 2), "on": (0, 1), "lo": (10, 30000), "hi": (10, 30000), "mode": (0, 4), "thresh": (-80, 0),
}
PRESS = ["Lead Vocal", "Backing Vocals", "Speech", "Acoustic Guitar", "Electric Guitar", "Bass", "Drums (bus)", "Piano / Keys", "Synth / Pad", "Full Mix / Bus"]


def dyn(cli, x, fs, plug, src):
    with tempfile.NamedTemporaryFile(suffix=".f32", delete=False) as f:
        x.astype(np.float32).tofile(f); name = f.name
    try:
        return json.loads(subprocess.run([cli, "--dyn", name, str(fs), str(plug), str(src)], check=True, capture_output=True, text=True).stdout)
    finally:
        os.unlink(name)


def check(r, errors, what):
    for p in r["proposals"]:
        for k, v in p["changes"].items():
            key = k.split("_", 1)[1] if k[0] == "b" and k[1].isdigit() else k
            lo, hi = LIMITS[key]
            if not (lo - 1e-6 <= v <= hi + 1e-6) or not np.isfinite(v): errors.append(f"{what}: {k} = {v} outside {lo} .. {hi}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", default="build/peq_assist_cli")
    ap.add_argument("--cache", default=os.path.expanduser("~/.cache/sebaudio-assist"))
    ap.add_argument("--max-seconds", type=float, default=60.0)
    a = ap.parse_args()
    cc = os.path.join(a.cache, "ccmixter"); errors = []
    man = json.load(open(os.path.join(cc, "manifest.json")))["accepted"]
    print("== Press on a cappella vocals (check half): proposed threshold / ratio, gain reduction aimed at on the loud passages (P90)")
    grs, empty = [], 0
    for e in man:
        if e["split"] != "check": continue
        x, fs = load_ccmixter(os.path.join(cc, e["file"]), a.max_seconds)
        src = {"male": 0, "female": 0, "backing": 1}[e["group"]]
        r = dyn(a.cli, x, fs, 0, src); check(r, errors, e["file"])
        t = next((p for p in r["proposals"] if p["title"] == "Threshold and ratio"), None)
        if t is None: empty += 1; print(f"  {e['group']:8s} cc{e['upload_id']}: DR {r['rmsP90'] - r['rmsP10']:4.1f} dB -> nothing to propose"); continue
        thr, ratio = t["changes"]["threshold"], t["changes"]["ratio"]
        gr = (r["rmsP90"] - thr) * (1 - 1 / ratio); grs.append(gr)
        print(f"  {e['group']:8s} cc{e['upload_id']}: P10 {r['rmsP10']:6.1f} P90 {r['rmsP90']:6.1f} dB, crest {r['crestDb']:4.1f}, {r['transientsPerSecond']:4.1f} transients/s -> "
              f"threshold {thr:6.1f} dB, ratio {ratio:3.1f}:1, aimed GR {gr:3.1f} dB")
    if grs: print(f"  aimed gain reduction: median {np.median(grs):.1f} dB, range {min(grs):.1f} .. {max(grs):.1f}; {empty} of {len(grs) + empty} tracks need nothing")
    print("\n== Ceiling on the full mixes (librosa): streaming target -14 LUFS / -1 dBTP")
    for key, name, lic, attr, profs in CORPUS:
        if profs != [12]: continue
        p = os.path.join(a.cache, name + ".ogg")
        if not os.path.exists(p): print(f"  {key}: not fetched (run tools/assist/eval_real.py first)"); continue
        x, fs = sf.read(p, dtype="float64", always_2d=True); x = x.mean(axis=1)[: int(a.max_seconds * fs)]
        for dest in (0, 2):
            r = dyn(a.cli, x, fs, 1, dest); check(r, errors, f"{key} ceiling {dest}")
            g = next((q for q in r["proposals"] if q["title"].startswith("Gain")), None)
            s = next((q for q in r["proposals"] if q["title"] == "Style"), None)
            if g: print(f"  {key:9s} dest {dest}: {r['integratedLufs']:6.1f} LUFS, peaks {r['truePeakDb']:5.1f} dBTP -> gain {g['changes']['gain']:4.1f} dB, ceiling {g['changes']['ceiling']:4.1f}, style {int(s['changes']['style'])}")
    print("\n== Bands on the full mixes: bands proposed")
    for key, name, lic, attr, profs in CORPUS:
        if profs != [12]: continue
        p = os.path.join(a.cache, name + ".ogg")
        if not os.path.exists(p): continue
        x, fs = sf.read(p, dtype="float64", always_2d=True); x = x.mean(axis=1)[: int(a.max_seconds * fs)]
        r = dyn(a.cli, x, fs, 2, 0); check(r, errors, f"{key} bands")
        print(f"  {key:9s}: " + ("; ".join(f"{q['title']} thr {q['changes'][next(k for k in q['changes'] if k.endswith('thresh'))]:.1f} dB" for q in r["proposals"]) or "(no band varies enough)"))
    print("\nparameter range problems: " + (str(len(errors)) if errors else "none"))
    for e in errors[:10]: print("  " + e)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
