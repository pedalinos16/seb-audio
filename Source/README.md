# Equal (technical name PEQ) — 24-band dynamic parametric EQ

Analog-matched 24-band parametric EQ of the Seb Audio bundle (overview: [../README.md](../README.md)).
Bundle / target name `SebAudio_PEQ`, AU subtype `Peq1`; the sources are in `Source/` (DSP core `Source/dsp`, GUI `Source/gui`,
Mixing Assist `Source/assist`), the tests in `tests/`.

![Equal](../docs/v2/peq.png)

## Build

macOS (Apple Silicon or Intel; universal binary by default):

```bash
./build.sh
```

`build.sh` configures + builds Release, runs the unit tests, copies all `SebAudio_*.component` bundles to
`~/Library/Audio/Plug-Ins/Components/`, ad-hoc codesigns them and runs `auval -v aufx <code> SbAu` for each
(the script exits non-zero if auval fails). Then rescan plug-ins in Logic (Plug-in Manager).

Linux (development / tests / standalone):

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
./build/peq_tests && ./build/peq_state_tests_artefacts/Release/peq_state_tests
```

## Mouse controls

| Action | Result |
|---|---|
| Double-click empty area, or click + drag on empty area | add a Bell band there (drag keeps moving it) |
| Click a band's curve | select that band |
| Drag node | frequency + gain (Shift: fine) |
| Mouse wheel over node | Q (Shift: fine) |
| Alt/Option-click node | delete band |
| Alt+Shift-click and hold node | **solo** the band while held (drag to sweep it); the **S** button in the band panel latches solo |
| Double-click node | toggle band on/off |
| Right-click node | menu: type, slope, stereo placement, enable, delete |
| Click node | select → band editor docked at the bottom (type icons, slope, placement, Freq/Gain/Q, DYNAMIC section) |
| Hover node or curve | floating card: band, type, values, **S** (solo) and **ON** buttons (stays briefly so the buttons can be reached) |
| Rest the mouse ~1.5 s on any control | help text beside the pointer (off / on with **?** in the header, for all Seb Audio plug-ins) |

Top bar: dB range (±3/6/12/30), analyzer on/off, post-EQ spectrum on/off (pre is always drawn when the analyzer is on),
sidechain spectrum (SC), output gain, bypass. Right of the graph: IN / OUT peak meters (peak hold value above,
red from -0.1 dBFS).

## Mixing Assist

**ASSIST** (status bar) opens a side panel: choose what is on the track (vocal, guitar, bass, ...), play, click
**LEARN**; Equal proposes up to six EQ moves (low cut, resonances, muddy / boxy / harsh / sibilant regions, presence,
air), each with a short reason, shown as dashed ghost bands. **ADD** makes a proposal a normal band. Rule-based, no
machine learning; a starting point to refine by ear. Details, rules and profiles: [docs/MIX_ASSIST.md](../docs/MIX_ASSIST.md).

## Dynamic EQ (Phase B)

Every gain-type band (bell, shelves, tilt) can be made dynamic: press **DYNAMIC** in the band editor.

* **Detector**: band-pass at the band's own frequency/Q (TPT SVF, unity peak), on the band's stereo
  placement signal (L, R, M, S or stereo-linked max) — or on the external **sidechain** bus (enable the
  sidechain in Logic's plug-in header and press SIDECHAIN).
* **Level**: 50/50 blend of a held peak (30 ms) and RMS (5 ms), then attack/release ballistics.
* **Gain computer**: soft knee; offset = sign(range) · min(|range|, overshoot). With a negative range the
  band's level is held at the threshold until the range is used up; a positive range boosts above threshold.
* **AUTO** threshold follows the slow (3 s) average band level.
* Gain changes go through the same per-sample-interpolated SVF coefficients as automation → no zipper noise.
* GUI: dashed live curve, a range bar on the node, and a white dot at the current dynamic gain.
  Dynamics apply to gain-type bands only (not to cuts, notch, band-pass).

Tests (`[dyn]`): gain computer, below-threshold equals static, held-at-threshold accuracy (−13.98 dB for an
expected −14 dB at 44.1/48/96 kHz), frequency selectivity, sidechain, steady-state modulation spurs −85.6 dB
(target < −80 dB), smooth on/off.

## Phase modes (top bar)

| Mode | What it matches | Latency @48 kHz | How |
|---|---|---|---|
| **Zero Latency** | analog magnitude (≤0.03 dB) | 0 | 4× IIR (allpass half-band) oversampling + matched SVF sections |
| **Natural Phase** | analog magnitude **and** phase (≤0.05 dB, ≤0.9°) | 140 samples (2.9 ms) | linear-phase FIR oversampling + same IIR sections + short FIR correction |
| **Linear Phase** | analog magnitude, zero phase | Low 26.7 ms … Max 352 ms | symmetric FIR from the summed analog magnitudes, partitioned FFT convolution |

Changing the mode or resolution changes the reported latency (Logic compensates automatically; it is
reported from the message thread). Switching modes resets the filters (a short glitch while playing).

### Natural Phase (Phase C) — approach and why
The matched IIR sections already match the analog *magnitude*; their *phase* differs (bells up to 12°,
low cuts 25°, high cuts up to 180° near the stopband, measured at 176.4 kHz), and the zero-latency IIR
oversampler rotates the phase near 20 kHz. Natural Phase therefore
1. oversamples with **linear-phase FIR half-bands** (Kaiser, 100 dB; 139 + 27 taps → 75.5 samples latency,
   phase exactly linear, ripple 0.0003 dB), so resampling is a pure delay;
2. runs the **same IIR bands** (modulation-stable, so automation and dynamics stay click-free);
3. applies a **128-tap FIR correction** at the base rate (256 @88.2/96 k, 512 @176.4/192 k):
   `C(f) = A(f) · D(f)⁻¹ · e^(−jωDc)` with A = analog, D = digital 2×2 stereo matrices (per-band L/R/M/S
   placement), full correction up to 20 kHz, faded to a pure delay towards Nyquist and in stopbands below
   −90 dB. It is designed on a background thread whenever settings change and crossfaded in (20 ms).
Total latency = ceil(resampler + taps/2): 140 samples @44.1/48 k (3.2/2.9 ms), 197 @96 k (2.1 ms).
This is cheaper and far lower-latency than doing the whole EQ as an FIR, and the long low-frequency
behaviour stays in the IIR filters where it is exact. During fast automation/dynamics the correction
follows with ~15–40 ms delay (the IIR part itself is always exact in magnitude).

### Linear Phase (Phase D)
* Target: product of each band's analog **magnitude** (2×2 matrix for L/R/M/S), sampled on 2L bins,
  IFFT → zero-phase impulse, centred at L/2, windowed to L taps.
* Resolution presets (taps at 44.1/48 kHz; ×2 at 88.2/96, ×4 at 176.4/192): Low 2048, Medium 4096,
  High 8192, Very High 16384, Max 32768. Partition P = max(256, L/64). **Latency = L/2 + P** (exact).
* Uniformly partitioned overlap-save FFT convolution; kernels designed on a background thread
  (triple-buffered), crossfaded over ~30 ms; an identity kernel runs until the first design arrives.
* Window: Kaiser β=1 for Low–High, rectangular for Very High/Max (measured: tapering the window kills the
  long low-frequency tails; at Max every test case incl. 30 Hz 96 dB/oct cuts is within 0.06 dB).
* **Pre-ringing trade-off**: a linear-phase filter rings symmetrically before transients; steep/narrow
  low-frequency filters ring longest. Longer kernels = more accurate low end but more latency and longer
  potential pre-ringing; use the lowest resolution that is accurate for your lowest band.
* Measured accuracy @48 kHz (bands ≥ 1 kHz / all incl. extreme 30–40 Hz cases):
  Low 0.38 / 27 dB, Medium 0.13 / 20 dB, High 0.03 / 12 dB, Very High 0.01 / 3.6 dB, Max 0.003 / 0.06 dB.
* Dynamic EQ in Linear Phase updates with the kernel (tens of ms), i.e. it is slow; use Zero Latency or
  Natural Phase for fast dynamics.

## DSP (Zero Latency mode — Phase A)

* Each band is defined by its **analog s-domain prototype** (`Source/dsp/AnalogPrototype.cpp`):
  RBJ bell/shelf/notch/band-pass, Holters–Zölzer higher-order shelves (6–48 dB/oct), tilt shelf,
  Butterworth cuts 6–96 dB/oct (Q scales the highest-Q pair; 0.707 = pure Butterworth, −3 dB at cutoff).
  Q convention is set in one place: `peq::kQMode` (proportional/RBJ or constant-Q).
* **Internal rate ≥ 176.4 kHz** (4× at 44.1/48 kHz, 2× at 88.2/96 kHz) using minimum-phase polyphase IIR
  allpass half-band filters (zero reported latency, image rejection ~117 dB, passband ripple < 1e-10 dB).
* **Matched section design** (`SectionDesign.cpp`): poles by impulse invariance, expressed directly in
  the TPT/SVF domain (`s' = tanh(pT/2)`), zeros by a weighted least-squares magnitude fit (relative error,
  10 Hz–20 kHz) with structural constraints (DC zeros for cuts/band-pass, exact notch zeros), then
  minimum-phase spectral factorisation. Why: at 1× no 2nd-order digital section can meet 0.1 dB for all
  shapes near Nyquist (measured, see `DESIGN_NOTES.md`); at ≥176.4 kHz this design does.
