#!/usr/bin/env python3
"""Generate the calibration material for Ceiling vs. the reference limiter (48 kHz, 24-bit WAV, stereo).

usage: make_limiter_testset.py outdir
Files (all peaking at -6 dBFS or as stated, so the limiter is driven by its Gain control):
  01_sine_steps.wav     1 kHz sine: -20 dBFS 2 s -> -6 dBFS 2 s -> -20 dBFS 2 s (attack/release step response)
  02_sine_50hz.wav      50 Hz sine at -6 dBFS, 6 s (low-frequency distortion / release interaction)
  03_sine_1k.wav        1 kHz sine at -6 dBFS, 6 s
  04_clicks.wav         isolated 2 ms clicks (+0 dBFS peaks) over a -30 dBFS pink bed, every 500 ms (transient stage)
  05_drums.wav          synthetic drum loop (kick, snare, hats), 120 bpm, 12 s
  06_noise_bursts.wav   dense pink-noise bursts (80 ms on / 170 ms off), 12 s, band-limited to 20 kHz
  07_full_mix.wav       synthetic full mix (drums, bass, chords, pad, noise), 20 s, stereo spread
  08_bass_kick.wav      kick + sustained 40 Hz bass (pumping), 12 s
"""
import sys, os
import numpy as np, soundfile as sf

fs = 48000
rng = np.random.default_rng(1234)

def pink(n):
    w = rng.normal(size=n); X = np.fft.rfft(w); f = np.arange(len(X)); f[0] = 1
    X /= np.sqrt(f); X[np.fft.rfftfreq(n, 1 / fs) > 20000] = 0
    y = np.fft.irfft(X, n); return y / np.max(np.abs(y))

def norm(x, peak_db=-6.0):
    return x * (10 ** (peak_db / 20) / np.max(np.abs(x)))

def stereo(l, r=None): return np.stack([l, l if r is None else r], axis=1)

def drums(sec, bpm=120):
    n = int(sec * fs); t = np.arange(n) / fs; beat = 60 / bpm
    tk = np.mod(t, beat); kick = np.exp(-tk * 18) * np.sin(2 * np.pi * (50 * tk + 120 / 40 * (1 - np.exp(-tk * 40))))
    ts = np.mod(t + beat / 2, 2 * beat); sn = rng.uniform(-1, 1, n)
    snare = np.where(ts < 0.2, np.exp(-ts * 25) * (0.6 * sn + 0.4 * np.sin(2 * np.pi * 190 * ts)), 0) * 0.6
    th = np.mod(t, beat / 4); hat = 0.15 * np.exp(-th * 80) * rng.uniform(-1, 1, n)
    return kick, snare, hat

def main():
    out = sys.argv[1] if len(sys.argv) > 1 else 'limiter_testset'
    os.makedirs(out, exist_ok=True)
    def w(name, x): sf.write(os.path.join(out, name), x.astype(np.float64), fs, subtype='PCM_24'); print(name)
    t = np.arange(6 * fs) / fs; s = np.sin(2 * np.pi * 1000 * t)
    env = np.where(t < 2, 10 ** (-20 / 20), np.where(t < 4, 10 ** (-6 / 20), 10 ** (-20 / 20)))
    w('01_sine_steps.wav', stereo(s * env))
    w('02_sine_50hz.wav', stereo(10 ** (-6 / 20) * np.sin(2 * np.pi * 50 * t)))
    w('03_sine_1k.wav', stereo(10 ** (-6 / 20) * s))
    n = 6 * fs; bed = pink(n) * 10 ** (-30 / 20); c = np.zeros(n)
    for k in range(int(fs * 0.25), n, fs // 2): c[k:k + 96] = np.hanning(96) * np.sign(np.sin(np.arange(96) / 3))
    w('04_clicks.wav', stereo(bed + c))
    k, sn, h = drums(12); w('05_drums.wav', stereo(norm(k + sn + h), norm(k + 0.8 * sn + 1.2 * h)))
    n = 12 * fs; gate = (np.mod(np.arange(n) / fs, 0.25) < 0.08).astype(float)
    w('06_noise_bursts.wav', stereo(norm(pink(n) * (gate + 0.05)), norm(pink(n) * (gate + 0.05))))
    n = 20 * fs; t = np.arange(n) / fs; k, sn, h = drums(20)
    bass = 0.35 * np.sin(2 * np.pi * 55 * t) * (0.6 + 0.4 * np.sin(2 * np.pi * 0.5 * t))
    chords = 0.12 * sum(np.sin(2 * np.pi * f * t) for f in (261.6, 329.6, 392.0)) * (np.mod(t, 2) < 1.8)
    pad = 0.05 * pink(n)
    w('07_full_mix.wav', stereo(norm(k + sn + h + bass + chords + pad), norm(k + 0.8 * sn + 1.2 * h + bass + 0.7 * chords + pad)))
    n = 12 * fs; t = np.arange(n) / fs; k, _, _ = drums(12)
    w('08_bass_kick.wav', stereo(norm(k + 0.5 * np.sin(2 * np.pi * 40 * t))))

if __name__ == '__main__': main()
