#!/usr/bin/env python3
"""Compare dry vs. my render (Press) vs. a reference compressor render.

usage:
  compare_comp.py dry.wav ref.wav --mine mine.wav [--out dir]
  compare_comp.py dry.wav ref.wav --render build/Press/press_render --style Clean --threshold -20 --ratio 4 [...] [--out dir]
     (every option after --render that press_render understands is passed through)

Both renders are aligned to the dry file (cross-correlation removes the reference's latency) and their makeup is
equalised on the quiet (uncompressed) parts, so only the gain *change* is compared.
Report:
  gain.png      gain change over time (5 ms frames): mine vs reference, + difference
  steps.png     zoom on every level step found in the dry file (attack / release shapes) with 63 % / 90 % times
  static.png    static curve measured on the staircase file (output level per 1 s step vs input level), if steps are 1 s long
  spectra.png   long-term spectra difference to the dry signal (colouration / saturation)
  summary.txt   gain-change statistics, attack/release times, curve RMS difference
"""
import argparse, os, subprocess, sys, tempfile
import numpy as np, soundfile as sf

def align(ref, x):
    n = min(len(ref), len(x), 1 << 18); a, b = ref[:n].mean(axis=1), x[:n].mean(axis=1)
    N = 1 << int(np.ceil(np.log2(2 * n))); c = np.fft.irfft(np.fft.rfft(b, N) * np.conj(np.fft.rfft(a, N)), N)
    lag = int(np.argmax(np.abs(c))); lag = lag - N if lag > N // 2 else lag
    x = x[lag:] if lag > 0 else np.concatenate([np.zeros((-lag, x.shape[1])), x])
    m = min(len(ref), len(x)); return x[:m], lag

