# Compare — progress
Order: A loading, playback, A/B, level match, loops, align, meters, solo + tests + plugin · B Analysis analysis + tests ·
C GUI (wave transport, tabs, meters, analysis display, settings, compact) · D send companion, README.

## Phase A — DONE
- DSP: Track (windowed-sinc resampling to the session rate: -104 dB error 44.1 -> 48 kHz, -113 dB alias rejection; K-weighted
  100 ms loudness blocks -> integrated loudness of the whole file or any loop; waveform overview), engine (Mirror = host
  position + align, Free with seek and loop wrap, reference silent while the host is stopped, 20 ms Original/Reference and
  track-switch crossfades, gains, Mix, frequency-solo band (4th-order Butterworth edges), meters for original (pre-gain) and
  reference (post-gain), capture ring for align, analysis feeds), pure level-match function (to original / quietest / -14 LUFS,
  single / all), two-stage track align (8x decimated FFT correlation + full-rate refinement).
- Tests: resampling, track loudness (-22.99 for a -23 sine), mirror and loop sample-exact, A/B max step 0.139 vs the signals'
  own 0.146, host stopped = silence, level match all modes within 0.01 LU, align exact (score 0.994 vs 0.009 for an unrelated
  track), solo band (-0.5 dB inside, -80 dB outside).
- Plugin Cmp1: parameters, files decoded on a background thread (JUCE formats; mp3/m4a through the system decoder on macOS),
  lock-free install, safe deletion after the audio thread moved on, timer-driven level match, loops snapped to the host's
  beat grid, align jobs, "Send" side-chain input as an extra tab, state with paths / names / gains / align / loops, reload on
  sample-rate change. State test: load 2 files (one resampled), level match to the original within 0.01 LU, full recall.

## Phase B — DONE (Analysis analysis)
- Analyzer (100 ms frames): STFT (~85 ms Hann, 50 % hop) into 61 bands of 1/6 octave (20 Hz - 20 kHz), mid and side energy;
  octave filter bank (10 bands, 31.5 Hz - 16 kHz) for punch = envelope crest over 400 ms (max sub-block power of >= 10 ms /
  >= 2 periods vs. mean power).
- Summary: band level relative to the total (dB), width = side / (mid + side) energy, mean crest of the non-silent blocks.
  Level line ("EQ match") = reference relative level - original relative level, 1/3-octave smoothed, +-24 dB.
  Punch = original crest - reference crest.
- References are analysed once at load (summary of the whole track or the active loop); the original (and the send input)
  live on a background thread: last 3 s / 10 s / integrated since RESET.
- Tests: identical spectra -> level line within 0.6 dB; +6 dB shelf above 3 kHz -> 12 kHz vs 150 Hz = 5.96 dB; width mono 0,
  independent channels 0.49; decaying hits vs. the same hits compressed: every band positive (+1.35 dB at 31 Hz rising to
  +4 dB in the highs; low bands smaller because narrow band-passes ring), identical material 0.00; live plugin test: original
  700 Hz vs reference 1 kHz -> -24 / +24 dB at those frequencies.

## Phase C — DONE (GUI)
- Wave transport: overview waveform of the selected reference, playhead, loops (drag = new loop snapped to the host's beat grid,
  click inside = activate / deactivate, drag edges, x deletes), Free click = jump, Mirror / Free, Track Align menu (automatic
  selected / all, reset, manual sample slider + Mix), Level Match menu (on/off, three modes, single / all), drag and drop or
  click to add files.
- Track tabs (rows of four, x removes, extra "REFERENCE SEND" tab when the send input is connected).
- Centre: + Add reference tracks, ORIGINAL / REFERENCE (left arrow toggles), peak meters (sample peak or dBTP) and loudness
  meters (integrated or short-term) for both, gain slider for whichever is heard (manual change disengages level match,
  double-click = 0 dB), RESET (meters and analysis).
- analysis display: level line (EQ match or difference), stereo width (of what is heard), punch dots (distance from 0 dB =
  punch difference, opacity = size), hover dB / Hz readout, Ctrl/Cmd-click freezes the level line, click = solo band (one
  octave), click inside = solo on/off, drag edges, x deletes; auto scale or +-5/10/15/20 dB (click the scale labels).
- Settings menu (visuals, refresh 3 s / 10 s / integrated, scale, meter modes, mirror default), compact mode, resizable.

## Phase D — DONE
- CompareSend (CmpS): pass-through plugin that writes its audio into a named POSIX shared-memory ring indexed by the host
  position; Compare reads the same positions in the same render cycle and shows it as the "REFERENCE SEND" tab (the side-chain
  input still works as an alternative). Test: bit-exact hand-over, future positions refused, heartbeat-based "connected".
- README; build.sh installs and validates both plugins.
