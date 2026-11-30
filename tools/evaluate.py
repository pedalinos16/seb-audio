#!/usr/bin/env python3
"""Run fix-cli on the corrupted corpus and measure each module against docs/behavior_targets.md.

Usage: python3 tools/evaluate.py [module] [--cli build/Fix/fix-cli] [--out Fix/docs/results_<module>.md]
Needs the corpus: tools/test_corpus/fetch_corpus.py, then make_corrupted.py.
"""
import argparse, json, pathlib, subprocess, sys, tempfile
import numpy as np
import soundfile as sf

ROOT = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / "test_corpus"))
from make_corrupted import hum_wave  # noqa: E402

def run_cli(cli, module, inp, outp, args):
    r = subprocess.run([cli, module, str(inp), str(outp), *args], capture_output=True, text=True, check=True)
    return json.loads(r.stdout.strip().splitlines()[-1])

def si_sdr(est, ref):
    est, ref = est.ravel(), ref.ravel(); s = np.dot(est, ref) / (np.dot(ref, ref) + 1e-30); t = s * ref
    return 10 * np.log10(np.sum(t ** 2) / (np.sum((est - t) ** 2) + 1e-30) + 1e-30)

def welch_db(x, a, order=15):
    from scipy.signal import welch
    f, p = welch(x[a:].mean(axis=1), fs=48000, nperseg=1 << order, noverlap=1 << (order - 1), window="hann")
    return f, p

def line_power(v, phase, k, seg):
    """least-squares power of the component at k * phase (known hum phase) in segments of seg samples"""
    out = []
    for s in range(0, len(v) - seg + 1, seg):
        c, sn, x = np.cos(k * phase[s:s + seg]), np.sin(k * phase[s:s + seg]), v[s:s + seg]
        out.append(np.dot(c, x) ** 2 / np.dot(c, c) + np.dot(sn, x) ** 2 / np.dot(sn, sn))
    return np.array(out)

def eval_hum(case, cli, tmp):
    """the hum alone rides along through the identical (time-varying) filters: out = F(clean) + F(hum), so the residual
    hum F(hum) and the signal cost F(clean) - clean are exact; metrics on the mono mix"""
    meta = json.loads((case / "meta.json").read_text())
    clean = sf.read(case / "clean.wav", always_2d=True)[0].mean(axis=1); damage = sf.read(case / "damage.wav", always_2d=True)[0].mean(axis=1)
    a = 4 * 48000
    bound_out = tmp / "bound.wav"   # the notch bank itself on the clean signal at the true frequency (H3 bound)
    run_cli(cli, "hum", case / "clean.wav", bound_out, ["--base", str(meta["base"]), "--harmonics", str(max(16, meta["harmonics"]))])
    bound = si_sdr(sf.read(bound_out, always_2d=True)[0].mean(axis=1)[a:], clean[a:])
    rows = []
    for label, args in [("default", []), ("protect", ["--protect"]), ("linear", ["--linear"])]:
        args = args + ["--harmonics", str(max(16, meta["harmonics"]))]   # the user sets the number of lines to what is audible
        out, hout = tmp / f"{label}.wav", tmp / f"{label}_hum.wav"
        st = run_cli(cli, "hum", case / "input.wav", out, args + ["--also", str(case / "damage.wav"), "--also-out", str(hout)])
        y = sf.read(out, always_2d=True)[0][:, 0]; h = sf.read(hout, always_2d=True)[0][:, 0]
        red = 10 * np.log10(np.sum(damage[a:] ** 2) / (np.sum(h[a:] ** 2) + 1e-30))
        f, p0 = welch_db(clean[:, None], a); _, p1 = welch_db(y[:, None], a)
        worst = 0.0; lo = 30.0; floor = 1e-7 * p0.max()   # bands > 70 dB below the loudest bin are not judged (e.g. above 8 kHz in 16 kHz speech)
        while lo < 16000:
            hi = lo * 2 ** (1 / 6); m = (f >= lo) & (f < hi)
            for k in range(1, 41):   # outside +-2 notch bandwidths (+ drift) of every possible line
                bw = k * meta["base"] / (25 * np.sqrt(k))
                if label == "linear": bw = max(bw, 6.2)   # linear phase widens notches to >= ~6 Hz (kernel length)
                m &= np.abs(f - k * meta["base"]) > 2 * bw + k * meta["base"] * meta["drift"] + 3
            if m.sum() > 3 and p0[m].sum() > floor * m.sum(): worst = max(worst, abs(10 * np.log10(p1[m].sum() / p0[m].sum())))
            lo = hi
        rows.append(dict(case=case.name, mode=label, detected=st["family"], locked=st["locked"], reduction=red,
                         sdr_in=si_sdr(clean[a:] + damage[a:], clean[a:]), sdr_out=si_sdr(y[a:], clean[a:]),
                         cost=si_sdr((y - h)[a:], clean[a:]), bound=bound,
                         offline=worst, rtf=st["realtime_factor"], latency=st["latency"], expect=meta["base"]))
    return rows

