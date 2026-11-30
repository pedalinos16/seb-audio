#!/usr/bin/env python3
"""Render short listening examples for a Fix module from the corrupted corpus: before / after / removed (FLAC, mono).

Usage: python3 tools/listening/make_listening.py hum [--cli build/Fix/fix-cli]
"""
import argparse, json, pathlib, subprocess, tempfile
import numpy as np
import soundfile as sf

ROOT = pathlib.Path(__file__).resolve().parent
CASES = {"hum": [("speech_m1__50hz_10db", []), ("music_jazz__60hz_10db", []), ("music_trumpet__50hz_10db", ["--protect"])],
         "plosive": [("speech_m1__pops1", []), ("speech_f1__pops2", []), ("speech_f2__pops1", ["--mode", "strong"])],
         "breath": [("speech_m1__breaths", []), ("speech_f1__breaths", ["--mode", "target", "--target", "-55"])]}

def main():
    ap = argparse.ArgumentParser(); ap.add_argument("module"); ap.add_argument("--cli", default=str(ROOT.parents[1] / "build" / "Fix" / "fix-cli"))
    o = ap.parse_args(); out = ROOT / o.module; out.mkdir(exist_ok=True)
    corpus = ROOT.parent / "test_corpus" / "corrupted" / o.module
    lines = []
    with tempfile.TemporaryDirectory() as td:
        for case, args in CASES[o.module]:
            c = corpus / case; a, b = 6 * 48000, 14 * 48000
            x = sf.read(c / "input.wav", always_2d=True)[0].mean(axis=1)
            for label, extra in (("after", []), ("removed", ["--delta"])):
                tmp = pathlib.Path(td) / f"{label}.wav"
                st = subprocess.run([o.cli, o.module, str(c / "input.wav"), str(tmp), *args, *extra], capture_output=True, text=True, check=True).stdout
                y = sf.read(tmp, always_2d=True)[0].mean(axis=1)
                sf.write(out / f"{case}__{label}.flac", np.clip(y[a:b], -1, 1), 48000, subtype="PCM_24")
            sf.write(out / f"{case}__before.flac", np.clip(x[a:b], -1, 1), 48000, subtype="PCM_24")
            meta = json.loads((c / "meta.json").read_text())
            dmg = (f"{meta['base']} Hz hum, {-meta['hum_rel_db']} dB below the signal" if o.module == "hum" else
                   f"{len(meta['bursts'])} synthetic pops" if o.module == "plosive" else f"{len(meta['breaths'])} synthetic breaths between phrases")
            lines.append(f"| {case} | {meta['source']} + {dmg} | `fix-cli {o.module} {' '.join(args) or '(defaults)'}` |")
    (out / "README.md").write_text(
        f"# Listening examples — Fix {o.module.capitalize()}\n\n8 s excerpts (6–14 s of each case), mono, 48 kHz FLAC: `__before` (corrupted input), "
        "`__after` (processed), `__removed` (output removed only).\nRecordings: see tools/test_corpus/SOURCES.md (LibriSpeech CC BY 4.0, Kevin MacLeod CC BY 3.0, "
        "Mihai Sorohan CC BY 3.0); the damage is synthetic.\n\n| case | damage | settings |\n|---|---|---|\n" + "\n".join(lines) + "\n")
    print("written", out)

if __name__ == "__main__":
    main()
