#!/usr/bin/env python3
"""Dry vs. wet analysis for Ess.

usage: analyze_deess.py dry.wav wet.wav [--gr gr.f32 --frame-ms 5] [--plot out.png]
Prints overall/HF level change and plots: waveform, gain reduction over time, and the
long-term spectrum difference (wet - dry) in dB. wet must be latency-compensated
(ess_render does that).
"""
import argparse, sys
import numpy as np, soundfile as sf

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('dry'); ap.add_argument('wet')
    ap.add_argument('--gr'); ap.add_argument('--frame-ms', type=float, default=5.0)
    ap.add_argument('--plot')
    a = ap.parse_args()
    d, fs = sf.read(a.dry, always_2d=True); w, fs2 = sf.read(a.wet, always_2d=True)
    if fs != fs2: sys.exit('sample rates differ')
    d = d.mean(axis=1); w = w.mean(axis=1); n = min(len(d), len(w)); d, w = d[:n], w[:n]
    nfft = 4096
    def ltas(x):
        frames = [x[i:i + nfft] * np.hanning(nfft) for i in range(0, len(x) - nfft, nfft // 2)]
        return np.mean(np.abs(np.fft.rfft(frames, axis=1)) ** 2, axis=0)
    f = np.fft.rfftfreq(nfft, 1 / fs)
    diff = 10 * np.log10((ltas(w) + 1e-20) / (ltas(d) + 1e-20))
    for lo, hi in [(20, 2000), (2000, 5000), (5000, 10000), (10000, fs / 2)]:
        m = (f >= lo) & (f < hi)
        if m.any(): print(f'{lo:>6.0f}-{hi:<6.0f} Hz: {np.mean(diff[m]):+.2f} dB')
    print(f'overall level change: {10*np.log10(np.sum(w**2)/np.sum(d**2)):+.2f} dB')
    gr = np.fromfile(a.gr, dtype=np.float32) if a.gr else None
    if gr is not None: print(f'gain reduction: max {gr.max():.1f} dB, frames > 1 dB: {100*np.mean(gr > 1):.1f} %')
    if a.plot:
        import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
        fig, ax = plt.subplots(3, 1, figsize=(11, 8))
        t = np.arange(n) / fs
        ax[0].plot(t, d, lw=.4, label='dry'); ax[0].plot(t, w, lw=.4, alpha=.7, label='wet'); ax[0].legend(); ax[0].set_ylabel('signal')
        if gr is not None:
            tg = np.arange(len(gr)) * a.frame_ms / 1000
            ax[1].fill_between(tg, 0, -gr, color='tab:red', alpha=.6); ax[1].set_ylabel('gain reduction (dB)')
        ax[1].set_xlim(0, t[-1])
        ax[2].semilogx(f[1:], diff[1:]); ax[2].set_xlabel('Hz'); ax[2].set_ylabel('wet - dry (dB)'); ax[2].grid(True, which='both', alpha=.3)
        fig.tight_layout(); fig.savefig(a.plot, dpi=110); print('plot:', a.plot)

if __name__ == '__main__':
    main()
