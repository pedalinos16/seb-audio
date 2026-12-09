#!/usr/bin/env python3
"""Real-plug-in check of the Press and Ceiling Mixing Assists: learn on a real recording (build/peq_assist_cli --dyn), apply the
proposals with the actual processor (press_cal_render / ceiling_cal_render, built with the calibration tools) and measure:
  Press   - the gain change on the loud passages (50 ms frames at or above the 90th percentile of the active material) against
            what the proposal aims at, on the quiet ones (10th ... 50th percentile), and the share of time below -1 dB
            (Auto Gain left off, so the level change is the compression);
  Ceiling - integrated loudness (ITU-R BS.1770, pyloudnorm) and true peak (4x oversampled) of the output against target and
            ceiling, for the streaming, loud and CD destinations.
Mono throughout (the learner, the render and the meters see the same signal). Material as in eval_bands_render.py (audio stays
outside the repository). Needs numpy, scipy, soundfile, pyloudnorm.

  python3 tools/assist/eval_press_ceiling.py [press|ceiling]
"""
import json, os, subprocess, sys, tempfile
import numpy as np
import pyloudnorm as pyln
import soundfile as sf
from scipy.signal import resample_poly
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import eval_real as E   # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CLI = os.path.join(ROOT, "build", "peq_assist_cli")
REND = {p: os.path.join(ROOT, "build", f"{p}_cal_render_artefacts", "Release", f"{p}_cal_render") for p in ("press", "ceiling")}
CACHE = os.path.expanduser("~/.cache/sebaudio-assist"); ALIGN = os.path.join(ROOT, "tools", "align", "corpus")
PRESS = [("singing a", (ALIGN, "ccm_singing_a.wav"), 0), ("singing c", (ALIGN, "ccm_singing_c.wav"), 0), ("singing d", (ALIGN, "ccm_singing_d.wav"), 0),
         ("speech", (ALIGN, "libri_m1.wav"), 2), ("drum+bass", (CACHE, "admiralbob77_-_Choice_-_Drum-bass"), 6),
         ("piano", (CACHE, "442789__lena-orsa__happy-music-pistachio-ice-cream-ragtime"), 7),
         ("song mix", (CACHE, "Karissa_Hobbs_-_Lets_Go_Fishin"), 9), ("jazz mix", (CACHE, "Kevin_MacLeod_-_Vibe_Ace"), 9)]
CEILING = [("song mix", (CACHE, "Karissa_Hobbs_-_Lets_Go_Fishin")), ("jazz mix", (CACHE, "Kevin_MacLeod_-_Vibe_Ace")),
           ("orchestra", (CACHE, "Kevin_MacLeod_-_P_I_Tchaikovsky_Dance_of_the_Sugar_Plum_Fairy")),
           ("drum+bass", (CACHE, "admiralbob77_-_Choice_-_Drum-bass")), ("waltz", (CACHE, "147793__setuniman__sweet-waltz-0i-22mi"))]
DEST = [(0, -14.0, -1.0), (1, -10.0, -1.0), (3, -11.0, -0.3)]
DETECTOR = {3: 7.5, 0: 2.6, 2: 2.7, 6: 3.0, 5: 4.4}   # = pressDetectorDb() in Source/assist/DynAssist.cpp


def path_of(where):
    d, name = where
    return E.fetch(CACHE, name) if d == CACHE else os.path.join(d, name)


def proposals(x, fs, plug, src):
    with tempfile.NamedTemporaryFile(suffix=".f32", delete=False) as f:
        x.astype(np.float32).tofile(f); name = f.name
    try:
        return json.loads(subprocess.run([CLI, "--dyn", name, str(fs), str(plug), str(src)], capture_output=True, text=True, check=True).stdout)
    finally:
        os.unlink(name)


def render(tool, x, fs, changes):
    with tempfile.TemporaryDirectory() as d:
        i, o = os.path.join(d, "in.wav"), os.path.join(d, "out.wav")
        sf.write(i, x[:, None].astype(np.float32), fs, subtype="FLOAT")
        subprocess.run([tool, i, o] + [f"{k}={int(v) if float(v).is_integer() else v}" for k, v in changes.items()], capture_output=True, check=True)
        y, _ = sf.read(o, always_2d=True)
        return y[:, 0]


def frames_db(x, fs):
    n = int(0.05 * fs)
    return np.array([10 * np.log10(np.mean(x[s:s + n] ** 2) + 1e-12) for s in range(0, len(x) - n, n)])


def main():
    what = sys.argv[1] if len(sys.argv) > 1 else "both"
    if what in ("both", "press"):
        print(f"{'Press':12s} {'style':>5s} {'thr':>6s} {'ratio':>5s} {'aims at':>8s} {'loud':>6s} {'quiet':>6s} {'time<-1dB':>9s}")
        for label, where, src in PRESS:
            x, fs = E.load_ccmixter(path_of(where), 40.0)
            r = proposals(x, fs, 0, src)
            ch = {}
            for p in r["proposals"]:
                if p["title"] != "Level": ch.update(p["changes"])
            aim = (r["rmsP90"] + DETECTOR.get(int(ch["style"]), 3.5) - ch["threshold"]) * (1 - 1 / ch["ratio"])
            y = render(REND["press"], x, fs, ch)
            lx, ly = frames_db(x, fs), frames_db(y, fs); act = lx > lx.max() - 40; g = ly - lx
            loud = act & (lx >= np.percentile(lx[act], 90)); quiet = act & (lx <= np.percentile(lx[act], 50)) & (lx >= np.percentile(lx[act], 10))
            print(f"{label:12s} {int(ch['style']):5d} {ch['threshold']:6.1f} {ch['ratio']:5.1f} {-aim:8.1f} {np.median(g[loud]):6.1f} {np.median(g[quiet]):6.1f} {100 * np.mean(g[act] < -1):8.0f} %")
    if what in ("both", "ceiling"):
        print(f"\n{'Ceiling':12s} {'target':>6s} {'gain':>5s} {'style':>5s} {'out LUFS':>8s} {'out dBTP':>8s} {'ceiling':>7s} {'in LUFS':>7s}")
        for label, where in CEILING:
            x, fs = E.load_ccmixter(path_of(where), 40.0); meter = pyln.Meter(fs)
            for src, lufs, ceil in DEST:
                ch = {}
                for p in proposals(x, fs, 1, src)["proposals"]: ch.update(p["changes"])
                y = render(REND["ceiling"], x, fs, ch)
                tp = 20 * np.log10(np.max(np.abs(resample_poly(y, 4, 1))) + 1e-12)
                print(f"{label:12s} {lufs:6.0f} {ch.get('gain', 0):5.1f} {int(ch.get('style', -1)):5d} {meter.integrated_loudness(y):8.1f} {tp:8.2f} {ceil:7.1f} {meter.integrated_loudness(x):7.1f}")


if __name__ == "__main__":
    main()
