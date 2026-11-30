#!/usr/bin/env python3
"""Compare a dry file, my render (Ceiling) and a reference render at matched gain / ceiling.

usage:
  compare_limiter.py dry.wav ref.wav --mine mine.wav            [--out report_dir]
  compare_limiter.py dry.wav ref.wav --render build/Ceiling/ceiling_render --style Modern --gain 6 --ceiling -1 [...]
     (renders 'mine' itself with the same settings; any ceiling_render option after --render is passed through)

Steps: both renders are aligned to the dry file (cross-correlation, removes the reference's latency), the gain reduction
is estimated as 20 log10(|render| / |dry * gain|) on 5 ms RMS frames, and the report contains:
  gr.png        gain reduction over time: mine vs reference (+ difference statistics)
  transients.png zoom on the 4 largest transients (dry*gain, mine, reference)
  spectra.png   long-term spectra and their difference to the dry signal
  summary.txt   peak / true peak / integrated loudness / LRA / crest factor / GR mean & spread / GR-curve RMS difference
"""
import argparse, os, subprocess, sys, tempfile
import numpy as np, soundfile as sf

def kweight(x, fs):
    from scipy.signal import lfilter
    f0, G, Q = 1681.974450955533, 3.999843853973347, 0.7071752369554196
    K = np.tan(np.pi * f0 / fs); Vh = 10 ** (G / 20); Vb = Vh ** 0.4996667741545416; a0 = 1 + K / Q + K * K
    b1 = [(Vh + Vb * K / Q + K * K) / a0, 2 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0]; a1 = [1, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0]
    f0, Q = 38.13547087602444, 0.5003270373238773; K = np.tan(np.pi * f0 / fs); a0 = 1 + K / Q + K * K
    b2 = [1, -2, 1]; a2 = [1, 2 * (K * K - 1) / a0, (1 - K / Q + K * K) / a0]
    return lfilter(b2, a2, lfilter(b1, a1, x, axis=0), axis=0)

def loudness(x, fs):
    y = kweight(x, fs); blk, hop = int(0.4 * fs), int(0.1 * fs)
    e = np.array([np.sum(np.mean(y[i:i + blk] ** 2, axis=0)) for i in range(0, len(y) - blk, hop)])
    if len(e) == 0: return -np.inf, 0.0
    l = -0.691 + 10 * np.log10(e + 1e-30); g = e[l > -70]
    if len(g) == 0: return -np.inf, 0.0
    rel = -0.691 + 10 * np.log10(np.mean(g)) - 10; I = -0.691 + 10 * np.log10(np.mean(e[(l > -70) & (l > rel)]))
    bs = int(3 * fs); es = np.array([np.sum(np.mean(y[i:i + bs] ** 2, axis=0)) for i in range(0, len(y) - bs, hop)])
    ls = -0.691 + 10 * np.log10(es + 1e-30); ls = ls[ls > -70]
    if len(ls) < 2: return I, 0.0
    ls = ls[ls > -0.691 + 10 * np.log10(np.mean(10 ** ((ls + 0.691) / 10))) - 20]
    return I, float(np.percentile(ls, 95) - np.percentile(ls, 10))

def true_peak(x):
    from scipy.signal import resample_poly
    return 20 * np.log10(np.max(np.abs(resample_poly(x, 4, 1, axis=0))) + 1e-30)

def align(ref, x):
    n = min(len(ref), len(x), 1 << 18); a = ref[:n].mean(axis=1); b = x[:n].mean(axis=1)
    N = 1 << int(np.ceil(np.log2(2 * n))); c = np.fft.irfft(np.fft.rfft(b, N) * np.conj(np.fft.rfft(a, N)), N)
    lag = int(np.argmax(np.abs(c))); lag = lag - N if lag > N // 2 else lag
    if lag > 0: x = x[lag:]
    elif lag < 0: x = np.concatenate([np.zeros((-lag, x.shape[1])), x])
    m = min(len(ref), len(x)); return x[:m], lag

