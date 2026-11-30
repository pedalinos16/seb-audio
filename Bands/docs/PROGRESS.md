# Bands progress
- Research + targets: done.
- Phase A (Dynamic Phase engine, per-band dynamics, tests): in progress
- Phase B (GUI), Phase C (Linear/Minimum Phase), Phase D (sidechain, trigger range, M/S, oversampling, mix): open

## Phase A — DONE
- Dynamic Phase engine: per band HighShelf(lo,+G)·HighShelf(hi,−G) (analog-matched, Holters–Zölzer order = slope/6), exact identity at 0 dB.
- Per-band dynamics: compress / limit / expand / gate / upward, soft knee, range, RMS detection (sine-peak calibrated), stereo link,
  Mid/Side, separate trigger range, external side chain flag, lookahead 0–20 ms (sliding extremum), frequency- and program-dependent
  attack/release, solo/mute/bypass, mix 0–200 %, out gain, soft bypass, float + double.
- Gain coefficient cache in peq::BandChain (opt-in, 0.5 dB grid, interpolated): CPU 18 % → 5.6 % of one core (6 bands, stereo, 48 kHz).
- Tests (bands_tests): null −290 dB at 44.1/48/96 kHz; static curves all modes within 0.06 dB; isolation 200 Hz −0.0004 dB with
  2–4 kHz band at −8.6 dB; trigger 100 Hz → 5 kHz −8.35 dB; lookahead 10 ms = 480 samples latency, −20 dB before onset; modulation stable.
- Plugin target Bnd1 (AU/VST3), parameters (6 bands × 22 + global), state round trip + latency tests (bands_state_tests).

## Phase B — DONE
- Interactive display: log frequency 10 Hz–30 kHz; per band a region with draggable edges (snap to neighbouring edges within 8 px),
  body drag = move band + threshold (vertical), Alt = vertical only, Shift = fine, wheel = range, Cmd/Ctrl+wheel = ratio,
  double-click empty = new band, double-click band = bypass, right-click = menu (mode, stereo, solo/mute/bypass, trigger, SC, delete).
- Live: per-band gain-change fill (actual filter magnitude at the current gain) + total curve, detection level marker vs threshold,
  live GR readout, separate trigger range bracket.
- Analyzer pre (filled) / post (line) / both / off, freeze. Selected-band panel (11 knobs + mode/stereo/slope + solo/mute/bypass/
  trigger/SC/delete), global processing mode, oversampling, mix, output, in/out meters, undo/redo (+ Cmd-Z), A/B/A>B,
  double-click any knob to type a value, Alt-click resets. Resizable 860×540 – 2400×1500.
- Headless snapshot test renders the editor (bands_state_tests "[gui]").

## Phase C — DONE
- Minimum Phase: every band is a Linkwitz-Riley 3-way split in series (LR2 for <= 12 dB/oct, LR4 <= 30, LR8 above), the low part
  passes the matching allpass, so with no gain change each band is an exact allpass. Edge frequencies smoothed (20 ms, log),
  structure changes (slope class, open edges, stereo mode, on/off) crossfade out/in over 20 ms. Zero latency.
- Linear Phase: per inner band edge a linear-phase low-pass M(f) = 1/(1+(f/fc)^(slope/6)) (-6 dB at fc, LP + HP = 1),
  2L taps (L = 2048 @ 44.1/48 kHz, 4096 @ 88.2/96), Blackman window, uniformly partitioned overlap-save (P = L/4), L/R packed as
  one complex signal. Regions between sorted edges telescope exactly back to the delayed input, so the reconstruction is perfect;
  overlapping bands multiply (2x2 matrices for L/R and M/S). Latency L + P (2560 @ 48 kHz) + lookahead, reported exactly.
  Kernel changes: at most one edge redesigned per block, crossfaded over one block.
- Mode switching: 10 ms fade out, switch, fade in.
- Display curve now uses the actual response of the active mode (verified against the processed signal: worst 0.05 dB).
- Tests: linear null -317 dB at 44.1/48/96 kHz with exact latency; minimum phase flat to 0.0000 dB (6 bands, slopes 6-48);
  static curve -7.53 dB (theory -7.5) in both modes; isolation 200 Hz < 0.001 dB; overlapping bands -12.00 dB; mode switching stable.
- Fixed on the way: a fade that toggled between 1 and 1-1/960 every sample (made minimum phase deviate 0.009 dB).
- CPU (6 bands, stereo, 48 kHz, cloud x86 core): Dynamic 6.4 %, Linear 7.8 %, Minimum 5.9 %.

## Phase D — DONE
- Oversampling 1×/2×/4×: three cores (prepared at 1/2/4 × rate) behind linear-phase half-band resamplers for audio and
  side chain; lookahead quantised to the factor, a one-sample pad at 2× makes the 4× latency an integer (impulse peak exactly
  at the reported latency). Switching fades out/in (10 ms).
- External side chain, separate trigger range, Mid/Side, stereo link, mix 0–200 % — verified in all processing modes.
- Fixed: a full-range band (both edges open) in Dynamic Phase applied no gain (now a per-sample broadband gain).
- Tests D1–D5 green; README with usage and measured results; screenshot rendered by the headless GUI test.
