#!/usr/bin/env python3
"""Generate corrupted versions of the clean corpus with known damage (ground truth stored alongside).

Per case: corrupted/<module>/<case>/{input.wav, clean.wav, damage.wav, meta.json}.
Usage: python3 tools/test_corpus/make_corrupted.py [module ...]   (default: all implemented modules)
"""
import json, pathlib, sys
import numpy as np
import soundfile as sf

ROOT = pathlib.Path(__file__).resolve().parent
FS = 48000

def hum_wave(n, base, drift, harmonics, rate=FS, seed=0):
    """Mains hum: slow drift (period 60 s), odd-heavy buzz spectrum, fixed harmonic phases. Returns (hum, phase)."""
    t = np.arange(n) / rate
    f = base * (1 + drift * np.sin(2 * np.pi * t / 60.0))
    phase = 2 * np.pi * np.cumsum(f) / rate
    rng = np.random.default_rng(seed); ph0 = rng.uniform(0, 2 * np.pi, harmonics + 1)
    h = np.zeros(n)
    for k in range(1, harmonics + 1):
        h += (1.0 if k % 2 else 0.6) / k ** 0.7 * np.sin(k * phase + ph0[k])
    return h, phase

def make_hum(out):
    cases = []
    for src in sorted((ROOT / "clean").glob("*.wav")):
        x, rate = sf.read(src, always_2d=True); assert rate == FS
        sig_db = 10 * np.log10(np.mean(x ** 2) + 1e-20)
        for base, drift, rel_db, harm in [(50, 0.006, -10, 12), (60, 0.006, -10, 12), (50, 0.002, -25, 24)]:
            h, _ = hum_wave(len(x), base, drift, harm, seed=base)
            h *= 10 ** ((sig_db + rel_db - 10 * np.log10(np.mean(h ** 2))) / 20)
            d = np.repeat(h[:, None], x.shape[1], axis=1)
            name = f"{src.stem}__{base}hz_{-rel_db}db"
            case = out / "hum" / name; case.mkdir(parents=True, exist_ok=True)
            sf.write(case / "clean.wav", x, FS, subtype="FLOAT"); sf.write(case / "damage.wav", d, FS, subtype="FLOAT")
            sf.write(case / "input.wav", x + d, FS, subtype="FLOAT")
            meta = {"module": "hum", "source": src.stem, "base": base, "drift": drift, "hum_rel_db": rel_db, "harmonics": harm}
            (case / "meta.json").write_text(json.dumps(meta, indent=1)); cases.append(name)
    print(f"hum: {len(cases)} cases")

MODULES = {"hum": make_hum}

if __name__ == "__main__":
    out = ROOT / "corrupted"
    for m in (sys.argv[1:] or MODULES):
        MODULES[m](out)
