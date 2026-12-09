# Ess — de-esser (AU / VST3)

Part of **Seb Audio** (manufacturer "Seb Audio", code `SbAu`), plugin code `Ess1`. Built, tested and auval-validated with the
other plug-ins by the top-level `./build.sh`; release packages (AU + VST3) by `tools/release/package_macos.sh`.

![screenshot](docs/screenshot.png)

## Controls
| Control | Range / default | Notes |
|---|---|---|
| Mode | Allround / **Single Vocal** | Allround = classic level detection (HF limiter); Single Vocal = sibilance-aware detection |
| Threshold | −∞ (−80) … 0 dB, −20 | ring meter around the knob = detection level; drag the dashed line; at −∞ all sibilance is reduced by ~Range |
| Range | 0 … 24 dB, 12 | maximum reduction |
| Detection band | HP / LP 2 … 20 kHz, 6 k / 20 k | drag the handles (or the band) over the live spectrum; double-click a handle to type |
| Processing | Wide Band / Split Band | split = everything above the HP frequency, linear phase, complementary (perfect reconstruction) |
| Lookahead | on/off (LA), 0 … 15 ms, 10 | on: constant latency 15 ms (+10 ms in Single Vocal) + split/OS, the knob only shifts the detection; off: zero latency, wide band, no oversampling |
| Oversampling | Off / 2× / 4× | linear-phase, around the gain stage |
| Stereo Link | 0 … 100 %, 100 | plus Stereo / Mid only / Side only |
| Sidechain | on/off | detect from the external side-chain bus (chosen in the host's plug-in header) |
| Listen | Off / Trigger / Delta | Trigger = detection signal, Delta = what is removed |
| Input / Output | ±24 dB each | |
| Undo / Redo, A / B / A>B | | every click starts an undo step; A/B swaps complete settings |

Knobs: drag, double-click to type a value, Alt-click to reset.

## Beyond the reference (feature package 2026-11-28)
* **AUTO threshold**: the threshold follows the running (1 s) vocal level, so quiet and loud passages are de-essed the
  same (test: −12.0 dB at 0 dB and at −20 dB input; fixed threshold −12.0 / −3.2 dB).
* **Spectral processing** (third option next to Wide/Split): reduces only the bins the sibilant occupies (weighted by
  1/3-octave-smoothed energy), keeping air and harmonics (test: sibilants −7.0 dB, 14 kHz air −0.35 dB; split −12 dB).
  Exact reconstruction without reduction; +512 samples latency @48 kHz; no oversampling.
* **S / SH** amount knobs: the spectral centroid of each sibilant decides between bright S and darker SH (lower the HP to
  ~2 kHz to catch SH). Test: S only → S −12 dB / SH −0.06 dB; SH only → S −0.18 dB / SH −10.1 dB.
* **Learn** (10 s): sets HP/LP from the spectrum of the detected sibilants (10 % / 97 % energy) and the threshold 6 dB
  below their median level (test: bursts 5–9 kHz → HP 4.85 kHz, LP 9.77 kHz).
* **Stats** (switchable): each reduced sibilant is marked with its peak reduction; summary of the visible 4 s.

## How it works
* **Detection**: 4th-order HP + LP (TPT SVF) on the input or side chain → peak envelope (2 ms) → gain computer
  `reduction = min(Range, level − Threshold)` → sliding maximum over the lookahead → attack (lookahead/2.5)
  and **program-dependent release** (20 ms + half the duration the reduction was active, ≤ 200 ms).
* **Single Vocal**: every 2.5 ms the last 20 ms are analysed: HF/LF ratio, energy-weighted 1 kHz sub-band
  spectral flatness in the detection band, zero-crossing rate, normalised autocorrelation (f0 80–500 Hz).
  `likelihood = sqrt(flatness · unvoicedness) · (0.5 + 0.25·ratio + 0.25·zcr)`; the reduction target is scaled by
  a smoothstep of the likelihood and released within 5 ms once the voice is voiced again. A fixed 10 ms
  analysis delay aligns the frames with the audio (included in the latency).
* **Split band**: `band = FIR_bp(x)` (Kaiser-windowed linear-phase band-pass = LP(LP-freq) − LP(HP-freq), ~4 ms),
  `out = (x_delayed − band) + band · gain` → at 0 dB reduction the output is exactly the delayed input.
* **Oversampling**: all paths (dry part, band part, gain) go through the same linear-phase half-band chain; an
  extra one-sample delay at 2× keeps the 4× latency an integer.
* 64-bit processing, sample-accurate parameter smoothing (20 ms), no allocations/locks in `process`.

## Results (details: `docs/results.md`)
* Split band null vs. delayed input: **−320 dB**; with 2×/4× OS −93 dB. Delta + wet = dry: −322 dB.
* Allround steady tone: reduction = min(range, overshoot) within 0.03 dB; lookahead 5 ms → −13.7 dB already
  in the 2 ms before the onset; lookahead 0 → output before the onset is bit-identical.
* Single Vocal synthetic vowels + 5–9 kHz bursts: bursts **−12 dB**, voiced segments ≤ **0.034 dB**;
  bright voiced tone (6–8 kHz partials): **0.03 dB** (Allround: 12 dB).
* Real speech (3 LibriSpeech readers, CC BY 4.0): threshold −30 dB → sibilant frames median **8.1 dB** reduction,
  vowel frames median **0.00 dB** (95th percentile 0.05 dB). Allround at −40 dB also cuts vowels by ~6 dB.
* Latency @48 kHz (lookahead on): Allround wide 720 samples (15 ms); split +96; OS 2× +69, 4× +76; Single Vocal +480
  (10 ms analysis alignment). Lookahead off: 0. CPU @48 kHz stereo: ~1 % (Allround wide) … ~7 % (Single Vocal split 4×).

## Tools
* `ess_render in.f32 out.f32 gr.f32 [--mode vocal|allround --thr --range --hp --lp --la --split --os --listen]`
* `tools/analyze_deess.py dry.wav wet.wav [--gr gr.f32] [--plot out.png]` — GR over time + spectrum difference
* `tools/speech_report.py SPEECH_DIR build/Ess/ess_render` — real-speech statistics (segmentation documented in the file)
* `tools/test_signals/Signals.h` — synthetic vowel/sibilant and bright-voiced signals used by the tests

## Known limitations
* Changing mode / processing / oversampling / lookahead on-off resets the filters and changes latency (short glitch); the lookahead amount itself is glitch-free.
* The scrolling display could only be checked without audio here (no audio device in the container).
* Not yet verified on macOS/auval at the time of writing — run `./build.sh`.
