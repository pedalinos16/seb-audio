#!/usr/bin/env python3
"""Real-plug-in check of the Bands Mixing Assist: learn on a real recording (build/peq_assist_cli --dyn), apply the proposals with
the actual Bands processor (build/bands_cal_render_artefacts/Release/bands_cal_render, built with the calibration tools) and
measure what they do: per proposed band, the gain change over time (input vs. output energy in that range, 50 ms frames, active
material only) - median, on the loudest 20 %, the 5th percentile (the strongest moments) and the share of time below -1 dB.
A good proposal touches only the moments that jump out: median near 0, about 1-3 dB on the loud parts, not active all the time.

Material (audio stays outside the repository): the librosa example songs fetched by tools/assist/eval_real.py into
~/.cache/sebaudio-assist (CC BY / public domain, see tools/test_corpus/SOURCES.md) and the singing / speech excerpts of
tools/align/fetch_align_corpus.py (tools/align/corpus, attribution in tools/align/SOURCES.md).

  python3 tools/assist/eval_bands_render.py [--seconds 40]
"""
import argparse, json, os, subprocess, sys, tempfile
import numpy as np
import soundfile as sf
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import eval_real as E   # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CACHE = os.path.expanduser("~/.cache/sebaudio-assist")
ALIGN = os.path.join(ROOT, "tools", "align", "corpus")
BANDS_SRC = ["Full mix", "Drum bus", "Vocal", "Bass", "Guitar", "Keys / Synth"]
MATERIAL = [   # (label, file, Bands source)
    ("drum+bass (Choice)", (CACHE, "admiralbob77_-_Choice_-_Drum-bass"), 1),
    ("song (Let's Go Fishin')", (CACHE, "Karissa_Hobbs_-_Lets_Go_Fishin"), 0),
    ("jazz (Vibe Ace)", (CACHE, "Kevin_MacLeod_-_Vibe_Ace"), 0),
    ("orchestra (Sugar Plum Fairy)", (CACHE, "Kevin_MacLeod_-_P_I_Tchaikovsky_Dance_of_the_Sugar_Plum_Fairy"), 0),
    ("strings (Hungarian Dance 5)", (CACHE, "Hungarian_Dance_number_5_-_Allegro_in_F_sharp_minor_(string_orchestra)"), 0),
    ("waltz (Sweet Waltz)", (CACHE, "147793__setuniman__sweet-waltz-0i-22mi"), 0),
    ("piano (Pistachio Ragtime)", (CACHE, "442789__lena-orsa__happy-music-pistachio-ice-cream-ragtime"), 5),
    ("singing a", (ALIGN, "ccm_singing_a.wav"), 2), ("singing b", (ALIGN, "ccm_singing_b.wav"), 2),
    ("singing c", (ALIGN, "ccm_singing_c.wav"), 2), ("singing d", (ALIGN, "ccm_singing_d.wav"), 2),
    ("speech (LibriSpeech)", (ALIGN, "libri_m1.wav"), 2),
]


def path_of(where):
    d, name = where
    if d == CACHE:
        return E.fetch(CACHE, name)
    return os.path.join(d, name)


def proposals(cli, x, fs, src):
    with tempfile.NamedTemporaryFile(suffix=".f32", delete=False) as f:
        x.astype(np.float32).tofile(f); name = f.name
    try:
        return json.loads(subprocess.run([cli, "--dyn", name, str(fs), "2", str(src)], capture_output=True, text=True, check=True).stdout)
    finally:
        os.unlink(name)


def render(tool, x, fs, changes):
    with tempfile.TemporaryDirectory() as d:
        i, o = os.path.join(d, "in.wav"), os.path.join(d, "out.wav")
        sf.write(i, np.stack([x, x], 1).astype(np.float32), fs, subtype="FLOAT")
        args = [tool, i, o] + [f"{k}={int(v) if float(v).is_integer() else v}" for k, v in changes.items()]
        subprocess.run(args, capture_output=True, text=True, check=True)
        y, _ = sf.read(o)
        return y.mean(axis=1)


def band_gain(x, y, fs, lo, hi):
    n = int(0.05 * fs); f = np.fft.rfftfreq(n, 1 / fs); m = (f >= lo) & (f < hi); w = np.hanning(n)
    X, Y = [], []
    for s in range(0, len(x) - n, n):
        X.append(np.sum(np.abs(np.fft.rfft(x[s:s + n] * w)[m]) ** 2) + 1e-20)
        Y.append(np.sum(np.abs(np.fft.rfft(y[s:s + n] * w)[m]) ** 2) + 1e-20)
    X, Y = np.array(X), np.array(Y); lx = 10 * np.log10(X); g = 10 * np.log10(Y / X)
    act = lx > np.percentile(lx, 90) - 30
    loud = act & (lx > np.percentile(lx[act], 80))
    return np.median(g[act]), np.median(g[loud]), np.percentile(g[act], 5), 100 * np.mean(g[act] < -1.0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", default=os.path.join(ROOT, "build", "peq_assist_cli"))
    ap.add_argument("--render", default=os.path.join(ROOT, "build", "bands_cal_render_artefacts", "Release", "bands_cal_render"))
    ap.add_argument("--seconds", type=float, default=40.0)
    a = ap.parse_args()
    print(f"{'material':30s} {'source':12s} {'proposal':26s} {'thr':>6s} {'ratio':>5s} {'median':>7s} {'loud':>6s} {'p5':>6s} {'time<-1dB':>9s}")
    for label, where, src in MATERIAL:
        p = path_of(where)
        if not os.path.exists(p):
            print(f"{label:30s} not fetched"); continue
        x, fs = E.load_ccmixter(p, a.seconds)
        res = proposals(a.cli, x, fs, src)
        if not res["proposals"]:
            print(f"{label:30s} {BANDS_SRC[src]:12s} (no proposal)"); continue
        changes = {}
        for q in res["proposals"]: changes.update(q["changes"])
        y = render(a.render, x, fs, changes)
        for q in res["proposals"]:
            c = q["changes"]; b = next(k for k in c if k.endswith("_lo"))[:3]
            med, loud, p5, t = band_gain(x, y, fs, c[b + "lo"], c[b + "hi"])
            print(f"{label:30s} {BANDS_SRC[src]:12s} {q['title']:26s} {c[b + 'thresh']:6.1f} {c[b + 'ratio']:4.1f}:1 {med:7.1f} {loud:6.1f} {p5:6.1f} {t:8.0f} %")


if __name__ == "__main__":
    main()
