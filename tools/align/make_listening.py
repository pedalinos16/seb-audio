#!/usr/bin/env python3
"""Render Align listening examples into tools/listening/align/ (FLAC). Material: tools/align/corpus (CC BY 4.0, SOURCES.md).

Cases: two speakers reading the same VCTK sentence (guide p225, dub p228) at several Flexibility settings, and a LibriSpeech
utterance with a known random time warp. "mix" files are stereo: guide left, dub right (before / after alignment).
Usage: python3 tools/align/make_listening.py [--cli build/Align/align-cli]
"""
import argparse, json, pathlib, subprocess, tempfile, sys
import numpy as np
import soundfile as sf
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import verify_align as V

ROOT = pathlib.Path(__file__).resolve().parent
OUT = ROOT.parent / "listening" / "align"
FS = 48000


def flac(name, x):
    sf.write(OUT / f"{name}.flac", np.clip(x, -1, 1).astype(np.float32), FS, subtype="PCM_24")


def stereo(a, b):
    n = min(len(a), len(b)); return np.c_[a[:n], b[:n]]


def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--cli", default=str(ROOT.parents[1] / "build" / "Align" / "align-cli"))
    o = ap.parse_args(); OUT.mkdir(parents=True, exist_ok=True)
    lines = ["# Align listening examples", "",
             "Material: VCTK (speakers p225 / p228, CC BY 4.0, CSTR University of Edinburgh) and LibriSpeech (CC BY 4.0); see",
             "`tools/align/SOURCES.md`. Rendered by `tools/align/make_listening.py`. `mix_*` files are stereo: guide left, dub right.", ""]
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        g = V.trim(V.read(V.CORPUS / "vctk_p225_008.wav")); d = V.trim(V.read(V.CORPUS / "vctk_p228_008.wav"))
        sf.write(td / "g.wav", g.astype(np.float32), FS, subtype="FLOAT"); sf.write(td / "d.wav", d.astype(np.float32), FS, subtype="FLOAT")
        flac("takes_vctk008__guide_p225", g); flac("takes_vctk008__dub_p228_before", d)
        flac("takes_vctk008__mix_before", stereo(g, d))
        lines += ["## Two speakers, same sentence (VCTK 008)", "", "| file | content |", "|---|---|",
                  "| takes_vctk008__guide_p225 | guide |", "| takes_vctk008__dub_p228_before | dub, unaligned |",
                  "| takes_vctk008__mix_before | guide L / dub R, unaligned |"]
        for flex in (20, 50, 100):
            V.run(o.cli, "--guide", td / "g.wav", "--out", td / "a.wav", "--flex", flex, "--max-shift", 1000, td / "d.wav")
            a = V.read(td / "a.wav")
            flac(f"takes_vctk008__aligned_flex{flex}", a); flac(f"takes_vctk008__mix_after_flex{flex}", stereo(g, a))
            lines += [f"| takes_vctk008__aligned_flex{flex} | dub aligned, Flexibility {flex} %, Max shift 1000 ms |",
                      f"| takes_vctk008__mix_after_flex{flex} | guide L / aligned dub R |"]
        V.run(o.cli, "--guide", td / "g.wav", "--out", td / "ap.wav", "--flex", 100, "--max-shift", 1000, "--pitch", "contour", "--level", 100, td / "d.wav")
        a = V.read(td / "ap.wav")
        flac("takes_vctk008__aligned_pitch_level", a); flac("takes_vctk008__mix_after_pitch_level", stereo(g, a))
        lines += ["| takes_vctk008__aligned_pitch_level | aligned + pitch alignment (Contour, 100 %) + level match 100 % |",
                  "| takes_vctk008__mix_after_pitch_level | guide L / that result R |"]
        src = V.CORPUS / "libri_m1.wav"
        dub, off, cents = V.make_known_warp(o.cli, src, td, 11)
        x = V.read(src)[: 8 * FS]; dd = V.read(dub)[: 8 * FS]
        V.run(o.cli, "--guide", src, "--out", td / "a2.wav", "--flex", 70, dub)
        a = V.read(td / "a2.wav")[: 8 * FS]
        flac("knownwarp_libri_m1__guide", x); flac("knownwarp_libri_m1__dub_before", dd); flac("knownwarp_libri_m1__aligned_flex70", a)
        flac("knownwarp_libri_m1__mix_before", stereo(x, dd)); flac("knownwarp_libri_m1__mix_after", stereo(x, a))
        lines += ["", "## Known random warp (LibriSpeech 3436-172162-0000)", "",
                  f"Dub = guide with a random time warp of up to ±80 ms, {cents:+.0f} cents and −6 dB.", "",
                  "| file | content |", "|---|---|", "| knownwarp_libri_m1__guide | guide |", "| knownwarp_libri_m1__dub_before | dub, unaligned |",
                  "| knownwarp_libri_m1__aligned_flex70 | aligned, Flexibility 70 % |", "| knownwarp_libri_m1__mix_before / _after | guide L / dub R |"]
    (OUT / "README.md").write_text("\n".join(lines) + "\n")
    print("written to", OUT)


if __name__ == "__main__":
    main()
