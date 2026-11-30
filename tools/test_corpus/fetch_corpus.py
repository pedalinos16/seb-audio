#!/usr/bin/env python3
"""Download the Fix test corpus (permissively licensed recordings only) and convert it to 48 kHz WAV excerpts.

Sources and licences: see SOURCES.md. Audio is downloaded into tools/test_corpus/clean/ (not committed).
Requires: ffmpeg on PATH. Usage: python3 tools/test_corpus/fetch_corpus.py
"""
import json, pathlib, subprocess, sys, urllib.parse, urllib.request

BASE = "https://raw.githubusercontent.com/librosa/data/main/audio/"
# name, file in the librosa data repository, excerpt start / length (s), channels, licence
SOURCES = [
    ("speech_f1", "198-209-0000.hq.ogg", 0.0, 12.0, 1, "CC BY 4.0 (LibriSpeech)"),
    ("speech_m1", "3436-172162-0000.hq.ogg", 0.0, 12.0, 1, "CC BY 4.0 (LibriSpeech)"),
    ("speech_f2", "5703-47212-0000.hq.ogg", 0.0, 12.0, 1, "CC BY 4.0 (LibriSpeech)"),
    ("music_jazz", "Kevin_MacLeod_-_Vibe_Ace.hq.ogg", 20.0, 20.0, 2, "CC BY 3.0 (Kevin MacLeod)"),
    ("music_orchestra", "Kevin_MacLeod_-_P_I_Tchaikovsky_Dance_of_the_Sugar_Plum_Fairy.ogg", 10.0, 20.0, 2, "CC BY 3.0 (Kevin MacLeod)"),
    ("music_strings", "Hungarian_Dance_number_5_-_Allegro_in_F_sharp_minor_(string_orchestra).ogg", 5.0, 20.0, 2, "Public Domain (US Army Strings, Musopen)"),
    ("music_trumpet", "sorohanro_-_solo-trumpet-06.hq.ogg", 0.0, 20.0, 2, "CC BY 3.0 (Mihai Sorohan)"),
]

def main():
    root = pathlib.Path(__file__).resolve().parent
    raw, clean = root / "download", root / "clean"
    raw.mkdir(exist_ok=True); clean.mkdir(exist_ok=True)
    meta = {}
    for name, file, start, length, ch, lic in SOURCES:
        src = raw / file
        if not src.exists():
            url = BASE + urllib.parse.quote(file)
            print("download", url)
            with urllib.request.urlopen(url, timeout=120) as r: src.write_bytes(r.read())
        out = clean / f"{name}.wav"
        # short loops are repeated to the excerpt length
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-stream_loop", "-1", "-ss", str(start), "-t", str(length), "-i", str(src),
                        "-ac", str(ch), "-ar", "48000", "-c:a", "pcm_f32le", str(out)], check=True)
        meta[name] = {"file": file, "licence": lic, "start": start, "length": length}
        print("  ->", out.name)
    (clean / "corpus.json").write_text(json.dumps(meta, indent=1))

if __name__ == "__main__":
    sys.exit(main())