def report_hum(rows):
    """real-corpus acceptance (docs/behavior_targets.md, H2r-H4r)"""
    lines = ["| case | mode | detected | hum reduction (H2) | SI-SDR in → out (H3 bound) | signal kept | off-line change (H4) | speed | pass |", "|---|---|---|---|---|---|---|---|---|"]
    ok_all = True
    for r in rows:
        strong = r["case"].endswith("_10db")
        if r["mode"] == "default": need, off = (20 if strong else 10), 0.5
        elif r["mode"] == "protect": need, off = (10 if strong else 0), 1.0
        else: need, off = (25 if strong else 10), 1.0
        ok = r["detected"] == r["expect"] and r["reduction"] >= need and r["sdr_out"] >= r["bound"] - 2 and r["offline"] < off
        r["ok"] = ok; ok_all &= ok
        lines.append(f"| {r['case']} | {r['mode']} | {r['detected']} Hz | {r['reduction']:.1f} dB | {r['sdr_in']:.1f} → {r['sdr_out']:.1f} ({r['bound']:.1f}) dB | "
                     f"{r['cost']:.1f} dB | {r['offline']:.2f} dB | {r['rtf']:.0f}× | {'✓' if ok else '✗'} |")
    lines.append("")
    for mode in ("default", "protect", "linear"):
        for strong in (True, False):
            v = [r["reduction"] for r in rows if r["mode"] == mode and r["case"].endswith("_10db") == strong]
            if v: lines.append(f"- {mode}, hum {'10' if strong else '25'} dB below the signal: hum reduction median {np.median(v):.1f} dB, min {min(v):.1f} dB, max {max(v):.1f} dB")
    med = np.median([r["reduction"] for r in rows if r["mode"] == "default" and r["case"].endswith("_10db")])
    if med < 30: ok_all = False; lines.append("- FAIL: default median below 30 dB")
    lines.append(f"- passed {sum(r['ok'] for r in rows)} / {len(rows)}")
    return "\n".join(lines), ok_all

def eval_plosive(case, cli, tmp):
    """pops alone ride along through the identical processing; per pop: LF (< 100 Hz) residual; outside pops: level change"""
    from scipy.signal import butter, sosfilt
    meta = json.loads((case / "meta.json").read_text())
    clean = sf.read(case / "clean.wav")[0]; pops = sf.read(case / "damage.wav")[0]; x = clean + pops
    lf = butter(4, 100, "lowpass", fs=48000, output="sos")
    rows = []
    native = run_cli(cli, "plosive", case / "clean.wav", tmp / "native.wav", [])["event_times"]   # pops already in the recording
    for label, args in [("default", []), ("strong", ["--mode", "strong"])]:
        out, pout = tmp / f"{label}.wav", tmp / f"{label}_p.wav"
        st = run_cli(cli, "plosive", case / "input.wav", out, args + ["--also", str(case / "damage.wav"), "--also-out", str(pout)])
        y = sf.read(out, always_2d=True)[0][:, 0]; pr = sf.read(pout, always_2d=True)[0][:, 0]
        lp_in, lp_out = sosfilt(lf, pops), sosfilt(lf, pr)
        hits, e_in, e_out = 0, 0.0, 0.0; near = np.zeros(len(x), bool)
        for s0, n in meta["bursts"]:
            a, b = s0, s0 + n; ei, eo = np.sum(lp_in[a:b] ** 2), np.sum(lp_out[a:b] ** 2)
            e_in += ei; e_out += eo; hits += eo < ei * 10 ** (-3 / 10)
            near[max(0, a - 960):min(len(x), b + 24000)] = True
        # outside the inserted pops and the recording's own pops (found on the clean file, listed for listening)
        for t in native: near[max(0, int((t - 0.05) * 48000)):min(len(x), int((t + 0.6) * 48000))] = True
        out_change = 10 * np.log10(np.sum(y[~near] ** 2) / np.sum(x[~near] ** 2))
        rows.append(dict(case=case.name, mode=label, recall=hits / len(meta["bursts"]), n=len(meta["bursts"]), reduction=10 * np.log10(e_in / (e_out + 1e-30)),
                         outside=out_change, events=st["events"], native=len(native), native_times=native, dur=len(x) / 48000, rtf=st["realtime_factor"], latency=st["latency"]))
    return rows

