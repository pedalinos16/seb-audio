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

def plosive_wave(ms, rng, rate=FS):
    """pop: fast rise, exponential decay, low-frequency sine + low-passed noise (same model as Fix/Common/TestSignals.h)"""
    n = max(8, int(ms * 1e-3 * rate)); t = np.arange(n) / rate
    f0, rise, tau = 25 + 45 * rng.uniform(), 0.002 + 0.004 * rng.uniform(), 0.25 * ms * 1e-3
    w = (1 - np.exp(-t / rise)) * np.exp(-t / tau) * (0.5 + 0.5 * np.cos(np.pi * (np.arange(n) + 0.5) / n))
    from scipy.signal import lfilter
    a = 1 - np.exp(-2 * np.pi * 120 / rate); noise = lfilter([a], [1, a - 1], lfilter([a], [1, a - 1], rng.uniform(-1, 1, n)))
    x = w * (np.sin(2 * np.pi * f0 * t) + 2.0 * noise)
    return x / (np.max(np.abs(x)) + 1e-12)

def make_plosive(out):
    from scipy.signal import butter, sosfilt
    cases = []
    vb_sos = butter(2, [150, 3000], "bandpass", fs=FS, output="sos"); lf_sos = butter(4, [20, 80], "bandpass", fs=FS, output="sos")
    for src in sorted((ROOT / "clean").glob("speech_*.wav")):
        x, rate = sf.read(src, always_2d=True); m = x.mean(axis=1)
        vb = sosfilt(vb_sos, m); avg = np.mean(vb ** 2); lfc = sosfilt(lf_sos, m); lf_avg = np.mean(lfc ** 2)
        for seed in (1, 2):
            rng = np.random.default_rng(seed * 100 + len(src.stem))
            d = np.zeros(len(m)); bursts = []; pos = int(0.8 * FS)
            while pos + int(0.2 * FS) < len(m):
                ms = 10 + 70 * rng.uniform(); p = plosive_wave(ms, rng)
                # behaviour target P1: the pop's 20-80 Hz power stands 10-25 dB above the recording's own LF there (and is at least
                # 6 dB below the voice band - real pops hit hard)
                a, b = max(0, pos - 2400), min(len(m), pos + len(p) + 2400)
                lf_here = max(np.mean(lfc[a:b] ** 2), 0.1 * lf_avg); pv = max(np.mean(vb[pos:pos + len(p)] ** 2), 0.3 * avg)
                target = max(lf_here * 10 ** ((10 + 15 * rng.uniform()) / 10), pv * 10 ** (-6 / 10))
                g = np.sqrt(target / np.mean(sosfilt(lf_sos, p) ** 2))
                d[pos:pos + len(p)] += g * p; bursts.append([pos, len(p)])
                pos += int((1.2 + 0.6 * rng.uniform()) * FS)
            name = f"{src.stem}__pops{seed}"; case = out / "plosive" / name; case.mkdir(parents=True, exist_ok=True)
            sf.write(case / "clean.wav", m, FS, subtype="FLOAT"); sf.write(case / "damage.wav", d, FS, subtype="FLOAT")
            sf.write(case / "input.wav", m + d, FS, subtype="FLOAT")
            (case / "meta.json").write_text(json.dumps({"module": "plosive", "source": src.stem, "bursts": bursts}, indent=0)); cases.append(name)
    print(f"plosive: {len(cases)} cases")

