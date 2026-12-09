#!/usr/bin/env python3
"""Compare Align with a reference result (later calibration; see Align/docs/calibration_guide.md).

Input: the guide, the dub and the dub as aligned by the reference (bounced from the same start position, same length as
the guide). The reference's warp map is recovered by aligning the dub to the reference output at Flexibility 100 %
(rate-1 sections of the reference give exact matches). Align is then run with the given parameters and both maps, the
onset timing against the guide and the spectral envelope difference are reported.

Usage: python3 tools/align/compare_align.py GUIDE.wav DUB.wav REFERENCE_ALIGNED.wav [--flex 50 --max-shift 250
       --transient 50] [--cli build/Align/align-cli] [--json out.json]
"""
import argparse, json, pathlib, sys, tempfile
import numpy as np
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import verify_align as V


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("guide"); ap.add_argument("dub"); ap.add_argument("reference")
    ap.add_argument("--flex", type=float, default=50); ap.add_argument("--max-shift", type=float, default=250)
    ap.add_argument("--transient", type=float, default=50)
    ap.add_argument("--cli", default=str(V.ROOT.parents[1] / "build" / "Align" / "align-cli")); ap.add_argument("--json")
    o = ap.parse_args()
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        V.run(o.cli, "--guide", o.reference, "--map-csv", td / "ref.csv", "--no-render", "--flex", 100, "--max-shift", 1000, o.dub)
        V.run(o.cli, "--guide", o.guide, "--map-csv", td / "ours.csv", "--out", td / "ours.wav", "--flex", o.flex,
              "--max-shift", o.max_shift, "--transient", o.transient, o.dub)
        rg, rd = V.load_map(td / "ref.csv"); og, od = V.load_map(td / "ours.csv")
        g = V.read(o.guide); ours = V.read(td / "ours.wav"); ref = V.read(o.reference)
    vm = V.voiced_mask(g); n = min(len(rg), len(og), len(vm)); vm = vm[:n]
    diff = np.abs((rd[:n] - od[:n]) * 1000)[vm]
    go = V.onsets(g)
    e_ref, m_ref = V.onset_error(go, V.onsets(ref)); e_ours, m_ours = V.onset_error(go, V.onsets(ours))
    res = {"map_difference_ms": {"median": float(np.median(diff)), "p95": float(np.percentile(diff, 95))},
           "reference_shift_ms": {"mean_abs": float(np.mean(np.abs(rd[:n] - rg[:n]) * 1000))},
           "align_shift_ms": {"mean_abs": float(np.mean(np.abs(od[:n] - og[:n]) * 1000))},
           "onsets_vs_guide_ms": {"reference_median": float(np.median(e_ref)) if len(e_ref) else None, "reference_matched": m_ref,
                                  "align_median": float(np.median(e_ours)) if len(e_ours) else None, "align_matched": m_ours},
           "params": {"flex": o.flex, "max_shift": o.max_shift, "transient": o.transient}}
    print(json.dumps(res, indent=1))
    if o.json: pathlib.Path(o.json).write_text(json.dumps(res, indent=1))


if __name__ == "__main__":
    main()
