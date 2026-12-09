# Calibration results

The dynamics and EQ plug-ins were calibrated against reference bounces of established commercial processors made with
matched settings (test programs: `tools/calibration/make_kit.py`, deterministic). Every tuning value lives in one
header per plug-in; nothing below required new user-facing controls.

Error measure: mean absolute difference of the gain-change curves (10 ms frames, active frames only) between our render
and the reference, averaged over the test segments (steps, staircase, drums, sustained, percussive, vocal-like, mix).
Calm uses the same measure per third-octave band. Values in dB, "before -> after".

## PEQ (`Source/dsp/AnalogPrototype.h`)
- **Q convention**: the Q shown acts as Q x 0.707 on bells, notch, band pass and on the resonance of the cuts
  (Q 1 = Butterworth cut) and as 0.707 x Q^0.46 on 12 dB/oct shelves and the tilt shelf (Q 1 = Butterworth shelf).
  The tilt shelf's gain is the level of its high side; the low side moves by the same amount in the opposite direction.
  Measured transfer functions (bells Q 0.5 / 1 / 2 / 4 / 10, cuts 12 dB/oct Q 2 and 24 / 48 dB/oct, shelves Q 0.71 / 1 / 2,
  tilt, notch, band pass) match within 0.00-0.05 dB rms from 30 Hz to 14 kHz in all three phase modes.
- Offline bounces in Natural / Linear phase now wait for the first filter kernel instead of passing the first
  milliseconds through unprocessed.
- Zero latency 0.40 -> 0.03, Natural 0.42 -> 0.02, Linear 0.39 -> 0.01, high bell 0.33 -> 0.04.
- **Dynamic bands**: detector reads 1.8 dB hotter; attack / release defaults 14 / 94 ms. Dynamic bell 0.73 -> 0.13;
  fast (1 / 10 ms) 0.12 and slow (50 / 500 ms) 0.20 with a static +6 dB gain on the same band.

## Press (`Press/Source/dsp/PressTuning.h`)
Main finding: the reference detects almost instantaneously and releases 3-4x faster than the release value suggested
to the previous tuning; the per-style character comes from the release law (program dependence, opto depth, a slow
branch) rather than from slow detectors.

| Style | before | after |
|---|---|---|
| Clean | 1.98 | 0.17 |
| Classic | 1.08 | 0.32 |
| Opto | 0.98 | 0.23 |
| Vocal | 2.20 | 0.60 (dual release) |
| Mastering | 1.10 | 0.50 |
| Bus | 0.91 | 0.29 |
| Punch | 0.87 | 0.22 |
| Pumping | 0.94 | 0.35 |
| Versatile | 1.22 | 0.23 |
| Smooth | 0.90 | 0.27 (release control kept effective) |
| Op-El | 1.10 | 0.23 |
| Vari-Mu | 0.47 | 0.08 |
| Upward | 2.60 | 0.09 |
| TTM | 1.22 | 0.82 |

- **Knob laws** (second set of reference bounces): attack = 10 ms x (Attack / 10 ms)^1.21, ratio slope from
  ((R - 1) / 3)^0.85, hold x 1.3, release exponent per style (Classic 0.67, Opto 1.31, Vocal 0.37, Op-El 0.94, others 1.04).
  Clean with Attack 1 / 50 ms, Release 50 / 500 ms, Ratio 2 / 10, Hold 50 ms: 0.11-0.72 (before 0.50-1.25);
  Opto / Classic / Vocal / Op-El at Release 500 ms: 0.26-0.58 (before 0.67-2.80). Knee 12 dB 0.31, lookahead 2 ms 0.22,
  auto release 0.20.
- **Upward**: the output sits 2.6 dB lower than the input-side law suggests and the detector is floored at -70 dBFS, so
  silence is not boosted endlessly (onset of a tone after silence: about +19 dB instead of the full range).
- **Character modes**: the detector now hears the saturated signal (pre position), and the drive acts at about 0.42-0.64 x
  its dB value. The reference stays nearly free of harmonics on a -20 dBFS tone even at Drive 12 dB; Tube is therefore
  almost linear at moderate levels. Tube / Diode / Bright at Drive 1, 6 and 12 dB: 0.21-0.43 (before up to 2.3).
