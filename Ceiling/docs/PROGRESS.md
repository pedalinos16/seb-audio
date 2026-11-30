# Ceiling — progress
Order: A core + true peak + tests + auval · B metering · C GUI · D styles, oversampling, dither, unity/audition, calibration tools.

## Phase A — DONE
- Shared DSP (top-level Source/dsp, reused by Press): `Oversampler` (half-band cascade to 32x), `TruePeak4x` (4x polyphase,
  48 taps/phase), `LoudnessMeter` (BS.1770-4 / R128, histogram gating — used from phase B).
- Limiter core: input gain, DC filter, oversampling, optional transient shaper and soft clipper (per style), two-stage gain
  computer (slow stage with attack/program-dependent release, fast transient stage), separate transient / release linking,
  lookahead brickwall smoother (sliding minimum + two box filters: provably never above the requirement), final host-rate
  brickwall (sample peak, or true peak with a 20 kHz linear-phase low-pass in front), unity gain, audition, soft bypass,
  TPDF dither with 3 noise-shaping filters, meters, history ring for the GUI. Central tuning: `CeilingTuning.h` (8 styles).
- Tests: brickwall exact (-1.000000 dBFS) for all 8 styles x 3 materials x 1x/4x; true peak (independent ideal 4x FFT
  interpolation) <= -1.017 dBTP for ceiling -1 at 1x/2x/4x; transparent below the ceiling (-600 dB null; TP mode -120.8 dB on
  19 kHz-limited input); latency exact for 1x..32x, lookahead 0/1/5 ms, TP on/off; two stages; linking; fast automation.
- Found on the way: a 16-tap true-peak interpolator misses ISPs from content near Nyquist by up to 2 dB (white noise / clipper
  aliasing) -> 48 taps/phase + 20 kHz low-pass in true-peak mode.
- CPU @ 48 kHz stereo (cloud x86 core): 2.5 % (1x) ... 22 % (32x); latency 72 samples (1 ms lookahead, 1x) ... 238 (32x + TP).

## Phase B — DONE (metering, dither, unity/audition, distortion report)
- Output level now acts after the limiter core (core limits at 0 dBFS), like the reference: GR does not change with the output
  level and Unity Gain (output = -gain) gives a level-matched comparison. The final brickwall still holds the ceiling exactly.
- Loudness (shared `peq::LoudnessMeter`): EBU Tech 3341 cases 1-5 and 9 within 0.03 LU at 44.1/48/96 kHz; Tech 3342 LRA cases
  1-4 exact (10 / 5 / 20 / 15 LU); true peak of the fs/4 45-degree test sine -5.93 dBTP (expected -6.02, tolerance -0.4/+0.2).
- Dither: output exactly on the 16-bit grid, plain TPDF error variance 0.250 LSB^2 (theory 1/12 + 1/6), max 1.49 LSB;
  noise-shaping spectra follow |NTF|^2 within 0.4 dB (moderate: 3-tap E-weighted, strong: 9-tap F-weighted).
- Unity gain exact (-325 dB deviation); audition: limited + delta = gained input (-301 dB).
- Design fixes found by the THD report: the transient shaper (Dynamic) and the clipper (Allround/Aggressive/Bus) modulated
  steady sines (up to 7 % THD at 1 dB GR). Now the shaper has a 2 dB threshold and a smoothed gain, and the clipper only
  touches what rises more than its knee above a sustained-level envelope.
- THD+N report (1 kHz: all styles clean, < -108 dB; 50 Hz where release and period interact):
  Safe -61/-56 dB (1/6 dB GR), Bus -47/-38, Punchy -42/-33, Transparent -39/-33, Aggressive -33/-23 dB.

## Phase C — DONE (GUI)
- Scrolling level display (100 points/s from an SPSC ring): input (filled + outline), output (filled), gain reduction from the
  top, peak-GR labels per section; modes Fast (3 s) / Slow (8 s) / Very slow (20 s) / Off.
- Output peak meters with output-level marker, gain-reduction meter with peak hold, loudness bar (short-term or momentary) with
  scales LUFS / EBU +9 / EBU +18 / K-12 / K-14 / K-20, readouts momentary, short-term, integrated, range, true peak, max M; Reset.
- Controls: style (with its description), oversampling, true peak, DC, dither + noise shaping, unity gain, audition; knobs gain,
  output level, lookahead, attack, release, transient link, release link (double-click = type a value, Alt-click = default).
- Compact layout toggle, undo/redo (+ Cmd-Z), A/B/A>B, resizable; headless snapshot test (docs/screenshot.png).

## Phase D — DONE
- 8 styles in the central tuning file, oversampling 1–32×, dither + noise shaping, unity gain / audition (all in place since
  A/B and verified there); style report test (drums / full mix: loudness, crest factor, GR mean and movement per style —
  Aggressive loudest, Safe quietest with the highest crest factor).
- Calibration kit: `tools/make_limiter_testset.py` (8 files), `tools/ceiling_render` (CLI render + GR trace),
  `tools/compare_limiter.py` (alignment, GR curves, transient zooms, spectra, loudness / true peak / crest summary),
  `docs/calibration_guide.md` (exact settings to render through the reference, what to tune for which observation).
- README.