def report_plosive(rows):
    """aggregate acceptance (P1/P2 on real speech): recall over all inserted pops >= 90 %, median pop LF reduction >= 10 dB
    (default) and the level away from all pops nearly unchanged (< 0.25 dB on real recordings, see P2r)"""
    lines = ["| case | mode | pops | recall (P1) | pop LF reduction (P2) | level change elsewhere (P2) | pops already in the recording | events |", "|---|---|---|---|---|---|---|---|"]
    for r in rows:
        lines.append(f"| {r['case']} | {r['mode']} | {r['n']} | {100 * r['recall']:.0f} % | {r['reduction']:.1f} dB | {r['outside']:+.3f} dB | {r['native']} ({', '.join(f'{t:.2f}' for t in r['native_times'][:8])} s) | {r['events']} |")
    ok_all = True
    for mode in ("default", "strong"):
        rs = [r for r in rows if r["mode"] == mode]
        rec = sum(r["recall"] * r["n"] for r in rs) / sum(r["n"] for r in rs); red = np.median([r["reduction"] for r in rs]); out = max(abs(r["outside"]) for r in rs)
        ok = rec >= 0.9 and red >= 10 and out < 0.25; ok_all &= ok
        lines.append(f"\n- {mode}: recall {100 * rec:.1f} %, pop LF reduction median {red:.1f} dB (min {min(r['reduction'] for r in rs):.1f}), max level change elsewhere {out:.3f} dB {'✓' if ok else '✗'}")
    nat = {r["case"].split("__")[0]: (r["native"], r["dur"]) for r in rows}
    lines.append(f"- detections on the unprocessed recordings: {sum(v[0] for v in nat.values())} in {sum(v[1] for v in nat.values()):.0f} s (listen: they are low-frequency bumps of the recordings)")
    lines.append(f"- latency {rows[0]['latency']} samples at 48 kHz")
    return "\n".join(lines), ok_all

def speech_masks(x, fs=48000):
    """per 20 ms frame: voiced (level within 25 dB of the loudest frames, autocorrelation peak at 2-12.5 ms > 0.5) and
    sibilant (unvoiced, energy above 4 kHz exceeds the energy below 3 kHz)"""
    n = 960; vm = np.zeros(len(x), bool); sm = np.zeros(len(x), bool)
    frames = [x[i:i + n] for i in range(0, len(x) - n, n)]
    lv = np.array([10 * np.log10(np.mean(f ** 2) + 1e-14) for f in frames]); top = np.percentile(lv, 95)
    for k, f in enumerate(frames):
        if lv[k] < top - 25: continue
        sp = np.abs(np.fft.rfft(f * np.hanning(n), 2 * n)) ** 2; ac = np.fft.irfft(sp)[:n]
        per = ac[96:600].max() / (ac[0] + 1e-30)
        fr = np.fft.rfftfreq(2 * n, 1 / fs); hf = sp[fr > 4000].sum(); lf = sp[fr < 3000].sum()
        if per > 0.5: vm[k * n:(k + 1) * n] = True
        elif hf > lf: sm[k * n:(k + 1) * n] = True
    return vm, sm

