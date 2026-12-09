# Calm — dynamic resonance suppressor (AU / VST3)

Part of **Seb Audio** (manufacturer "Seb Audio", code `SbAu`), plugin code `Clm1`. Built, tested and auval-validated with the
other plug-ins by the top-level `./build.sh`; release packages (AU + VST3) by `tools/release/package_macos.sh`.

![screenshot](docs/screenshot.png)

## Principle
Short-time spectral **analysis** (double precision, sqrt-Hann, 87.5 % overlap at Normal quality, 93.75 % High,
96.9 % Ultra) drives a **dynamic filter**:
1. detection power per bin (input or side chain, L/R or M/S, stereo-linked), smoothed (2 ms rise, ~20 ms fall; in Soft
   mode slower with higher Detail) so random noise fluctuations are not mistaken for resonances;
2. spectral envelope = mean (in dB) over a log-frequency window: 2 octaves at Detail 0 … 1/6 octave at Detail 10;
3. excess = level − envelope − (3 dB + 0.4 dB·Detail) + depth curve (dB), clamped at 0;
4. reduction: **Soft** = `Depth/10 · 12 · ln(1 + excess/12)` (adaptive, level independent);
   **Hard** = `Depth/10 · 1.6 · excess · level-weight` (bins −60…−10 dBFS → fixed threshold, level dependent);
   × stereo focus, capped by **Max Cut** (≤ 40 dB), 3-tap smoothing across bins;
5. per-bin attack/release (built-in (f/1 kHz)^−0.5, i.e. faster at HF) × **tilt section**;
6. the gain curve is applied either as a **minimum-phase FIR** (cepstral method, FFT/4 taps, crossfaded every hop) on
   the input delayed by half a frame (default, = lookahead), the same without delay (**Low Latency**, 0 samples), or by
   STFT resynthesis (**Linear Phase**, latency = FFT size).
Output chain (as in the reference manual): wet → **Wet Trim** → **Mix** with the delay-compensated dry → Delta (dry − result)
→ **Out Gain** → soft Bypass.

