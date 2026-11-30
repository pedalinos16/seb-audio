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

def make_click(out):
    """music + clicks (1-40 samples, -20..-3 dBFS, as behaviour target C1); speech + mouth clicks (high-passed bursts)"""
    cases = []
    for src in sorted((ROOT / "clean").glob("*.wav")):
        x, rate = sf.read(src, always_2d=True); m = x.mean(axis=1); rng = np.random.default_rng(len(src.stem) * 13)
        mouth = src.stem.startswith("speech")
        d = np.zeros(len(m)); clicks = []
        n_clicks = 40 if mouth else 60
        while len(clicks) < n_clicks:
            pos = int(rng.uniform(0.3 * FS, len(m) - 0.3 * FS))
            if any(abs(pos - c[0]) < 0.05 * FS for c in clicks): continue
            if mouth:
                ln = int(rng.uniform(10, 61)); amp = 10 ** (rng.uniform(-32, -20) / 20)
                v = amp * np.exp(-3.0 * np.arange(ln) / ln) * rng.uniform(-1, 1, ln); v = np.diff(np.concatenate([[0.0], v]))
            else:
                ln = int(rng.uniform(1, 41)); amp = 10 ** (rng.uniform(-20, -3) / 20)
                v = amp * np.exp(-3.0 * np.arange(ln) / ln) * np.concatenate([[1.0], rng.uniform(-1, 1, ln - 1)]) * rng.choice([-1, 1])
            d[pos:pos + ln] += v; clicks.append([pos, ln])
        name = f"{src.stem}__{'mouth' if mouth else 'clicks'}"; case = out / "click" / name; case.mkdir(parents=True, exist_ok=True)
        sf.write(case / "clean.wav", m, FS, subtype="FLOAT"); sf.write(case / "damage.wav", d, FS, subtype="FLOAT")
        sf.write(case / "input.wav", m + d, FS, subtype="FLOAT")
        (case / "meta.json").write_text(json.dumps({"module": "click", "source": src.stem, "mouth": mouth, "clicks": clicks}, indent=0)); cases.append(name)
    print(f"click: {len(cases)} cases")

def make_crackle(out):
    """dense crackle (300 events / s, 1-8 samples, peaks -40..-20 and -32..-12 dBFS) on every clean recording"""
    cases = []
    for src in sorted((ROOT / "clean").glob("*.wav")):
        x, rate = sf.read(src, always_2d=True); m = x.mean(axis=1)
        for lo in (-40, -32):
            rng = np.random.default_rng(len(src.stem) * 17 + lo); d = np.zeros(len(m)); pos = 2400
            while pos + 20 < len(m):
                ln = 1 + int(rng.uniform() * 7); amp = 10 ** ((lo + 20 * rng.uniform()) / 20) * rng.choice([-1, 1])
                v = amp * np.exp(-2.0 * np.arange(ln) / ln) * np.concatenate([[1.0], rng.uniform(-1, 1, ln - 1)]); d[pos:pos + ln] += v
                pos += int(FS / 300 * (0.3 + 1.4 * rng.uniform()))
            name = f"{src.stem}__crackle{-lo}"; case = out / "crackle" / name; case.mkdir(parents=True, exist_ok=True)
            sf.write(case / "clean.wav", m, FS, subtype="FLOAT"); sf.write(case / "damage.wav", d, FS, subtype="FLOAT"); sf.write(case / "input.wav", m + d, FS, subtype="FLOAT")
            (case / "meta.json").write_text(json.dumps({"module": "crackle", "source": src.stem, "level_lo": lo})); cases.append(name)
    print(f"crackle: {len(cases)} cases")

def make_clip(out):
    """hard (digital) clipping at -1 / -3 / -6 / -10 dB below the recording's peak (peak first set to -0.5 dBFS)"""
    cases = []
    for src in sorted((ROOT / "clean").glob("*.wav")):
        x, rate = sf.read(src, always_2d=True); m = x.mean(axis=1); m = m * (10 ** (-0.5 / 20) / np.max(np.abs(m)))
        for depth in (1, 3, 6, 10):
            th = np.max(np.abs(m)) * 10 ** (-depth / 20); y = np.clip(m, -th, th)
            name = f"{src.stem}__clip{depth}"; case = out / "clip" / name; case.mkdir(parents=True, exist_ok=True)
            sf.write(case / "clean.wav", m, FS, subtype="FLOAT"); sf.write(case / "input.wav", y, FS, subtype="FLOAT")
            (case / "meta.json").write_text(json.dumps({"module": "clip", "source": src.stem, "depth_db": depth, "threshold": float(th)})); cases.append(name)
    print(f"clip: {len(cases)} cases")

def noise_wave(kind, n, rng):
    """white / pink (Kellet filter) / fan (low-passed rumble + whine at 1.2 kHz and 2.4 kHz) - as Fix/Noise/tests"""
    from scipy.signal import lfilter
    w = rng.normal(0, 1, n)
    if kind == "white": return w
    if kind == "pink":
        b = [0.049922035, -0.095993537, 0.050612699, -0.004408786]; a = [1, -2.494956002, 2.017265875, -0.522189400]
        return lfilter(b, a, w)
    t = np.arange(n) / FS
    return 3 * lfilter([0.05], [1, -0.95], w) + 0.25 * np.sin(2 * np.pi * 1200 * t) + 0.12 * np.sin(2 * np.pi * 2400 * t + 1)

def make_noise(out):
    """every clean recording + white / pink / fan noise at 0 / 10 / 20 dB SNR (speech: re. the active level)"""
    cases = []
    for src in sorted((ROOT / "clean").glob("*.wav")):
        x, rate = sf.read(src, always_2d=True); m = x.mean(axis=1)
        fr = np.array([np.mean(m[i:i + 960] ** 2) for i in range(0, len(m) - 960, 960)]); act = np.mean(fr[fr > fr.max() * 1e-3])
        for kind in ("white", "pink", "fan"):
            rng = np.random.default_rng(len(src.stem) + len(kind)); nz = noise_wave(kind, len(m), rng)
            for snr in (0, 10, 20):
                d = nz * np.sqrt(act * 10 ** (-snr / 10) / np.mean(nz ** 2))
                name = f"{src.stem}__{kind}{snr}"; case = out / "noise" / name; case.mkdir(parents=True, exist_ok=True)
                sf.write(case / "clean.wav", m, FS, subtype="FLOAT"); sf.write(case / "damage.wav", d, FS, subtype="FLOAT"); sf.write(case / "input.wav", m + d, FS, subtype="FLOAT")
                nl = noise_wave(kind, 5 * FS, np.random.default_rng(1000 + len(kind)))   # separate 5 s noise-only take for LEARN
                sf.write(case / "noise_only.wav", nl * np.sqrt(np.mean(d ** 2) / np.mean(nl ** 2)), FS, subtype="FLOAT")
                (case / "meta.json").write_text(json.dumps({"module": "noise", "source": src.stem, "kind": kind, "snr": snr})); cases.append(name)
    print(f"noise: {len(cases)} cases")

MODULES = {"hum": make_hum, "plosive": make_plosive, "breath": make_breath, "click": make_click, "crackle": make_crackle, "clip": make_clip, "noise": make_noise}

if __name__ == "__main__":
    out = ROOT / "corrupted"
    for m in (sys.argv[1:] or MODULES):
        MODULES[m](out)
