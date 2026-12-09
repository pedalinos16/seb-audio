#!/usr/bin/env python3
"""Validate the PEQ Mixing Assist on real recordings (CC BY 4.0 / 3.0, fetched by script, never committed).

For every recording:
  * clean      - the assist should stay calm: few or no broad complaints;
  * degraded   - copies with one known, controlled problem must be detected at the right place:
                 mud (+6 dB bell, 300 Hz, Q 1), resonance (+9 dB bell, 2.56 kHz - between two note pitches -, Q 8), harsh (+6 dB, 3.5 kHz, Q 1.2),
                 rumble (40 Hz sine at -24 dB re. RMS + 2nd-order low end noise), dull (high shelf -9 dB from 6 kHz).
Prints a table and writes a Markdown report (default: docs/assist_validation.md).

  python3 tools/assist/eval_real.py [--cli build/peq_assist_cli] [--cache ~/.cache/sebaudio-assist] [--report docs/assist_validation.md]

Second corpus: the "check" half of the ccMixter a cappella tracks (CC BY / CC0) fetched by tools/assist/fetch_ccmixter.py
into <cache>/ccmixter (skipped with a note when that has not been run). The "derive" half was used to set the vocal
profiles (tools/assist/vocal_profiles.py) and is not scored here.

Needs: numpy, scipy, soundfile (pip), ffmpeg as mp3 fallback. Network: raw.githubusercontent.com (librosa example data).
"""
import argparse, json, os, subprocess, sys, tempfile, urllib.request
import numpy as np
import soundfile as sf
from scipy.signal import lfilter, resample_poly

BASE = "https://raw.githubusercontent.com/librosa/data/main/audio/"
# (key, file, licence, attribution, [source profiles to test])  -- profile indices = assist::SourceType
LEAD_M, LEAD_F, BACKING, SPEECH, SNARE, FULLMIX = 0, 1, 2, 3, 8, 12
CORPUS = [
    ("speech_m1", "5703-47212-0000", "CC BY 4.0", "LibriSpeech: Garth Comira reads 'The Ashiel Mystery'", [SPEECH, LEAD_M]),
    ("speech_m2", "3436-172162-0000", "CC BY 4.0", "LibriSpeech: Anders Lankford reads 'The Age of Chivalry'", [SPEECH, LEAD_M]),
    ("speech_f", "198-209-0000", "CC BY 4.0", "LibriSpeech: Heather Barnett reads 'Sense and Sensibility'", [SPEECH, LEAD_F]),
    ("song_f", "Karissa_Hobbs_-_Lets_Go_Fishin", "CC BY 3.0", "Karissa Hobbs - Let's Go Fishin' (full song)", [FULLMIX]),
    ("mix_jazz", "Kevin_MacLeod_-_Vibe_Ace", "CC BY 3.0", "Kevin MacLeod - Vibe Ace (full mix)", [FULLMIX]),
    ("mix_orch", "Kevin_MacLeod_-_P_I_Tchaikovsky_Dance_of_the_Sugar_Plum_Fairy", "CC BY 3.0",
     "Kevin MacLeod - Dance of the Sugar Plum Fairy (full mix)", [FULLMIX]),
    ("snare", "snare-accelerate", "CC BY 4.0", "Brian McFee - accelerating snare (from a CC0 sample)", [SNARE]),
]
PROFILE_NAMES = {LEAD_M: "Lead Vocal (male)", LEAD_F: "Lead Vocal (female)", BACKING: "Backing Vocals", SPEECH: "Speech / Podcast", SNARE: "Snare", FULLMIX: "Full Mix"}
GROUP_PROFILE = {"male": LEAD_M, "female": LEAD_F, "backing": BACKING}
BROAD = {"Muddy", "Boxy", "Harsh", "Sibilance", "Fizzy", "Too bright", "Presence", "Air"}


def fetch(cache, name):
    os.makedirs(cache, exist_ok=True)
    path = os.path.join(cache, name + ".ogg")
    if not os.path.exists(path):
        urllib.request.urlretrieve(BASE + name + ".ogg", path)
    return path