Depth curve: 8 bands (Equal's analog prototypes) — default Low Cut 40 Hz on, everything else off; shapes Bell, Low/High
Shelf, Low/High Cut, Band Reject, **Band Pass (parallel: magnitudes summed)**, Tilt. Double-click the empty graph to add a
band (near the ends: low/high cut), drag nodes (freq / depth), wheel = Q, double-click node = on/off, right-click = shape
/ slope / enable, Shift = fine.

## Beyond the reference (feature package 2026-11-28)
* **Harmonic Protect** (0–100 %, default 50 %): pitch-aware. f0 by harmonic summation on the analysis spectrum
  (sub-harmonics lose because they sample the gaps), voicedness = share of energy on ≥ 3 harmonics. Bins near the
  moving harmonics are protected, unless they carry an excess most of the time (occupancy over ~3 s = a stationary
  resonance). Graph shows f0 and harmonic ticks. Test: gliding voice harmonics −2.07 → −0.72 dB, fixed ring still −5.7 dB.
* **Mixing Assist** (ASSIST): choose the source, LEARN (~15 s), proposals with a reason; ADD puts a depth-curve node on a
  free band 3–8 (the user's nodes stay). Analysis = the EQ assist's (narrow peaks that ring through the passage against a
  running median, muddy / boxy / harsh / sibilant ranges against the source profile; sung or played notes are not
  resonances), depth 2–8 dB. Replaces the former LEARN, which placed six nodes at up to +12 dB on almost any tonal
  material (it measured where the harmonics are, not resonances). `docs/MIX_ASSIST.md`, "Calm".
* **Freeze / Clear**: the resonances Calm keeps cutting (5 s average reduction) become up to 6 static notches
  (grey in the graph); they are part of the filter and the dynamic part only handles what is left (test: dynamic cut at
  the resonance 6.3 → 2.5 dB at a similar total).
* **Auto Gain**: matches the slow loudness of the result to the input (±12 dB); the button shows the applied gain.
* **Band listen**: Alt-click a node (or context menu) to hear what that band region removes.
* **Assistant**: harshness (2–8 kHz), average and maximum cut, its frequency, and one concrete tip in the graph.

## Parameters
Mode Soft/Hard · Depth 0–20 (5) · Detail 0–10 (5) · Attack 0.5–100 ms (5, at 1 kHz) · Release 5–500 ms (60) ·
Tilt: Detail / Attack / Release × low (< ~500 Hz) / high (> ~2 kHz), −100…+100 % · Max Cut 0–40 dB (24) · Wet Trim ±24 dB ·
Mix · Out Gain ±24 dB · Stereo L/R or M/S · Link 0–100 % · Focus −100…+100 % · Quality Normal/High/Ultra ·
Phase Minimum/Linear · Low Latency · Resolution Low/Normal/High (FFT 1024/2048/4096 @≤48 kHz, ×2 @88.2/96, ×4 @176.4/192)
· Delta · Bypass · Side chain (SC).

**Latency @48 kHz, Normal resolution:** Minimum phase 1024 samples (21.3 ms) · Low Latency 0 · Linear phase 2048 (42.7 ms).
(Reference: 2304 / 0 / 3456.)

## CPU (`calm_bench`, 48 kHz stereo, % of one core, Linux container, Normal quality)
| | Low | Normal | High |
|---|---|---|---|
| Minimum phase | 9.5 % (10.7 ms) | 10.1 % (21.3 ms) | 13.4 % (42.7 ms) |
| Low latency | 7.8 % (0 ms) | 10.1 % (0 ms) | 14.8 % (0 ms) |
| Linear phase | 4.3 % (21.3 ms) | 4.3 % (42.7 ms) | 4.7 % (85.3 ms) |

## Verification (`calm_tests`, `calm_state_tests`)
| Target | Result |
|---|---|
| C1 depth 0 / mix 0 null vs delayed input | −306 … −310 dB / exact |
| C2 latency = FFT size (all fs/resolutions) | ✔ |
| C3 pink noise, worst 1/3-octave change | −0.09 dB (mean −0.07 dB) |
| C4 +20 dB 3 kHz resonance on pink noise | −6.9 dB; bands ≥ 1 octave away ≤ 0.14 dB |
| C5 depth 2/5/10/15 | 2.6 / 6.6 / 13.1 / 19.6 dB; Max Cut respected |
| C6 Detail 0 → 10 | broad 2–4 kHz bump 3.2 → 0.0 dB, narrow 8 kHz peak 7.5 → 6.2 dB |
| C7 delta + wet = dry | −324 dB |
| C8 sensitivity cut / default / +12 dB boost | 0.0 / 7.0 / 8.6 dB |
| C9 attack 10 ms | 8 kHz reaches 90 % after 27 ms, 500 Hz after 69 ms |
| C10 link 100 % / 0 %, M/S | ✔ (0 %: other channel ≤ 0.09 dB) |
| C11 side chain | weak tone 4.1 dB (own) → 7.6 dB (key) |
| C12 soft vs level / hard vs level | 6.96 / 6.96 dB; 18.2 / 10.9 dB |
| C13 automation | finite, bounded |
| C14 ringing tone in drum-like bursts | −11 dB in the decay |
| Low latency (44.1/48/96 k) | latency 0, depth-0 identity, resonance −7.3 … −7.5 dB, far bands ≤ 0.09 dB, nothing before an impulse |
| Minimum phase default | latency N/2, exact at depth 0, resonance −7.3 … −7.5 dB, no pre-ringing |
| Quality Normal/High/Ultra | perfect reconstruction, resonance −6.2 … −6.3 dB |
| Tilt / focus / parallel band-pass / wet trim vs out gain | ✔ |

## Known limitations / assumptions
* The user's specification was cut off after the analysis step; steps 4–6 above are Calm's own design.
* Minimum phase / low latency use FFT/4-tap kernels: narrow notches at very low frequencies are less precise than in
  Linear Phase. Changing phase / quality / resolution / low latency resets the processing (short glitch).
* No per-band listen/solo yet; stereo only (no multichannel).
* GUI checked without audio (no audio device in the container).