def eval_breath(case, cli, tmp):
    """breaths alone ride along; per breath: applied gain in its core; speech elsewhere: level change"""
    meta = json.loads((case / "meta.json").read_text())
    clean = sf.read(case / "clean.wav")[0]; br = sf.read(case / "damage.wav")[0]; x = clean + br
    native = run_cli(cli, "breath", case / "clean.wav", tmp / "native.wav", [])["event_times"]   # breaths already in the recording
    rows = []
    for label, args, want in [("gain -15 dB", ["--gain", "-15"], -15.0), ("target -50 dBFS", ["--mode", "target", "--target", "-50"], None)]:
        out, bout = tmp / "o.wav", tmp / "b.wav"
        st = run_cli(cli, "breath", case / "input.wav", out, args + ["--also", str(case / "damage.wav"), "--also-out", str(bout)])
        y = sf.read(out, always_2d=True)[0][:, 0]; bo = sf.read(bout, always_2d=True)[0][:, 0]
        ok = 0; devs = []
        for s0, n, lvl in meta["breaths"]:
            a, b = s0 + int(0.2 * n), s0 + int(0.8 * n)
            g = 10 * np.log10(np.sum(bo[a:b] ** 2) / np.sum(br[a:b] ** 2))
            core = 10 * np.log10(np.mean(br[a:b] ** 2))
            target = want if want is not None else min(0.0, -50 - 10 * np.log10(np.mean(br[s0:s0 + n] ** 2) * 1.0))
            dev = g - target; devs.append(dev); ok += abs(dev) <= 2
        near = np.zeros(len(x), bool)
        for s0, n, _ in meta["breaths"]: near[max(0, s0 - 4800):s0 + n + 4800] = True
        for t in native: near[max(0, int((t - 0.1) * 48000)):int((t + 0.8) * 48000)] = True
        sc = (y - bo)   # speech path: output minus the processed breaths = processed clean
        change = 10 * np.log10(np.sum(sc[~near] ** 2) / np.sum(clean[~near] ** 2))
        # B2 on the whole file, no exclusions: voiced frames and sibilant frames of the clean speech
        vmask, smask = speech_masks(clean)
        vchange = 10 * np.log10(np.sum(sc[vmask] ** 2) / np.sum(clean[vmask] ** 2))
        schange = 10 * np.log10(np.sum(sc[smask] ** 2) / np.sum(clean[smask] ** 2)) if smask.any() else 0.0
        rows.append(dict(case=case.name, mode=label, n=len(meta["breaths"]), within=ok, worst=max(abs(d) for d in devs), change=change, vchange=vchange, schange=schange,
                         native=len(native), native_times=native, events=st["events"], latency=st["latency"]))
    return rows

def report_breath(rows):
    lines = ["| case | mode | breaths | within ±2 dB (B1) | worst deviation | voiced speech change (B2) | sibilants change (B2) | other detections (recording's own breaths …) | events |", "|---|---|---|---|---|---|---|---|---|"]
    for r in rows:
        lines.append(f"| {r['case']} | {r['mode']} | {r['n']} | {r['within']} | {r['worst']:.1f} dB | {r['vchange']:+.3f} dB | {r['schange']:+.3f} dB | {r['native']} | {r['events']} |")
    tot = sum(r["n"] for r in rows); win = sum(r["within"] for r in rows)
    vc = max(abs(r["vchange"]) for r in rows); sc = max(abs(r["schange"]) for r in rows)
    ok = win >= 0.9 * tot and vc < 0.5 and sc < 0.5
    lines.append(f"\n- {win} / {tot} breaths within ±2 dB ({100 * win / tot:.0f} %); voiced speech max change {vc:.3f} dB, sibilants {sc:.3f} dB (whole files) {'✓' if ok else '✗'}")
    lines.append(f"- latency {rows[0]['latency']} samples at 48 kHz")
    return "\n".join(lines), ok

