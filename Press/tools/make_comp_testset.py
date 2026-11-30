#!/usr/bin/env python3
"""Calibration material for Press vs. the reference compressor (48 kHz, 24-bit, stereo).

usage: make_comp_testset.py outdir
  01_steps_1k.wav       1 kHz sine: -30 dBFS 2 s, -20 dBFS 2 s (+10 dB step), -30 dBFS 3 s (-10 dB step)   -> ballistics
  02_staircase_1k.wav   1 kHz sine from -60 to 0 dBFS in 2 dB steps of 1 s                                -> static curve
  03_steps_100hz.wav    as 01 at 100 Hz                                                                   -> LF behaviour
  04_drums.wav          synthetic drum loop, peaks -6 dBFS, 12 s                                          -> punch, release
  05_sustained.wav      pad / organ-like chord with slow swells, 12 s                                     -> auto release (slow)
  06_percussive.wav     short hits every 125 ms, 12 s                                                     -> auto release (fast)
  07_vocalish.wav       vowel-like formant source with syllable envelope, 12 s                            -> vocal styles
  08_full_mix.wav       drums + bass + chords + noise, 20 s                                               -> bus / mastering
"""
import sys, os
import numpy as np, soundfile as sf
fs = 48000; rng = np.random.default_rng(99)
def st(x, y=None): return np.stack([x, x if y is None else y], axis=1)
def norm(x, db=-6): return x * 10 ** (db / 20) / np.max(np.abs(x))
def seg(f, levels):
    out, ph = [], 0.0
    for db, sec in levels:
        n = int(sec * fs); t = np.arange(n); out.append(10 ** (db / 20) * np.sin(ph + 2 * np.pi * f * t / fs)); ph += 2 * np.pi * f * n / fs
    return np.concatenate(out)
def drums(sec):
    n = int(sec * fs); t = np.arange(n) / fs; tk = np.mod(t, 0.5)
    kick = np.exp(-tk * 18) * np.sin(2 * np.pi * (50 * tk + 3 * (1 - np.exp(-tk * 40))))
    ts = np.mod(t + 0.25, 1.0); snare = np.where(ts < 0.2, np.exp(-ts * 25) * (0.6 * rng.uniform(-1, 1, n) + 0.4 * np.sin(2 * np.pi * 190 * ts)), 0) * 0.6
    th = np.mod(t, 0.125); hat = 0.15 * np.exp(-th * 80) * rng.uniform(-1, 1, n)
    return kick + snare + hat
def main():
    out = sys.argv[1] if len(sys.argv) > 1 else 'comp_testset'; os.makedirs(out, exist_ok=True)
    def w(name, x): sf.write(os.path.join(out, name), x, fs, subtype='PCM_24'); print(name)
    w('01_steps_1k.wav', st(seg(1000, [(-30, 2), (-20, 2), (-30, 3)])))
    w('02_staircase_1k.wav', st(seg(1000, [(db, 1) for db in range(-60, 1, 2)])))
    w('03_steps_100hz.wav', st(seg(100, [(-30, 2), (-20, 2), (-30, 3)])))
    w('04_drums.wav', st(norm(drums(12))))
    n = 12 * fs; t = np.arange(n) / fs
    pad = sum(np.sin(2 * np.pi * f * t + rng.uniform(0, 6)) for f in (130.8, 164.8, 196.0, 261.6)) * (0.6 + 0.4 * np.sin(2 * np.pi * 0.15 * t))
    w('05_sustained.wav', st(norm(pad)))
    hits = np.exp(-np.mod(t, 0.125) * 40) * rng.normal(0, 1, n); w('06_percussive.wav', st(norm(hits)))
    f0 = 180 * (1 + 0.1 * np.sin(2 * np.pi * 0.7 * t)); src = np.sign(np.sin(2 * np.pi * np.cumsum(f0) / fs))
    from scipy.signal import lfilter
    v = sum(lfilter([1], [1, -2 * 0.97 * np.cos(2 * np.pi * F / fs), 0.97 ** 2], src) * g for F, g in ((700, 1), (1200, 0.5), (2600, 0.25)))
    syl = np.clip(np.sin(2 * np.pi * 3 * t), 0, 1) ** 0.5 * (0.5 + 0.5 * rng.uniform(0.3, 1, 1)[0])
    w('07_vocalish.wav', st(norm(v * syl)))
    n = 20 * fs; t = np.arange(n) / fs; d = drums(20)
    mix = d + 0.35 * np.sin(2 * np.pi * 55 * t) + 0.1 * sum(np.sin(2 * np.pi * f * t) for f in (261.6, 329.6, 392)) + 0.03 * rng.normal(0, 1, n)
    w('08_full_mix.wav', st(norm(mix), norm(mix * 0.9 + 0.02 * rng.normal(0, 1, n))))
if __name__ == '__main__': main()
