#!/usr/bin/env python3
"""Run fix-cli on the corrupted corpus and measure each module against docs/behavior_targets.md.

Usage: python3 tools/evaluate.py [module] [--cli build/Fix/fix-cli] [--out Fix/docs/results_<module>.md]
Needs the corpus: tools/test_corpus/fetch_corpus.py, then make_corrupted.py.
"""
import argparse, json, pathlib, subprocess, sys, tempfile
import numpy as np
import soundfile as sf

ROOT = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / "test_corpus"))
from make_corrupted import hum_wave  # noqa: E402

def run_cli(cli, module, inp, outp, args):
    r = subprocess.run([cli, module, str(inp), str(outp), *args], capture_output=True, text=True, check=True)
    return json.loads(r.stdout.strip().splitlines()[-1])

def si_sdr(est, ref):
    est, ref = est.ravel(), ref.ravel(); s = np.dot(est, ref) / (np.dot(ref, ref) + 1e-30); t = s * ref
    return 10 * np.log10(np.sum(t ** 2) / (np.sum((est - t) ** 2) + 1e-30) + 1e-30)

def welch_db(x, a, order=15):
    from scipy.signal import welch
    f, p = welch(x[a:].mean(axis=1), fs=48000, nperseg=1 << order, noverlap=1 << (order - 1), window="hann")
    return f, p

def line_power(v, phase, k, seg):
    """least-squares power of the component at k * phase (known hum phase) in segments of seg samples"""
    out = []
    for s in range(0, len(v) - seg + 1, seg):
        c, sn, x = np.cos(k * phase[s:s + seg]), np.sin(k * phase[s:s + seg]), v[s:s + seg]
        out.append(np.dot(c, x) ** 2 / np.dot(c, c) + np.dot(sn, x) ** 2 / np.dot(sn, sn))
    return np.array(out)

def eval_hum(case, cli, tmp):
    """the hum alone rides along through the identical (time-varying) filters: out = F(clean) + F(hum), so the residual
    hum F(hum) and the signal cost F(clean) - clean are exact; metrics on the mono mix"""
    meta = json.loads((case / "meta.json").read_text())
    clean = sf.read(case / "clean.wav", always_2d=True)[0].mean(axis=1); damage = sf.read(case / "damage.wav", always_2d=True)[0].mean(axis=1)
    a = 4 * 48000
    bound_out = tmp / "bound.wav"   # the notch bank itself on the clean signal at the true frequency (H3 bound)
    run_cli(cli, "hum", case / "clean.wav", bound_out, ["--base", str(meta["base"]), "--harmonics", str(max(16, meta["harmonics"]))])
    bound = si_sdr(sf.read(bound_out, always_2d=True)[0].mean(axis=1)[a:], clean[a:])
    rows = []
    for label, args in [("default", []), ("protect", ["--protect"]), ("linear", ["--linear"])]:
        args = args + ["--harmonics", str(max(16, meta["harmonics"]))]   # the user sets the number of lines to what is audible
        out, hout = tmp / f"{label}.wav", tmp / f"{label}_hum.wav"
        st = run_cli(cli, "hum", case / "input.wav", out, args + ["--also", str(case / "damage.wav"), "--also-out", str(hout)])
        y = sf.read(out, always_2d=True)[0][:, 0]; h = sf.read(hout, always_2d=True)[0][:, 0]
        red = 10 * np.log10(np.sum(damage[a:] ** 2) / (np.sum(h[a:] ** 2) + 1e-30))
        f, p0 = welch_db(clean[:, None], a); _, p1 = welch_db(y[:, None], a)
        worst = 0.0; lo = 30.0; floor = 1e-7 * p0.max()   # bands > 70 dB below the loudest bin are not judged (e.g. above 8 kHz in 16 kHz speech)
        while lo < 16000:
            hi = lo * 2 ** (1 / 6); m = (f >= lo) & (f < hi)
            for k in range(1, 41):   # outside +-2 notch bandwidths (+ drift) of every possible line
                bw = k * meta["base"] / (25 * np.sqrt(k))
                if label == "linear": bw = max(bw, 6.2)   # linear phase widens notches to >= ~6 Hz (kernel length)
                m &= np.abs(f - k * meta["base"]) > 2 * bw + k * meta["base"] * meta["drift"] + 3
            if m.sum() > 3 and p0[m].sum() > floor * m.sum(): worst = max(worst, abs(10 * np.log10(p1[m].sum() / p0[m].sum())))
            lo = hi
        rows.append(dict(case=case.name, mode=label, detected=st["family"], locked=st["locked"], reduction=red,
                         sdr_in=si_sdr(clean[a:] + damage[a:], clean[a:]), sdr_out=si_sdr(y[a:], clean[a:]),
                         cost=si_sdr((y - h)[a:], clean[a:]), bound=bound,
                         offline=worst, rtf=st["realtime_factor"], latency=st["latency"], expect=meta["base"]))
    return rows