def breath_wave(ms, rng, rate=FS):
    """breath: noise 300 Hz-5 kHz plus a broad resonance near 1.5 kHz (Q 0.9), smooth envelope, unit RMS
    (same model as Fix/Common/TestSignals.h)"""
    n = max(16, int(ms * 1e-3 * rate)); v = rng.uniform(-1, 1, n); x = np.zeros(n)
    w0 = np.tan(np.pi * 1500 / rate); k = 1 / 0.9; a1 = 1 / (1 + w0 * (w0 + k)); a2 = w0 * a1; a3 = w0 * a2
    aHp = np.exp(-2 * np.pi * 300 / rate); aLp = 1 - np.exp(-2 * np.pi * 5000 / rate)
    s1 = s2 = hp = lp = prev = 0.0
    for i in range(n):
        hp = aHp * (hp + v[i] - prev); prev = v[i]; lp += aLp * (hp - lp)
        v3 = lp - s2; v1 = a1 * s1 + a2 * v3; v2 = s2 + a2 * s1 + a3 * v3; s1 = 2 * v1 - s1; s2 = 2 * v2 - s2
        x[i] = np.sin(np.pi * (i + 0.5) / n) ** 0.7 * (0.6 * lp + 0.8 * k * v1)
    return x / (np.sqrt(np.mean(x ** 2)) + 1e-12)

def make_breath(out):
    """speech phrases (cut from the clean recordings at their quietest points) with a breath inserted between them"""
    cases = []
    for src in sorted((ROOT / "clean").glob("speech_*.wav")):
        x, rate = sf.read(src, always_2d=True); m = x.mean(axis=1)
        win = 960
        fr = np.array([np.mean(m[i:i + win] ** 2) for i in range(0, len(m) - win, win)])
        rms = np.sqrt(np.mean(fr[fr > fr.max() * 1e-3]))   # active speech level (frames within 30 dB of the loudest)
        e = np.array([np.mean(m[i:i + win] ** 2) for i in range(0, len(m) - win, win // 2)])
        rng = np.random.default_rng(len(src.stem) * 7)
        cuts, last = [], 0
        for i in np.argsort(e):   # quietest 20 ms windows, at least 1.2 s apart
            p = i * win // 2 + win // 2
            if p > 0.8 * FS and p < len(m) - 0.8 * FS and all(abs(p - c) > 1.2 * FS for c in cuts): cuts.append(p)
            if len(cuts) >= 8: break
        cuts = sorted(cuts)
        clean, dmg, breaths, pos = [], [], [], 0
        floor = rng.normal(0, 10 ** (-75 / 20), 1)   # placeholder for the noise of the gap
        prev = 0
        for c in cuts + [len(m)]:
            seg = m[prev:c]; clean.append(seg); dmg.append(np.zeros(len(seg))); pos += len(seg); prev = c
            if c == len(m): break
            gap1, gap2 = int(0.12 * FS), int((0.12 + 0.15 * rng.uniform()) * FS)
            blen = 250 + 250 * rng.uniform(); b = breath_wave(blen, rng) * rms * 10 ** ((-12 - 13 * rng.uniform()) / 20)   # 12-25 dB below the active speech level
            n = gap1 + len(b) + gap2; noise = rng.normal(0, 10 ** (-75 / 20), n)
            clean.append(noise); d = np.zeros(n); d[gap1:gap1 + len(b)] = b; dmg.append(d)
            breaths.append([pos + gap1, len(b), float(20 * np.log10(np.sqrt(np.mean(b ** 2))))]); pos += n
        c_all, d_all = np.concatenate(clean), np.concatenate(dmg)
        name = f"{src.stem}__breaths"; case = out / "breath" / name; case.mkdir(parents=True, exist_ok=True)
        sf.write(case / "clean.wav", c_all, FS, subtype="FLOAT"); sf.write(case / "damage.wav", d_all, FS, subtype="FLOAT")
        sf.write(case / "input.wav", c_all + d_all, FS, subtype="FLOAT")
        (case / "meta.json").write_text(json.dumps({"module": "breath", "source": src.stem, "breaths": breaths}, indent=0)); cases.append(name)
    print(f"breath: {len(cases)} cases")

MODULES = {"hum": make_hum, "plosive": make_plosive, "breath": make_breath}

if __name__ == "__main__":
    out = ROOT / "corrupted"
    for m in (sys.argv[1:] or MODULES):
        MODULES[m](out)