def eval_click(case, cli, tmp):
    meta = json.loads((case / "meta.json").read_text())
    clean = sf.read(case / "clean.wav")[0]; x = sf.read(case / "input.wav")[0]
    args = ["--mode", "mouth"] if meta["mouth"] else []
    st = run_cli(cli, "click", case / "input.wav", tmp / "o.wav", args); y = sf.read(tmp / "o.wav", always_2d=True)[0][:, 0]
    nat = run_cli(cli, "click", case / "clean.wav", tmp / "n.wav", args); yc = sf.read(tmp / "n.wav", always_2d=True)[0][:, 0]
    reps = st["repairs"]; hit = 0; b = a = 0.0; worse = 0; aud = 0; audHit = 0; ba = aa = 0.0; per = []; classes = {}
    from scipy.signal import butter, sosfilt
    hps = butter(2, 1500, "hp", fs=48000, output="sos"); ch = sosfilt(hps, clean); dh = sosfilt(hps, x - clean)
    for pos, ln in meta["clicks"]:
        r = slice(pos - 48, pos + ln + 48); eb = np.sum((x[r] - clean[r]) ** 2); ea = np.sum((y[r] - clean[r]) ** 2)
        h = any(p0 <= pos + ln and p0 + l0 >= pos for p0, l0 in reps); hit += h; worse += ea > eb * 1.0001
        if h: b += eb; a += ea; per.append(10 * np.log10(eb / (ea + 1e-30)))
        if meta["mouth"]:   # classes: in a pause (speech < -40 dBFS around) / standing >= 10 dB above the voice's high band / masked
            lvl = 10 * np.log10(np.mean(clean[pos - 960:pos + ln + 960] ** 2) + 1e-12)
            snr = 10 * np.log10(np.mean(dh[pos:pos + ln] ** 2) / (np.mean(ch[pos - 480:pos + ln + 480] ** 2) + 1e-14))
            cls = "pause" if lvl < -40 and snr >= 10 else ("speech" if snr >= 10 else "masked")
            classes.setdefault(cls, []).append((h, 10 * np.log10(eb / (ea + 1e-30))))
    change_clean = 10 * np.log10(np.sum(clean ** 2) / (np.sum((yc - clean) ** 2) + 1e-30))
    return [dict(case=case.name, mouth=meta["mouth"], n=len(meta["clicks"]), hit=hit, gain=10 * np.log10(b / (a + 1e-30)), med=float(np.median(per)) if per else 0.0, worse=worse,
                 classes=classes, native=nat["events"], dur=len(clean) / 48000,
                 change_clean=change_clean, latency=st["latency"])]

def report_click(rows):
    """real material (C1r-C3r): music clicks found >= 90 %, median per-click error reduction >= 20 dB over all music, at
    most 5 % of the click regions worse (a click on a sharp transient of the music itself cannot be told apart); mouth
    clicks: in pauses >= 90 % repaired with a median >= 10 dB, standing >= 10 dB above the voice's high band during
    speech >= 50 %, none worse; clean files: <= 0.75 repairs / s and a change >= 35 dB below the signal"""
    lines = ["| case | clicks | found | error reduction: median per click / all repaired | made worse | mouth: pause / speech / masked found | repairs on the clean file | clean file change |", "|---|---|---|---|---|---|---|---|"]
    ok = True; music_med = []; pause = []; speech = []; mhit = mn = mworse = 0
    for r in rows:
        mc = "–"
        if r["mouth"]:
            cl = r["classes"]; f = lambda k: f"{sum(h for h, _ in cl.get(k, []))}/{len(cl.get(k, []))}"
            mc = f"{f('pause')} / {f('speech')} / {f('masked')}"; pause += cl.get("pause", []); speech += cl.get("speech", [])
            ok &= r["worse"] == 0
        else:
            mworse += r["worse"]; music_med.append(r["med"]); mhit += r["hit"]; mn += r["n"]
        ok &= r["native"] / r["dur"] <= 0.75 and r["change_clean"] >= 35
        lines.append(f"| {r['case']} | {r['n']} | {r['hit']} | {r['med']:.1f} / {r['gain']:.1f} dB | {r['worse']} | {mc} | {r['native']} in {r['dur']:.0f} s | {r['change_clean']:.1f} dB below |")
    mm = float(np.median(music_med)); pr = sum(h for h, _ in pause) / max(1, len(pause)); pm = float(np.median([d for h, d in pause if h] or [0]))
    sr = sum(h for h, _ in speech) / max(1, len(speech))
    ok &= mm >= 20 and pr >= 0.9 and pm >= 10 and sr >= 0.5 and mhit >= 0.9 * mn and mworse <= 0.05 * mn
    lines.append(f"\n- music: {mhit} / {mn} clicks found ({100 * mhit / mn:.1f} %), {mworse} click regions worse ({100 * mworse / mn:.1f} %), median of the per-file median error reductions {mm:.1f} dB")
    lines.append(f"- mouth clicks in pauses: {100 * pr:.0f} % repaired, median {pm:.1f} dB; standing out during speech: {100 * sr:.0f} %")
    lines.append(f"- latency {rows[0]['latency']} samples at 48 kHz")
    return "\n".join(lines), ok