* **Modulation-stable structure**: Cytomic TPT state-variable filter in double precision; parameters
  smoothed ~20 ms (log-freq, dB, log-Q), coefficients redesigned every 16 base samples and linearly
  interpolated per sample (stable for g, k > 0). Type/slope/placement/on changes crossfade between two
  filter chains over 20 ms. Output gain and bypass are smoothed.
* Per-band stereo placement Stereo/Left/Right/Mid/Side. Mono and stereo layouts.
* `processBlock` is allocation-, lock- and log-free. Analyzer audio goes to the GUI via a lock-free FIFO.

## Verification

* `peq_tests` (Catch2): full engine impulse response (oversampling included) vs. analytic analog prototype
  at 44.1/48/96 kHz, 164 cases each (bells, shelves 6/12/24, tilt, cuts 6…96, notch, band-pass).
  **Result: worst 0.029 dB** (tolerance 0.1). Acceptance case +12 dB bell @15 kHz Q 1 @44.1 kHz: 0.0005 dB.
  Audio-rate modulation of 8 bands with noise: no NaN/Inf, bounded. Gain step: no click.
* `peq_state_tests`: state save/restore including GUI size, value-to-text.
* `peq_tests [natural]` / `[linear]`: magnitude **and** phase vs. analog after removing the reported latency
  (Natural: ≤0.045 dB, ≤0.83° at 44.1/48/96 kHz incl. a 4-band L/R/M/S mix), click-free kernel crossfades,
  mode switching.