def gr_curve(dry_g, y, fs, ms=5.0):
    f = int(fs * ms / 1000); n = (min(len(dry_g), len(y)) // f) * f
    a = np.sqrt(np.mean(dry_g[:n].reshape(-1, f, dry_g.shape[1]) ** 2, axis=(1, 2)) + 1e-20)
    b = np.sqrt(np.mean(y[:n].reshape(-1, f, y.shape[1]) ** 2, axis=(1, 2)) + 1e-20)
    gr = 20 * np.log10(b / a); gr[a < 10 ** (-60 / 20)] = np.nan; return np.minimum(gr, 0.5)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('dry'); ap.add_argument('ref'); ap.add_argument('--mine')
    ap.add_argument('--render'); ap.add_argument('--gain', type=float, default=0.0); ap.add_argument('--out', default='limiter_report')
    a, rest = ap.parse_known_args()
    dry, fs = sf.read(a.dry, always_2d=True); ref, fs2 = sf.read(a.ref, always_2d=True)
    if fs != fs2: sys.exit('sample rates differ')
    if a.render:
        with tempfile.TemporaryDirectory() as td:
            inp, outp, grp = (os.path.join(td, n) for n in ('in.f32', 'out.f32', 'gr.f32'))
            dry.astype(np.float32).tofile(inp)
            cmd = [a.render, inp, outp, grp, '--fs', str(fs), '--gain', str(a.gain)] + rest
            print(subprocess.run(cmd, check=True, capture_output=True, text=True).stdout.strip())
            mine = np.fromfile(outp, dtype=np.float32).reshape(-1, 2).astype(np.float64)
        os.makedirs(a.out, exist_ok=True); sf.write(os.path.join(a.out, 'mine.wav'), mine, fs, subtype='FLOAT')
    elif a.mine: mine, _ = sf.read(a.mine, always_2d=True)
    else: sys.exit('give --mine or --render')
    os.makedirs(a.out, exist_ok=True)
    g = 10 ** (a.gain / 20); dg = dry * g
    mine, lm = align(dg, mine); ref, lr = align(dg, ref)
    n = min(len(dg), len(mine), len(ref)); dg, mine, ref = dg[:n], mine[:n], ref[:n]
    grm, grr = gr_curve(dg, mine, fs), gr_curve(dg, ref, fs)
    ok = ~np.isnan(grm) & ~np.isnan(grr); d = grm[ok] - grr[ok]
    lines = [f'alignment lag: mine {lm} samples, reference {lr} samples', f'{"":12s}{"mine":>12s}{"reference":>12s}{"dry*gain":>12s}']
    for name, f in [('peak dBFS', lambda x: 20 * np.log10(np.max(np.abs(x)) + 1e-30)), ('true peak', true_peak),
                    ('I LUFS', lambda x: loudness(x, fs)[0]), ('LRA LU', lambda x: loudness(x, fs)[1]),
                    ('crest dB', lambda x: 20 * np.log10(np.max(np.abs(x)) / (np.sqrt(np.mean(x ** 2)) + 1e-30)))]:
        lines.append(f'{name:12s}{f(mine):12.2f}{f(ref):12.2f}{f(dg):12.2f}')
    lines.append(f'GR mean dB  {np.nanmean(grm):12.2f}{np.nanmean(grr):12.2f}')
    lines.append(f'GR std dB   {np.nanstd(grm):12.2f}{np.nanstd(grr):12.2f}   (pumping / movement)')
    lines.append(f'GR curve difference mine - ref: mean {np.mean(d):+.2f} dB, RMS {np.sqrt(np.mean(d ** 2)):.2f} dB, 95th pct |d| {np.percentile(np.abs(d), 95):.2f} dB')
    txt = '\n'.join(lines); print(txt); open(os.path.join(a.out, 'summary.txt'), 'w').write(txt + '\n')
    import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
    t = np.arange(len(grm)) * 0.005
    fig, ax = plt.subplots(2, 1, figsize=(12, 6), sharex=True)
    ax[0].plot(t, grr, lw=.8, label='reference'); ax[0].plot(t, grm, lw=.8, label='mine'); ax[0].set_ylabel('gain reduction (dB)'); ax[0].legend()
    ax[1].plot(t[ok], d, lw=.6, color='k'); ax[1].set_ylabel('mine - ref (dB)'); ax[1].set_xlabel('s')
    fig.tight_layout(); fig.savefig(os.path.join(a.out, 'gr.png'), dpi=110); plt.close(fig)
    env = np.abs(dg).max(axis=1); idx = []
    for i in np.argsort(env)[::-1]:
        if all(abs(i - j) > fs // 4 for j in idx): idx.append(i)
        if len(idx) == 4: break
    fig, ax = plt.subplots(2, 2, figsize=(12, 7))
    for k, i in enumerate(sorted(idx)):
        s0, s1 = max(0, i - int(0.005 * fs)), min(n, i + int(0.030 * fs)); tt = (np.arange(s0, s1) - i) / fs * 1000; A = ax.flat[k]
        A.plot(tt, dg[s0:s1, 0], lw=.8, color='0.6', label='dry*gain'); A.plot(tt, ref[s0:s1, 0], lw=.9, label='reference'); A.plot(tt, mine[s0:s1, 0], lw=.9, label='mine')
        A.set_xlabel('ms'); A.legend(fontsize=7)
    fig.tight_layout(); fig.savefig(os.path.join(a.out, 'transients.png'), dpi=110); plt.close(fig)
    from scipy.signal import welch
    fig, ax = plt.subplots(2, 1, figsize=(12, 7), sharex=True)
    f, pd = welch(dg.mean(axis=1), fs, nperseg=8192); _, pm = welch(mine.mean(axis=1), fs, nperseg=8192); _, pr = welch(ref.mean(axis=1), fs, nperseg=8192)
    for p, lab in [(pd, 'dry*gain'), (pr, 'reference'), (pm, 'mine')]: ax[0].semilogx(f[1:], 10 * np.log10(p[1:] + 1e-30), lw=.8, label=lab)
    ax[0].legend(); ax[0].set_ylabel('dB')
    ax[1].semilogx(f[1:], 10 * np.log10(pr[1:] / pd[1:]), lw=.8, label='reference - dry'); ax[1].semilogx(f[1:], 10 * np.log10(pm[1:] / pd[1:]), lw=.8, label='mine - dry')
    ax[1].legend(); ax[1].set_xlabel('Hz'); ax[1].set_ylabel('dB')
    fig.tight_layout(); fig.savefig(os.path.join(a.out, 'spectra.png'), dpi=110); plt.close(fig)
    print('report written to', a.out)

if __name__ == '__main__': main()
