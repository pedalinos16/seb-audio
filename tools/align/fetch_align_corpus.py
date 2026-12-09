#!/usr/bin/env python3
"""Download the Align test corpus (permissively licensed speech only) into tools/align/corpus/ (not committed).

Sources (see SOURCES.md):
  * LibriSpeech utterances (CC BY 4.0) from the librosa example-data repository (github.com/librosa/data)
  * VCTK corpus sentences (CC BY 4.0, CSTR, University of Edinburgh), speakers p225 / p228 reading the same sentences,
    from the sample folder of the AutoVC repository (github.com/auspicious3000/autovc, MIT)
Requires ffmpeg (for the ogg files). Usage: python3 tools/align/fetch_align_corpus.py
The singing checks of verify_align.py (ccm_singing_*) are skipped when those excerpts are not in the corpus.
"""
import json, pathlib, re, subprocess, sys, urllib.request

LIBRI = "https://raw.githubusercontent.com/librosa/data/main/audio/"
VCTK = "https://raw.githubusercontent.com/auspicious3000/autovc/master/wavs/"
SPEECH = [("libri_f1", "198-209-0000.hq.ogg"), ("libri_m1", "3436-172162-0000.hq.ogg"), ("libri_f2", "5703-47212-0000.hq.ogg")]
VCTK_SENTENCES = ["003", "008", "011", "016", "019", "021", "022", "023", "024"]   # read by both p225 and p228
VCTK_SPEAKERS = ["p225", "p228"]

def fetch(url, dst):
    if dst.exists(): return
    print("download", url)
    with urllib.request.urlopen(url, timeout=120) as r: dst.write_bytes(r.read())

def main():
    root = pathlib.Path(__file__).resolve().parent / "corpus"
    raw = root / "download"; raw.mkdir(parents=True, exist_ok=True)
    meta = {}
    for name, f in SPEECH:
        fetch(LIBRI + f, raw / f)
        out = root / f"{name}.wav"
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", str(raw / f), "-t", "14", "-ac", "1", "-ar", "48000",
                        "-c:a", "pcm_f32le", str(out)], check=True)
        meta[name] = {"source": f, "licence": "CC BY 4.0 (LibriSpeech)"}
    for spk in VCTK_SPEAKERS:
        for s in VCTK_SENTENCES:
            name = f"vctk_{spk}_{s}"
            fetch(f"{VCTK}{spk}/{spk}_{s}.wav", raw / f"{name}.wav")
            subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", str(raw / f"{name}.wav"), "-ac", "1", "-ar", "48000",
                            "-c:a", "pcm_f32le", str(root / f"{name}.wav")], check=True)
            meta[name] = {"source": f"{spk}_{s}.wav", "licence": "CC BY 4.0 (VCTK, CSTR University of Edinburgh)"}
    old = root / "corpus.json"   # keep the entries of singing excerpts added by hand earlier
    if old.exists():
        for k, v in json.loads(old.read_text()).items():
            if k.startswith("ccm_") and (root / f"{k}.wav").exists(): meta[k] = v
    (root / "corpus.json").write_text(json.dumps(meta, indent=1))
    print("ok:", len(meta), "files in", root)

if __name__ == "__main__":
    sys.exit(main())
