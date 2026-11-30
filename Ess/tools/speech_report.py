#!/usr/bin/env python3
"""Real-speech de-essing statistics (T16).

Speech: LibriSpeech (CC BY 4.0, https://www.openslr.org/12/) utterances as redistributed in the
librosa example-data repository (https://github.com/librosa/data, audio/*.hq.ogg + attribution .txt):
  198-209-0000  "Sense and Sensibility" ch.18, read by Heather Barnett
  3436-172162-0000 "The Age of Chivalry" ch. IX, read by Anders Lankford
  5703-47212-0000 "The Ashiel Mystery" ch. XVI, read by Garth Comira
The files are 16 kHz (content < 8 kHz); they are resampled to 48 kHz and normalised to -3 dBFS peak.

Segmentation (documented, deliberately simple), 10 ms frames, hop 5 ms on the dry signal:
  * sibilant (/s/, /ʃ/-like): frame energy > -50 dBFS, energy 3.5-8 kHz minus energy < 2 kHz >= +3 dB,
    spectral flatness in 3.5-8 kHz >= 0.25, normalised autocorrelation peak (2-12.5 ms) < 0.4
  * vowel: energy > -40 dBFS, HF-LF ratio <= -15 dB, autocorrelation peak >= 0.6
Reduction per frame = dry level - wet level (wet latency-compensated by ess_render).
usage: speech_report.py SPEECH_DIR ESS_RENDER_BIN [--thr -35] [--mode vocal|allround]
"""
import argparse, glob, os, subprocess, sys, tempfile
import numpy as np, soundfile as sf
from scipy.signal import resample_poly

def frames(x, fs, win=0.010, hop=0.005):
    n, h = int(win * fs), int(hop * fs)
    return np.array([x[i:i + n] for i in range(0, len(x) - n, h)])

def classify(fr, fs):
    nfft = 1024; w = np.hanning(fr.shape[1])
    X = np.abs(np.fft.rfft(fr * w, nfft, axis=1)) ** 2; f = np.fft.rfftfreq(nfft, 1 / fs)
    e = 10 * np.log10(np.mean(fr ** 2, axis=1) + 1e-20)
    hf = (f >= 3500) & (f < 8000); lf = f < 2000
    ratio = 10 * np.log10((X[:, hf].sum(1) + 1e-20) / (X[:, lf].sum(1) + 1e-20))
    flat = np.exp(np.mean(np.log(X[:, hf] + 1e-20), 1)) / (np.mean(X[:, hf], 1) + 1e-20)
    per = []
    for x in fr:
        x = x - x.mean(); ac = np.correlate(x, x, 'full')[len(x) - 1:]
        l0, l1 = int(0.002 * fs), min(len(x) - 1, int(0.0125 * fs))
        per.append(ac[l0:l1].max() / (ac[0] + 1e-20))
    per = np.array(per)
    sib = (e > -50) & (ratio >= 3) & (flat >= 0.25) & (per < 0.4)
    vow = (e > -40) & (ratio <= -15) & (per >= 0.6)
    return sib, vow, e

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('dir'); ap.add_argument('bin')
    ap.add_argument('--thr', type=float, default=-35); ap.add_argument('--mode', default='vocal')
    ap.add_argument('--hp', type=float, default=3500); ap.add_argument('--range', type=float, default=12)
    a = ap.parse_args()
    fs = 48000; allS, allV = [], []
    for path in sorted(glob.glob(os.path.join(a.dir, '*.hq.ogg'))):
        x, sr = sf.read(path); x = resample_poly(x, fs // 1000, sr // 1000); x = x / np.max(np.abs(x)) * 10 ** (-3 / 20)
        with tempfile.TemporaryDirectory() as td:
            x.astype(np.float32).tofile(f'{td}/in.f32')
            subprocess.run([a.bin, f'{td}/in.f32', f'{td}/out.f32', f'{td}/gr.f32', '--fs', str(fs), '--mode', a.mode,
                            '--thr', str(a.thr), '--hp', str(a.hp), '--range', str(a.range)], check=True, capture_output=True)
            y = np.fromfile(f'{td}/out.f32', dtype=np.float32).astype(float)
        fd, fw = frames(x, fs), frames(y, fs)
        sib, vow, e = classify(fd, fs)
        red = 10 * np.log10((np.mean(fd ** 2, 1) + 1e-20) / (np.mean(fw ** 2, 1) + 1e-20))
        allS += list(red[sib]); allV += list(red[vow])
        print(f'{os.path.basename(path)}: {sib.sum()} sibilant frames, median reduction {np.median(red[sib]) if sib.any() else float("nan"):.2f} dB; '
              f'{vow.sum()} vowel frames, median {np.median(red[vow]):.2f} dB, 95th pct {np.percentile(red[vow], 95):.2f} dB')
    allS, allV = np.array(allS), np.array(allV)
    print(f'ALL ({a.mode}, thr {a.thr} dB): sibilant median {np.median(allS):.2f} dB (n={len(allS)}), '
          f'vowel median {np.median(allV):.2f} dB, vowel 95th pct {np.percentile(allV, 95):.2f} dB (n={len(allV)})')

if __name__ == '__main__':
    main()