def report_hum(rows):
    """real-corpus acceptance (docs/behavior_targets.md, H2r-H4r)"""
    lines = ["| case | mode | detected | hum reduction (H2) | SI-SDR in → out (H3 bound) | signal kept | off-line change (H4) | speed | pass |", "|---|---|---|---|---|---|---|---|---|"]
    ok_all = True
    for r in rows:
        strong = r["case"].endswith("_10db")
        if r["mode"] == "default": need, off = (20 if strong else 10), 0.5
        elif r["mode"] == "protect": need, off = (10 if strong else 0), 1.0
        else: need, off = (25 if strong else 10), 1.0
        ok = r["detected"] == r["expect"] and r["reduction"] >= need and r["sdr_out"] >= r["bound"] - 2 and r["offline"] < off
        r["ok"] = ok; ok_all &= ok
        lines.append(f"| {r['case']} | {r['mode']} | {r['detected']} Hz | {r['reduction']:.1f} dB | {r['sdr_in']:.1f} → {r['sdr_out']:.1f} ({r['bound']:.1f}) dB | "
                     f"{r['cost']:.1f} dB | {r['offline']:.2f} dB | {r['rtf']:.0f}× | {'✓' if ok else '✗'} |")
    lines.append("")
    for mode in ("default", "protect", "linear"):
        for strong in (True, False):
            v = [r["reduction"] for r in rows if r["mode"] == mode and r["case"].endswith("_10db") == strong]
            if v: lines.append(f"- {mode}, hum {'10' if strong else '25'} dB below the signal: hum reduction median {np.median(v):.1f} dB, min {min(v):.1f} dB, max {max(v):.1f} dB")
    med = np.median([r["reduction"] for r in rows if r["mode"] == "default" and r["case"].endswith("_10db")])
    if med < 30: ok_all = False; lines.append("- FAIL: default median below 30 dB")
    lines.append(f"- passed {sum(r['ok'] for r in rows)} / {len(rows)}")
    return "\n".join(lines), ok_all

MODULES = {"hum": (eval_hum, report_hum)}

def main():
    ap = argparse.ArgumentParser(); ap.add_argument("module", nargs="?", default="hum")
    ap.add_argument("--cli", default=str(ROOT.parent / "build" / "Fix" / "fix-cli")); ap.add_argument("--out")
    o = ap.parse_args()
    ev, rep = MODULES[o.module]
    cases = sorted((ROOT / "test_corpus" / "corrupted" / o.module).iterdir())
    rows = []
    with tempfile.TemporaryDirectory() as td:
        for c in cases:
            rows += ev(c, o.cli, pathlib.Path(td)); print(".", end="", flush=True)
    print()
    table, ok = rep(rows)
    print(table); print("ALL PASS" if ok else "SOME FAIL")
    if o.out: pathlib.Path(o.out).write_text(table + "\n")
    return 0 if ok else 1

if __name__ == "__main__":
    sys.exit(main())