def frames(x, f):
    n = (len(x) // f) * f; return np.sqrt(np.mean(x[:n].reshape(-1, f, x.shape[1]) ** 2, axis=(1, 2)) + 1e-20)

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('dry'); ap.add_argument('ref'); ap.add_argument('--mine'); ap.add_argument('--render'); ap.add_argument('--out', default='comp_report')
    ap.add_argument('--ref-lag', type=int, help='known latency of the reference render in samples (sine files make the cross-correlation ambiguous)')
    a, rest = ap.parse_known_args()
    dry, fs = sf.read(a.dry, always_2d=True); ref, fs2 = sf.read(a.ref, always_2d=True)
    if fs != fs2: sys.exit('sample rates differ')
    os.makedirs(a.out, exist_ok=True)
    if a.render:
        with tempfile.TemporaryDirectory() as td:
            i, o, g = (os.path.join(td, k) for k in ('in.f32', 'out.f32', 'gr.f32'))
            dry.astype(np.float32).tofile(i)
            print(subprocess.run([a.render, i, o, g, '--fs', str(fs)] + rest, check=True, capture_output=True, text=True).stdout.strip())
            mine = np.fromfile(o, dtype=np.float32).reshape(-1, 2).astype(np.float64)
        sf.write(os.path.join(a.out, 'mine.wav'), mine, fs, subtype='FLOAT')
    elif a.mine: mine, _ = sf.read(a.mine, always_2d=True)
    else: sys.exit('give --mine or --render')
    mine, lm = align(dry, mine)
    if a.ref_lag is not None: lr = a.ref_lag; ref = ref[lr:]
    else: ref, lr = align(dry, ref)
    n = min(len(dry), len(mine), len(ref)); dry, mine, ref = dry[:n], mine[:n], ref[:n]
    f = int(0.005 * fs); D = frames(dry, f); gm = 20 * np.log10(frames(mine, f) / D); gr = 20 * np.log10(frames(ref, f) / D)
    valid = D > 10 ** (-70 / 20)
    # equalise makeup on the frames where neither compresses much (top 20 % of gain values)
    for g in (gm, gr): g -= np.percentile(g[valid], 90)
    d = (gm - gr)[valid]
    lines = [f'alignment lag: mine {lm}, reference {lr} samples', f'gain change mine: mean {np.mean(gm[valid]):.2f} dB, min {np.min(gm[valid]):.2f} dB',
             f'gain change ref : mean {np.mean(gr[valid]):.2f} dB, min {np.min(gr[valid]):.2f} dB',
             f'difference mine - ref: mean {np.mean(d):+.2f} dB, RMS {np.sqrt(np.mean(d ** 2)):.2f} dB, 95th pct |d| {np.percentile(np.abs(d), 95):.2f} dB']
    # level steps in the dry file: attack / release times (63 % and 90 %) on 1 ms frames
    f1 = int(0.001 * fs); D1 = frames(dry, f1); gm1 = 20 * np.log10(frames(mine, f1) / D1); gr1 = 20 * np.log10(frames(ref, f1) / D1)
    lev = 20 * np.log10(D); lev1 = 20 * np.log10(D1); jumps = np.where(np.abs(np.diff(lev1)) > 6)[0]
    steps = [j for k, j in enumerate(jumps) if k == 0 or j - jumps[k - 1] > 200]
    def times(g, j):
        nxt = [s for s in steps if s > j]; end = min(j + 1 + 3000, (nxt[0] - 5) if nxt else len(g))   # stop before the next step
        g0, seg = np.median(g[max(0, j - 100):j]), g[j + 1:end]
        g1 = np.median(seg[-200:]); out = []
        for fr in (0.632, 0.9):
            target = g0 + fr * (g1 - g0); idx = np.where((seg <= target) if g1 < g0 else (seg >= target))[0]
            out.append(float(idx[0] + 1) if len(idx) else np.nan)
        return out
    import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
    if steps:
        fig, ax = plt.subplots(1, len(steps), figsize=(5 * len(steps), 4), squeeze=False)
        for k, j in enumerate(steps):
            tm, tr = times(gm1, j), times(gr1, j)
            kind = 'attack' if lev1[j + 1] > lev1[j] else 'release'
            lines.append(f'step at {j * 0.001:.2f} s ({kind}): mine 63%/90% = {tm[0]:.0f}/{tm[1]:.0f} ms, reference {tr[0]:.0f}/{tr[1]:.0f} ms')
            s0, s1 = max(0, j - 50), min(len(gm1), j + 1500); tt = np.arange(s0, s1) - j
            ax[0, k].plot(tt, gr1[s0:s1], label='reference'); ax[0, k].plot(tt, gm1[s0:s1], label='mine'); ax[0, k].set_title(kind); ax[0, k].set_xlabel('ms'); ax[0, k].legend()
        fig.tight_layout(); fig.savefig(os.path.join(a.out, 'steps.png'), dpi=110); plt.close(fig)
    # static curve: median output level per 1 s plateau (staircase file)
    plateau = int(1.0 / 0.005)
    if len(lev) >= 10 * plateau:
        L, Om, Or = [], [], []
        for s in range(0, len(lev) - plateau + 1, plateau):
            sl = slice(s + plateau // 2, s + plateau)
            L.append(np.median(lev[sl])); Om.append(np.median(lev[sl] + gm[sl])); Or.append(np.median(lev[sl] + gr[sl]))
        L, Om, Or = map(np.array, (L, Om, Or))
        if np.all(np.diff(L) > 0.5):
            lines.append('static curve (in -> out, mine / ref): ' + ', '.join(f'{l:.0f}->{m:.1f}/{r:.1f}' for l, m, r in zip(L, Om, Or)))
            fig = plt.figure(figsize=(5, 5)); plt.plot(L, Or, 'o-', label='reference'); plt.plot(L, Om, 's-', label='mine'); plt.plot(L, L, ':', color='0.5')
            plt.xlabel('input dBFS'); plt.ylabel('output dBFS (makeup equalised)'); plt.legend(); fig.tight_layout(); fig.savefig(os.path.join(a.out, 'static.png'), dpi=110); plt.close(fig)
    t = np.arange(len(gm)) * 0.005
    fig, ax = plt.subplots(2, 1, figsize=(12, 6), sharex=True)
    ax[0].plot(t, gr, lw=.8, label='reference'); ax[0].plot(t, gm, lw=.8, label='mine'); ax[0].set_ylabel('gain change (dB)'); ax[0].legend()
    ax[1].plot(t[valid], d, lw=.6, color='k'); ax[1].set_ylabel('mine - ref (dB)'); ax[1].set_xlabel('s')
    fig.tight_layout(); fig.savefig(os.path.join(a.out, 'gain.png'), dpi=110); plt.close(fig)
    from scipy.signal import welch
    fq, pd = welch(dry.mean(axis=1), fs, nperseg=8192); _, pm = welch(mine.mean(axis=1), fs, nperseg=8192); _, pr = welch(ref.mean(axis=1), fs, nperseg=8192)
    fig = plt.figure(figsize=(12, 4)); plt.semilogx(fq[1:], 10 * np.log10(pr[1:] / pd[1:]), label='reference - dry'); plt.semilogx(fq[1:], 10 * np.log10(pm[1:] / pd[1:]), label='mine - dry')
    plt.legend(); plt.xlabel('Hz'); plt.ylabel('dB'); fig.tight_layout(); fig.savefig(os.path.join(a.out, 'spectra.png'), dpi=110); plt.close(fig)
    txt = '\n'.join(lines); print(txt); open(os.path.join(a.out, 'summary.txt'), 'w').write(txt + '\n'); print('report written to', a.out)
if __name__ == '__main__': main()