def eval_crackle(case, cli, tmp):
    meta = json.loads((case / "meta.json").read_text())
    clean = sf.read(case / "clean.wav")[0]; d = sf.read(case / "damage.wav")[0]; x = clean + d
    rows = []
    a, b = 4800, len(x) - 4800
    for q in ("low", "medium", "high"):
        st = run_cli(cli, "crackle", case / "input.wav", tmp / "o.wav", ["--quality", q]); y = sf.read(tmp / "o.wav", always_2d=True)[0][:, 0]
        # what was removed away from the crackle events (+-4 samples): that part can only be signal
        away = np.convolve((d != 0).astype(float), np.ones(9), "same") == 0; away[:a] = False; away[b:] = False
        extra = np.sum((x - y)[away] ** 2) / np.sum(clean[a:b] ** 2)
        rows.append(dict(case=case.name, quality=q, sdr_in=si_sdr(x[a:b], clean[a:b]), sdr_out=si_sdr(y[a:b], clean[a:b]), extra=extra, events=st["events"],
                         rtf=st["realtime_factor"], latency=st["latency"]))
    nat = run_cli(cli, "crackle", case / "clean.wav", tmp / "n.wav", []); yc = sf.read(tmp / "n.wav", always_2d=True)[0][:, 0]
    for r in rows: r["clean_change"] = 10 * np.log10(np.sum(clean ** 2) / (np.sum((yc - clean) ** 2) + 1e-30)); r["clean_events"] = nat["events"]
    return rows

def report_crackle(rows):
    """K1r (real speech / music): no recording worse at any quality; clearly audible crackle (peaks -32..-12 dBFS) at
    High quality: SI-SDR median >= +8 dB; Medium over all cases median >= +5 dB; removed away from the crackle events < 1 % of the
    clean energy everywhere; the unprocessed recordings change at least 35 dB below the signal"""
    lines = ["| case | quality | SI-SDR in → out | removed away from the crackle | repairs | clean file: repairs / change | speed |", "|---|---|---|---|---|---|---|"]
    for r in rows:
        lines.append(f"| {r['case']} | {r['quality']} | {r['sdr_in']:.1f} → {r['sdr_out']:.1f} dB ({r['sdr_out'] - r['sdr_in']:+.1f}) | {100 * r['extra']:.3f} % | {r['events']} | {r['clean_events']} / {r['clean_change']:.1f} dB below | {r['rtf']:.0f}× |")
    g = lambda q, lvl=None: [r["sdr_out"] - r["sdr_in"] for r in rows if r["quality"] == q and (lvl is None or r["case"].endswith(lvl))]
    worst = min(min(g(q)) for q in ("low", "medium", "high")); hi = float(np.median(g("high", "crackle32"))); md = float(np.median(g("medium")))
    ex = max(r["extra"] for r in rows); cc = min(r["clean_change"] for r in rows)
    ok = worst >= 0 and hi >= 8 and md >= 5 and ex < 0.01 and cc >= 35
    lines.append(f"\n- worst case at any quality {worst:+.1f} dB; audible crackle (-32..-12 dBFS), High: median {hi:+.1f} dB; Medium, all cases: median {md:+.1f} dB")
    lines.append(f"- removed away from the crackle events max {100 * ex:.3f} %; unprocessed recordings changed at least {cc:.1f} dB below the signal {'✓' if ok else '✗'}")
    lines.append(f"- latency {rows[0]['latency']} samples at 48 kHz")
    return "\n".join(lines), ok

