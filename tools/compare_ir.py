#!/usr/bin/env python3
"""Compare two impulse responses (mine vs. reference), 20 Hz - 20 kHz.

usage: compare_ir.py mine.wav reference.wav [--plot out.png] [--align]
Prints max/RMS magnitude difference (dB), phase difference (deg, after removing a pure
delay when --align is given) and the null-test residual level (dB rel. reference).
Targets: |mag diff| < 0.1 dB, residual < -60 dB.
"""
import argparse, sys
import numpy as np
import soundfile as sf

def load(path):
    x, fs = sf.read(path, dtype='float64', always_2d=True)
    return x[:, 0], fs

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('mine'); ap.add_argument('reference')
    ap.add_argument('--plot'); ap.add_argument('--align', action='store_true',
                    help='remove integer+fractional delay difference before phase/null comparison')
    a = ap.parse_args()
    x, fs1 = load(a.mine); y, fs2 = load(a.reference)
    if fs1 != fs2: sys.exit(f'sample rates differ: {fs1} vs {fs2}')
    fs = fs1
    n = 1 << int(np.ceil(np.log2(max(len(x), len(y)))))
    X = np.fft.rfft(x, n); Y = np.fft.rfft(y, n)
    f = np.fft.rfftfreq(n, 1 / fs)
    band = (f >= 20) & (f <= min(20000, 0.49 * fs))
    eps = 1e-12
    mag = 20 * np.log10((np.abs(X) + eps) / (np.abs(Y) + eps))
    if a.align:
        # estimate delay by cross-correlation peak, then refine via phase slope
        c = np.fft.irfft(X * np.conj(Y), n); d = int(np.argmax(np.abs(c)))
        if d > n // 2: d -= n
        X = X * np.exp(2j * np.pi * f * d / fs)
        ph = np.unwrap(np.angle(X[band] / (Y[band] + eps)))
        slope = np.polyfit(2 * np.pi * f[band] / fs, ph, 1)[0]
        X = X * np.exp(-1j * slope * 2 * np.pi * f / fs)
        print(f'alignment: {d} samples + {-slope:.3f} fractional')
    phase = np.degrees(np.angle(X / (Y + eps)))
    resid = np.fft.irfft((X - Y) * band, n); ref = np.fft.irfft(Y * band, n)
    rdb = 10 * np.log10((np.sum(resid ** 2) + 1e-30) / (np.sum(ref ** 2) + 1e-30))
    # ignore points where both are deep in the stopband for the dB statistics
    valid = band & (np.abs(Y) > 1e-3)
    print(f'fs = {fs} Hz, FFT {n}')
    print(f'magnitude diff : max {np.max(np.abs(mag[valid])):.4f} dB, rms {np.sqrt(np.mean(mag[valid] ** 2)):.4f} dB')
    print(f'phase diff     : max {np.max(np.abs(phase[valid])):.3f} deg, rms {np.sqrt(np.mean(phase[valid] ** 2)):.3f} deg')
    print(f'null residual  : {rdb:.1f} dB (rel. reference, 20 Hz-20 kHz)')
    ok = np.max(np.abs(mag[valid])) < 0.1 and rdb < -60
    print('RESULT:', 'PASS' if ok else 'FAIL (target <0.1 dB and residual < -60 dB)')
    if a.plot:
        import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
        fig, ax = plt.subplots(2, 1, sharex=True, figsize=(9, 6))
        ax[0].semilogx(f[band], mag[band]); ax[0].set_ylabel('mag diff (dB)'); ax[0].grid(True, which='both', alpha=.3)
        ax[1].semilogx(f[band], phase[band]); ax[1].set_ylabel('phase diff (deg)'); ax[1].set_xlabel('Hz')
        ax[1].grid(True, which='both', alpha=.3); fig.tight_layout(); fig.savefig(a.plot, dpi=120)
        print('plot written to', a.plot)
    return 0 if ok else 1

if __name__ == '__main__':
    sys.exit(main())
