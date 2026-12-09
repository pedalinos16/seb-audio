#!/usr/bin/env python3
"""Test material and evaluation for tools/align/ara_testhost.sh.
prepare DIR : guide.wav (LibriSpeech excerpt, 48 kHz 24-bit) and dub.wav (known +-80 ms warp, pitch offset, -6 dB)
evaluate DIR: timing of the rendered dub (ara_initial.f32, ara_moved.f32) against the guide, before / after."""
import json, pathlib, sys, tempfile
import numpy as np
import soundfile as sf
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import verify_align as V

FS = 48000
CLI = str(V.ROOT.parents[1] / "build" / "Align" / "align-cli")


def prepare(d):
    d = pathlib.Path(d)
    src = V.CORPUS / "libri_m1.wav"
    x = V.read(src)[: 10 * FS]
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        sf.write(td / "g.wav", x.astype(np.float32), FS, subtype="FLOAT")
        dub, off, cents = V.make_known_warp(CLI, td / "g.wav", td, 5)
        dd = V.read(dub)
    sf.write(d / "guide.wav", x, FS, subtype="PCM_24"); sf.write(d / "dub.wav", dd, FS, subtype="PCM_24")
    np.save(d / "truth_ms.npy", off)


def residual(guide, y, offset_s=0.0):
    """median |shift| (ms) that would still be needed to align y to the guide, voiced guide frames"""
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        sf.write(td / "g.wav", guide.astype(np.float32), FS, subtype="FLOAT"); sf.write(td / "y.wav", y.astype(np.float32), FS, subtype="FLOAT")
        V.run(CLI, "--guide", td / "g.wav", "--map-csv", td / "m.csv", "--no-render", "--flex", 100, "--max-shift", 300, "--transient", 0, td / "y.wav")
        gs, ds = V.load_map(td / "m.csv")
    vm = V.voiced_mask(guide); n = min(len(gs), len(vm))
    sel = vm[:n] & (gs[:n] >= offset_s + 0.2)
    return float(np.median(np.abs(ds[:n] - gs[:n])[sel]) * 1000)


def evaluate(d):
    d = pathlib.Path(d)
    g = V.read(d / "guide.wav"); dub = V.read(d / "dub.wav")
    res = {}
    out1 = np.fromfile(d / "ara_initial.f32", dtype=np.float32)
    n = min(len(g), len(out1))
    res["initial"] = {"before_ms": residual(g[:n], dub[:n]), "after_ms": residual(g[:n], out1[:n]),
                      "changed": bool(np.abs(out1[:n] - dub[:n]).sum() > 1)}
    out2 = np.fromfile(d / "ara_moved.f32", dtype=np.float32)
    sh = int(0.12 * FS)
    moved_dub = np.concatenate([np.zeros(sh), dub])
    gp = np.concatenate([g, np.zeros(max(0, len(out2) - len(g)))])[: len(out2)]
    res["moved_0.12s"] = {"before_ms": residual(gp, moved_dub[: len(out2)], 0.12), "after_ms": residual(gp, out2, 0.12)}
    ok = res["initial"]["changed"] and res["initial"]["after_ms"] < 10 and res["moved_0.12s"]["after_ms"] < 10
    res["pass"] = bool(ok)
    print(json.dumps(res, indent=1))
    (d / "ara_result.json").write_text(json.dumps(res, indent=1))
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    {"prepare": prepare, "evaluate": evaluate}[sys.argv[1]](sys.argv[2])