def eval_clip(case, cli, tmp):
    meta = json.loads((case / "meta.json").read_text())
    clean = sf.read(case / "clean.wav")[0]; x = sf.read(case / "input.wav")[0]; th = meta["threshold"]
    st = run_cli(cli, "clip", case / "input.wav", tmp / "o.wav", ["--gain", "0", "--no-auto-gain"]); y = sf.read(tmp / "o.wav", always_2d=True)[0][:, 0]
    cl = np.abs(x) >= th * (1 - 1e-6)
    sdr = lambda v: 10 * np.log10(np.sum(clean[cl] ** 2) / (np.sum((v[cl] - clean[cl]) ** 2) + 1e-30))
    unchanged = int(np.sum(y[~cl] != x[~cl])); below = int(np.sum(np.sign(x[cl]) * y[cl] < np.abs(x[cl]) * (1 - 1e-6)))
    return [dict(case=case.name, depth=meta["depth_db"], frac=100 * cl.mean(), before=sdr(x), after=sdr(y), changed=unchanged, below=below,
                 level=st["clip_level_db"], rtf=st["realtime_factor"], latency=st["latency"])]

def report_clip(rows):
    lines = ["| case | clipped samples | SDR on the clipped samples (L1) | unclipped samples changed (L2) | restored below the clip level (L2) | detected clip level | speed |", "|---|---|---|---|---|---|---|"]
    for r in rows:
        lines.append(f"| {r['case']} | {r['frac']:.2f} % | {r['before']:.1f} → {r['after']:.1f} dB ({r['after'] - r['before']:+.1f}) | {r['changed']} | {r['below']} | {r['level']:.2f} dBFS | {r['rtf']:.0f}× |")
    ok = all(r["changed"] == 0 and r["below"] == 0 for r in rows); med = {}
    for d in (1, 3, 6, 10):
        g = [r["after"] - r["before"] for r in rows if r["depth"] == d]; med[d] = (float(np.median(g)), min(g))
        lines.append(f"- clipped {d} dB below the peak: SDR improvement median {med[d][0]:+.1f} dB, min {med[d][1]:+.1f} dB")
    lines.append(f"- latency {rows[0]['latency']} samples at 48 kHz")
    return "\n".join(lines), ok

def eval_noise(case, cli, tmp):
    """both modes: adaptive, and learned from a separate 5 s noise-only take. SI-SDR from 3 s (after the adaptive estimate
    has settled). The noise alone rides along (same gains); residual (N2) and musical noise (N3, kurtosis of the per-bin
    normalised power) are measured in the noise-dominated time-frequency cells only (clean < noise - 10 dB) - where
    signal is present the noise is meant to pass"""
    from scipy.signal import stft
    meta = json.loads((case / "meta.json").read_text())
    clean = sf.read(case / "clean.wav")[0]; d = sf.read(case / "damage.wav")[0]; x = clean + d; a = 3 * 48000
    sp = lambda v: np.abs(stft(v[a:], nperseg=2048, noverlap=1536)[2][4:]) ** 2
    C, D = sp(clean), sp(d); m = C < 0.1 * D
    def kurt(Pw):
        z = Pw / (np.sum(Pw * m, axis=1, keepdims=True) / np.maximum(1, m.sum(axis=1, keepdims=True)) + 1e-30); z = z[m]
        return np.mean(z ** 2) / np.mean(z) ** 2   # 2 for exponential (Gaussian noise)
    out = []
    for mode, extra in (("adaptive", []), ("learned", ["--learn", str(case / "noise_only.wav")])):
        st = run_cli(cli, "noise", case / "input.wav", tmp / "o.wav", ["--also", str(case / "damage.wav"), "--also-out", str(tmp / "n.wav")] + extra)
        y = sf.read(tmp / "o.wav", always_2d=True)[0][:, 0]; dn = sf.read(tmp / "n.wav", always_2d=True)[0][:, 0]; DN = sp(dn)
        out.append(dict(case=case.name, mode=mode, kind=meta["kind"], snr=meta["snr"], music=case.name.startswith("music"),
                        sdr_in=si_sdr(x[a:], clean[a:]), sdr_out=si_sdr(y[a:], clean[a:]), sdr_sig=si_sdr(y[a:] - dn[a:], clean[a:]),
                        residual=10 * np.log10(np.sum(DN[m]) / np.sum(D[m])), cover=float(m.mean()), kurt=kurt(DN) / kurt(D),
                        rtf=st["realtime_factor"], latency=st["latency"]))
    return out

