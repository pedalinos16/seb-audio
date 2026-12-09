# Press — compressor (AU / VST3)

Part of **Seb Audio** (manufacturer "Seb Audio", code `SbAu`), plugin code `Prs1`. Built, tested and auval-validated with the
other plug-ins by the top-level `./build.sh`; release packages (AU + VST3) by `tools/release/package_macos.sh`.

![screenshot](docs/screenshot.png)

## Controls
Threshold, Ratio (to ∞), Knee (hard … 72 dB), Range (max gain change), Attack (5 µs … 250 ms), Release, Auto Release, Hold
(0–500 ms), Lookahead (0–20 ms, smooth) with **Lookahead Max** that fixes the reported latency, Makeup / Auto Gain, Dry/Wet,
Output. **14 styles** (Clean, Classic, Opto, Vocal, Mastering, Bus, Punch, Pumping, Versatile, Smooth, Op-El, Vari-Mu,
Upward, TTM) — each a documented combination of detector (peak / RMS blend), feed-forward or feedback topology, minimum
knee, attack / release scaling, two-stage program-dependent release, opto behaviour (release slows with depth and history,
attack faster for big overshoots), upward gain computer, three-band TTM and gain-path saturation, all in
`Source/dsp/PressTuning.h`. **Character**: Tube (asymmetric, even harmonics), Diode (odd), Bright (HF-emphasised) with Drive,
pre/post routing and slow drift. **Side chain**: external input, listen, 6-band side-chain EQ with all Equal shapes plus
brickwall and all-pass, bands Stereo / Mid / Side. **Stereo**: link, Stereo, Mid/Side, Mid only, Side only, Mid > Side,
Side > Mid. Oversampling up to 32× (linear phase) for the gain stage and character. 64-bit, smooth parameters.

## GUI
Knee display (transfer curve + live dot), scrolling input / output / gain-change display, input / output / GR / momentary
loudness meters, circular side-chain meter, side-chain EQ editor (Equal interaction model), undo/redo, A/B, double-click value
entry.

## Verified (press_tests, press_state_tests)
- Static curves of all 13 static styles within 0.11 dB of theory (hard/soft knee up to 72 dB, range, ∞:1, upward); feedback
  styles' equilibrium equals the feed-forward curve for a hard knee.
- Step responses (+10 / −10 dB) measured per style, e.g. Clean 12 / 278 ms, Punch 4 / 115 ms, Opto 29 / 580 ms,
  Pumping 8 / 50 ms (63 % attack / release at attack 10 ms, release 150 ms).
- Hold, lookahead (−19.6 dB before a burst with 5 ms), auto release (521 ms after sustained vs 109 ms after percussive).
- Stereo link and all six stereo modes exact; side-chain EQ (low cut, brickwall, bell, all-pass, side-only); external side chain.
- TTM: loud bass −11 dB and quiet treble +11 dB at the same time.
- Character: Tube H2 > H3, Diode H3 > H2; oversampling 4× lowers aliasing from −19 dB to −101 dB.
- THD+N report per style and character, 1× / 4×; latency exact for every oversampling × lookahead setting; transparent
  below threshold (−600 dB null); fast automation of every parameter stable.
- CPU at 48 kHz stereo: ~1.1–1.4 % per style; Tube + 32× oversampling 21 %.

Calibration against the reference: `docs/calibration_guide.md`, `tools/compare_comp.py`, `tools/make_comp_testset.py`.