* `peq_render`: render the plugin IR to WAV, e.g.
  `peq_render --fs 48000 --mode natural --band bell,1000,6,1 --band lowcut,80,0,0.707,24 -o mine.wav`
  (`--mode zero|natural|linear`, `--res 0..4`; the latency is removed by a circular shift so linear-phase
  pre-ringing is kept; `--keep-latency` to keep it; `--analog` renders the ideal analog-prototype IR).
  Example null test: Natural Phase vs. `--analog` → 0.012 dB, 0.047°, residual −66 dB (PASS).
* `tools/compare_ir.py mine.wav reference.wav [--align] [--plot diff.png]`: magnitude (dB) and phase (deg)
  difference 20 Hz–20 kHz + null residual. Render the reference in Logic at identical settings.
* `peq_bench`: CPU per band at 48 kHz stereo.

## CPU (`peq_bench`, Linux x86-64 container, 48 kHz stereo, audio thread, % of one core)

| Mode | 0 bands | per Bell | per Bell, automated | per Low Cut 96 dB/oct |
|---|---|---|---|---|
| Zero Latency | 0.9 % | 0.21 % | 0.57 % | 1.6 % |
| Natural Phase | 3.4 % | 0.21 % | 0.57 % | 1.7 % |
| Linear Phase (High) | 1.5 % | ≈0.1 % | ≈0.1 % | ≈0.1 % |

Linear Phase costs ~2–3 % total for every resolution, independent of the band count (the kernel
design runs on a background thread and is not included).

## Known limitations (Phase A)

* Zero Latency mode matches **magnitude**, not phase (use Natural Phase for phase-accurate results).
* Shelf/tilt Q is clamped to 10; ±30 dB shelves with Q≈10 centred above 20 kHz can deviate up to ~0.3 dB.
* Q applies to 2nd-order shelves only (higher orders are Butterworth-aligned); band-pass/notch are 12 dB/oct.
* The analyzer is fed in float processing only (Logic uses float).
* AU build + auval verified on macOS via `./build.sh` (Command Line Tools only, no full Xcode needed).
* Not yet implemented: auto output gain, per-band solo, analyzer peak hold / resolution selector,
  analyzer frequency grabbing.
* Mode switching while playing resets the filters (short glitch); Linear Phase dynamics are slow (see above).

### Band solo
Hear only the range a band acts on, applied after the EQ (so the band's own boost/cut is included): Bell / Notch / Band Pass →
band pass at the band frequency with the band's Q (unity at the centre); Low Shelf / Low Cut → 24 dB/oct low pass at the band
frequency; High Shelf / High Cut → 24 dB/oct high pass; Tilt → unfiltered; Mid / Side / Left / Right bands → only that
channel. Switching crossfades over 20 ms. Solo is a listening aid: not saved with the project and not automatable. The graph
shades the audible range. Tests: `tests/SoloTests.cpp` (bell 1 kHz Q 4: 100 Hz / 10 kHz −32 / −33 dB, shelf/cut regions
−80 dB outside, side band on mono = silence, solo off = exact pass-through, click-free switching).