NOISE_NEED = {("speech", "adaptive"): (4.5, 3.5, 1.2), ("speech", "learned"): (4.5, 3.5, 1.8),
              ("music", "adaptive"): (4.0, 2.0, -2.0), ("music", "learned"): (5.0, 3.5, 2.5)}   # median SI-SDR gain at 0 / 10 / 20 dB SNR

def report_noise(rows):
    lines = ["| case | mode | SI-SDR in → out (N1) | signal alone (distortion) | residual noise in noise-only cells (N2, set −12 dB) | kurtosis ratio (N3) | speed |", "|---|---|---|---|---|---|---|"]
    for r in rows:
        lines.append(f"| {r['case']} | {r['mode']} | {r['sdr_in']:.1f} → {r['sdr_out']:.1f} dB ({r['sdr_out'] - r['sdr_in']:+.1f}) | {r['sdr_sig']:.1f} dB | {r['residual']:+.1f} dB ({100 * r['cover']:.0f} % of cells) | {r['kurt']:.2f} | {r['rtf']:.0f}× |")
    ok = True; lines.append("")
    for (grp, mode), need in NOISE_NEED.items():
        sel = [r for r in rows if r["mode"] == mode and r["music"] == (grp == "music")]
        parts = []
        for snr, nd in zip((0, 10, 20), need):
            g = [r["sdr_out"] - r["sdr_in"] for r in sel if r["snr"] == snr]; ok &= bool(np.median(g) >= nd)
            parts.append(f"{snr} dB: {np.median(g):+.1f} (min {min(g):+.1f}, need {nd:+.1f})")
        lines.append(f"- N1r {grp}, {mode}: SI-SDR gain median at SNR " + "; ".join(parts))
    kk = [r["kurt"] for r in rows]; meds = []
    for kind in ("white", "pink", "fan"):
        for grp in (False, True):
            v = [r["residual"] for r in rows if r["kind"] == kind and r["music"] == grp]; meds.append(np.median(v))
            lines.append(f"- N2r {kind}, {'music' if grp else 'speech'}: residual noise in noise-only cells median {np.median(v):+.1f} dB (range {min(v):+.1f} … {max(v):+.1f}; set −12 dB, median within ±3)")
    ok &= all(abs(v + 12) <= 3 for v in meds) and max(kk) <= 1.6
    lines.append(f"- N3r kurtosis ratio max {max(kk):.2f} (≤ 1.6)")
    lines.append(f"- latency {rows[0]['latency']} samples at 48 kHz")
    return "\n".join(lines), ok

MODULES = {"hum": (eval_hum, report_hum), "plosive": (eval_plosive, report_plosive), "breath": (eval_breath, report_breath), "click": (eval_click, report_click), "crackle": (eval_crackle, report_crackle), "clip": (eval_clip, report_clip), "noise": (eval_noise, report_noise)}

def main():
    ap = argparse.ArgumentParser(); ap.add_argument("module", nargs="?", default="hum")
    ap.add_argument("--cli", default=str(ROOT.parent / "build" / "Fix" / "fix-cli")); ap.add_argument("--out")
    o = ap.parse_args()
    ev, rep = MODULES[o.module]
    cases = sorted((ROOT / "test_corpus" / "corrupted" / o.module).iterdir())
    rows = []
    with tempfile.TemporaryDirectory() as td:
        for c in cases:
            rows += ev(c, o.cli, pathlib.Path(td)); print(".", end="", flush=True)
    print()
    table, ok = rep(rows)
    print(table); print("ALL PASS" if ok else "SOME FAIL")
    if o.out: pathlib.Path(o.out).write_text(table + "\n")
    return 0 if ok else 1

if __name__ == "__main__":
    sys.exit(main())