def load_ccmixter(path, seconds):
    """mono, 48 kHz, leading silence trimmed, at most 'seconds' long"""
    try:
        x, fs = sf.read(path, dtype="float64", always_2d=True); x = x.mean(axis=1)
    except Exception:   # mp3 decoder fallback
        out = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-ac", "1", "-ar", "48000", "-f", "f32le", "-"],
                             check=True, capture_output=True).stdout
        x, fs = np.frombuffer(out, dtype=np.float32).astype(np.float64), 48000
    if fs != 48000:
        from math import gcd
        g = gcd(int(fs), 48000); x = resample_poly(x, 48000 // g, int(fs) // g); fs = 48000
    blk = 4800; e = [np.sqrt(np.mean(x[i:i + blk] ** 2)) for i in range(0, len(x) - blk, blk)]
    on = next((i for i, v in enumerate(e) if v > 10 ** (-50 / 20)), 0)
    return x[on * blk: on * blk + int(seconds * fs)], fs


def rbj(kind, f, q, db, fs):
    A = 10 ** (db / 40); w = 2 * np.pi * f / fs; al = np.sin(w) / (2 * q); c = np.cos(w)
    if kind == "peak":
        b = [1 + al * A, -2 * c, 1 - al * A]; a = [1 + al / A, -2 * c, 1 - al / A]
    else:  # high shelf
        sq = 2 * np.sqrt(A) * al
        b = [A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq)]
        a = [(A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq]
    return np.array(b) / a[0], np.array(a) / a[0]


def degrade(x, fs, what):
    if what == "clean": return x
    if what == "mud": return lfilter(*rbj("peak", 300, 1.0, 6, fs), x)
    if what == "resonance": return lfilter(*rbj("peak", 2560, 8.0, 9, fs), x)
    if what == "harsh": return lfilter(*rbj("peak", 3500, 1.2, 6, fs), x)
    if what == "dull": return lfilter(*rbj("shelf", 6000, 0.71, -9, fs), x)
    if what == "rumble":
        rms = np.sqrt(np.mean(x ** 2)) + 1e-12; t = np.arange(len(x)) / fs
        noise = lfilter([1.0], [1, -1.99, 0.9901], np.random.default_rng(1).standard_normal(len(x)))   # deep rumble
        noise *= rms * 10 ** (-24 / 20) / (np.sqrt(np.mean(noise ** 2)) + 1e-12)
        return x + rms * 10 ** (-24 / 20) * np.sqrt(2) * np.sin(2 * np.pi * 40 * t) + noise
    raise ValueError(what)


def expected(what, p):
    """does proposal list p show the problem 'what' at the right place?"""
    oct_ = lambda f, g: abs(np.log2(f / g))
    for s in p:
        if what == "mud" and s["kind"] == 0 and s["gainDb"] < 0 and oct_(s["freq"], 300) < 0.6: return True
        if what == "resonance" and s["kind"] == 0 and s["gainDb"] < 0 and oct_(s["freq"], 2560) < 1 / 6: return True
        if what == "harsh" and s["kind"] == 0 and s["gainDb"] < 0 and oct_(s["freq"], 3500) < 0.6: return True
        if what == "dull" and s["gainDb"] > 0 and s["freq"] >= 5000: return True
        if what == "rumble" and s["kind"] == 3: return True
    return False


REGION = {"mud": (150, 450), "harsh": (1800, 5500), "resonance": (2200, 3000), "dull": (5000, 20000), "rumble": (20, 200)}


def response(what, p):
    """summed gain the proposals put into the region of the problem (low cut counts as -6 dB in the rumble region)"""
    lo, hi = REGION[what]; g = 0.0
    for s in p:
        if s["kind"] == 3: g += -6.0 if what == "rumble" else 0.0
        elif lo <= s["freq"] <= hi: g += s["gainDb"]
    return g


def run(cli, x, fs, prof):
    with tempfile.NamedTemporaryFile(suffix=".f32", delete=False) as f:
        x.astype(np.float32).tofile(f); name = f.name
    try:
        out = subprocess.run([cli, name, str(fs), str(prof)], check=True, capture_output=True, text=True).stdout
    finally:
        os.unlink(name)
    return json.loads(out)


def evaluate(cli, key, x, fs, prof, score, rows):
    tests = ["clean", "mud", "resonance", "harsh"]
    if prof != FULLMIX: tests.append("rumble")   # 40 Hz is legitimate bass content in a full mix
    if fs >= 32000: tests.append("dull")         # 16 kHz material has no top octave to lose
    base = None
    for what in tests:
        r = run(cli, degrade(x, fs, what), fs, prof)
        p = r["proposals"]
        if what == "clean":
            broad = [s for s in p if s["title"] in BROAD]
            score["clean_broad"] += len(broad); score["clean_n"] += 1; score["mm"].append(r["mismatchDb"])
            ok = "-"; base = p
        else:
            hit = expected(what, p); score["det"] += hit; score["det_n"] += 1
            # direction: compared with the clean run, the proposals move the right way (>= 1 dB)
            d = response(what, p) - response(what, base)
            if what == "rumble": right = hit            # the low cut is proposed anyway; what counts is that it is there
            else: right = d >= 1.0 if what == "dull" else d <= -1.0 or (hit and not expected(what, base))
            score["dir"] += right
            ok = ("yes" if hit else "NO") + (" / dir ok" if right else " / dir NO")
        desc = "; ".join(f"{s['title']} {s['freq']:.0f} Hz {s['gainDb']:+.1f} dB" for s in p) or "(nothing)"
        rows.append((key, PROFILE_NAMES[prof], what, ok, r["mismatchDb"], desc))
        print(f"{key:14s} {PROFILE_NAMES[prof]:20s} {what:9s} {ok:4s} mm {r['mismatchDb']:4.1f}  {desc}", flush=True)


def new_score():
    return {"det": 0, "det_n": 0, "clean_broad": 0, "clean_n": 0, "dir": 0, "mm": []}


def summary(sc):
    det = sc["det"] / max(1, sc["det_n"]); cb = sc["clean_broad"] / max(1, sc["clean_n"]); dr = sc["dir"] / max(1, sc["det_n"])
    mm = float(np.median(sc["mm"])) if sc["mm"] else 0.0
    return (f"Detected: {sc['det']} / {sc['det_n']} ({det:.0%}). Right direction: {sc['dir']} / {sc['det_n']} ({dr:.0%}). "
            f"Broad proposals on clean material: {cb:.2f} per run. Median mismatch (clean): {mm:.1f} dB.")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", default="build/peq_assist_cli")
    ap.add_argument("--cache", default=os.path.expanduser("~/.cache/sebaudio-assist"))
    ap.add_argument("--report", default="docs/assist_validation.md")
    ap.add_argument("--seconds", type=float, default=30.0)
    ap.add_argument("--vocal-seconds", type=float, default=60.0)
    ap.add_argument("--only", choices=["all", "librosa", "ccmixter"], default="all")
    a = ap.parse_args()
    rows, score = [], new_score()
    if a.only != "ccmixter":
        for key, name, lic, attr, profs in CORPUS:
            x, fs = sf.read(fetch(a.cache, name), dtype="float64", always_2d=True)
            x = x.mean(axis=1)[: int(a.seconds * fs)]
            if fs > 48000: x = resample_poly(x, 48000, fs); fs = 48000
            for prof in profs: evaluate(a.cli, key, x, fs, prof, score, rows)
    # second corpus: ccMixter a cappellas, check half only
    cc_dir = os.path.join(a.cache, "ccmixter"); man_path = os.path.join(cc_dir, "manifest.json")
    cc_rows, cc_score, cc_all, cc_group = [], new_score(), [], {}
    if a.only != "librosa" and os.path.exists(man_path):
        cc_all = json.load(open(man_path))["accepted"]
        for e in cc_all:
            if e["split"] != "check" or not os.path.exists(os.path.join(cc_dir, e["file"])): continue
            x, fs = load_ccmixter(os.path.join(cc_dir, e["file"]), a.vocal_seconds)
            key = f"cc{e['upload_id']}-{e['group'][0]}"
            gs = cc_group.setdefault(e["group"], new_score())
            evaluate(a.cli, key, x, fs, GROUP_PROFILE[e["group"]], gs, cc_rows)
        for gs in cc_group.values():
            for k in cc_score: cc_score[k] += gs[k]
    print("\nlibrosa corpus: " + summary(score))
    if cc_group:
        print("ccMixter check half: " + summary(cc_score))
        for g, gs in sorted(cc_group.items()): print(f"  {g}: " + summary(gs))
    if a.only != "all": return 0   # partial runs do not overwrite the report
    with open(a.report, "w") as f:
        f.write("# Mixing Assist - validation on real recordings\n\n")
        f.write("Generated by `tools/assist/eval_real.py` (audio fetched by script, never committed). Each recording is "
                "analysed clean and with one controlled problem added (see the script). *Detected* = the expected proposal "
                "at the right place.\n\n"
                "*Right direction* = compared with the clean run, the proposals in the problem's region move the right way by "
                ">= 1 dB (more cut / less boost; for 'dull' more boost). This is the fair measure for a tool that judges the "
                "absolute balance of one recording: after '+6 dB harsh' a naturally dark voice can simply be normal. "
                "*Mismatch* = median distance of the clean recording's balance from the profile (100 Hz - 10 kHz).\n\n")
        f.write("## Corpus 1: speech, songs, mixes, snare (librosa example data, CC BY)\n\n")
        f.write(f"**{summary(score)}**\n\n")
        f.write("| recording | profile | problem added | detected / direction | mismatch dB | proposals |\n|---|---|---|---|---|---|\n")
        for r in rows: f.write(f"| {r[0]} | {r[1]} | {r[2]} | {r[3]} | {r[4]:.1f} | {r[5]} |\n")
        f.write("\n## Corpus 2: a cappella vocals from ccMixter (CC BY / CC0), check half\n\n")
        if cc_group:
            f.write("Lead and backing vocals as uploaded by the artists (finished a cappellas, some with effects). The tracks "
                    "are split by artist into a *derive* half (used to set the vocal profiles, `tools/assist/vocal_profiles.py`) "
                    "and a *check* half (scored here only); no artist is in both. Up to 60 s from the first note.\n\n")
            f.write(f"**All: {summary(cc_score)}**\n\n")
            for g, gs in sorted(cc_group.items()): f.write(f"- {g}: {summary(gs)}\n")
            f.write("\n| recording | profile | problem added | detected / direction | mismatch dB | proposals |\n|---|---|---|---|---|---|\n")
            for r in cc_rows: f.write(f"| {r[0]} | {r[1]} | {r[2]} | {r[3]} | {r[4]:.1f} | {r[5]} |\n")
        else:
            f.write("(not run: `tools/assist/fetch_ccmixter.py` has not fetched the tracks)\n")
        f.write("\n## Recordings (attribution)\n\n")
        for key, name, lic, attr, _ in CORPUS: f.write(f"- `{key}`: {attr}. {lic}. File `{name}` of the librosa example data.\n")
        if cc_all:
            f.write("\nccMixter (https://ccmixter.org), fetched by `tools/assist/fetch_ccmixter.py`; licence checked per upload "
                    "from the API metadata (only CC BY and CC0 accepted). Half = which half of the split the track is in.\n\n")
            f.write("| key | group | half | title (file) | artist | licence | page |\n|---|---|---|---|---|---|---|\n")
            for e in sorted(cc_all, key=lambda e: (e["group"], e["split"], e["upload_id"])):
                feat = f" (feat. {e['featuring']})" if e.get("featuring") else ""
                t = (e["title"] + (f" ({e['file_label']})" if e.get("file_label") else "")).replace("|", "/")
                f.write(f"| cc{e['upload_id']}-{e['group'][0]} | {e['group']} | {e['split']} | {t} | {e['artist'].replace('|', '/')}{feat} | "
                        f"[{e['license_name']}]({e['license_url']}) | {e['page_url']} |\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