- The static curves shown in the GUI follow the engine within 0.45 dB for most styles; styles with a near-instantaneous
  detector sit up to 2 dB (feedback styles up to 3 dB) off the drawn curve on a pure 1 kHz tone.

## Bands (`Bands/Source/dsp/BandsTuning.h`)
- Compress (dynamic / linear / minimum phase): 0.07-0.12 (already close).
- **Expand**: onset 15 dB lower and slope (1 - 1/R) x 0.81: static curve within 0.1 dB rms; real render 0.48 -> 0.08;
  ratio 4:1 and threshold -30 dB variants 0.14 / 0.20.
- Ratio 2:1 0.08, knee 0 dB 0.12; the attack / release range covers the reference's (fast ... ~300 ms, ~50 ms ... ~1.5 s): 0.08-0.13.

## Ceiling (`Ceiling/Source/dsp/CeilingTuning.h`)
- Attack / release defaults 274.9 / 400 ms (the reference's defaults).
- **Fast stage hold**: the fast stage holds its reduction instead of following low-frequency waveforms. A 50 Hz sine
  driven 5 dB into the Modern style: THD -31 dB -> -72 dB (reference -76 dB). Styles that do distort low frequencies in
  the reference (Transparent, Punchy, Dynamic, about -27 to -30 dB) are matched including their distortion.
- Per style, real renders (gain-change error, dB; 50 Hz distortion matches the reference in every style): Transparent 0.07,
  Punchy 0.10, Dynamic 0.08, Allround 0.09, Aggressive 0.09, Modern 0.09, Bus 0.09, Safe 0.11, true peak 0.11,
  oversampling 4x 0.10, gain +14 dB 0.35, lookahead 0 0.09. Second set (Modern): release 50 ms 0.10, release 1000 ms 0.11,
  attack 10 ms 0.21, lookahead 5 ms 0.11; Aggressive release 50 ms 0.09; Transparent gain +14 dB 0.24.

## Ess (`Ess/Source/dsp/EssTuning.h`)
- The reference's reduction is proportional to Range (Range 6 dB gives exactly half of Range 12 dB at every level) and
  saturates below Range. New gain law: reduction = min(Range, Range x 1.94 x (1 - exp(-overshoot / 45.8 dB))), fast
  detector (0.36 ms) and ballistics fitted jointly over six settings.
- **Threshold law**: Threshold -40 / -30 / -20 dB act like -36 / -30 / -24 dB (the reference reacts with about 0.6 dB
  per dB around -30 dB); piecewise linear, -80 and 0 dB unchanged.
- Real renders: single vocal wide 1.82 -> 0.09, single vocal split 1.42 -> 0.12, all-round wide 2.89 -> 0.18,
  range 6 dB 1.17 -> 0.05, range 20 dB 0.21, high-pass 4.5 kHz 2.05 -> 0.13, threshold -40 dB 0.74 -> 0.26,
  threshold -20 dB 0.20 -> 0.08, all-round threshold -40 dB 0.99 -> 0.27. Known deviations: all-round split 1.03 (the
  reference also reduces 2-4 kHz there and catches peaks harder), lookahead 0 ms 0.61 (the reference reduces hi-hats
  about 1 dB deeper without lookahead).

## Calm (`Calm/Source/dsp/CalmTuning.h`)
- All former constants (detection smoothing, envelope width, margin, soft / hard law, time scaling) are central. Joint
  band-metric fit over 15 settings (depth 2 / 5 / 7 / 10, soft / hard, detail 2 / 4 / 6 / 8, reference attack / release
  scales 0-10): mean 0.53 -> 0.43 dB per third-octave band.
- Depth acts as 0.5 x (Depth / 5)^2.19 (the reference reacts much more strongly at high depth). Real renders: default 0.37,
  hard 0.37, depth 2 0.06, depth 7 0.73, depth 10 1.72 (still the largest deviation: the reference regulates harder
  there), detail 2 / 6 / 8 0.29-0.52, fast / slow 0.40 / 0.29, hard depth 2 0.06.
- Reference attack / release scale (0-10) maps to roughly 50 ms x exp(0.6 x (scale - 5)) for attack; the plug-in's own
  ranges cover it, defaults unchanged.
