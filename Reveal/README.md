# Reveal — psychoacoustic masking analyzer and unmasking processor

Reveal shows which tracks mask which, computed with a published auditory model (ERB-scale excitation patterns with
level-dependent roex filters, tonality, forward/backward masking, partial loudness after Moore, Glasberg & Baer
1997 / Glasberg & Moore 2002/2005) — not by overlaying FFT spectra — and can reduce masking with a sidechain-driven
dynamic processor. No machine learning.

Status: phases A-E implemented and tested on Linux (model + validation, single-instance analysis, unmasking processor,
multi-instance communication, multi-track views). auval and the Logic multi-instance protocol need a Mac
(`./build.sh`, [docs/multitrack.md](docs/multitrack.md)).

![screenshot](docs/screenshot.png)

![session view](docs/screenshot_session.png)

## Use
- **Cut Masker** (default): put Reveal on the masking track (e.g. guitars) and route the target (e.g. vocal) into its
  side chain. **Lift Target**: Reveal on the target, masker in the side chain.
- **Listening** panel: profile MONITORS / HEADPHONES (outer-ear transfer and stereo default), level **Auto**
  (Quiet / Normal / Loud: the mix is assumed at 70 / 80 / 90 phon; Reveal finds the calibration itself, the default)
  or **Manual** (level of a full-scale sine at the listening position, 40-130 dB SPL, one value per profile).
  **CALIBRATE...** opens the assistant: Reveal plays pink noise at -20 dBFS RMS; type the level measured at the
  listening position with an SPL meter or a phone app.
  Model **PSYCHOACOUSTIC** (default, level dependent) or **LEVEL** (calibration-free, spectral overlap only).
  All listening settings are shared by the group.
- **Status line** (above the graph): what this instance does right now, in plain words - e.g. "Lowers Guitars only
  where and while it masks Lead Vocal (600 Hz - 3.2 kHz, at most -9 dB)", or why it does nothing (no side chain,
  silent side chain, Amount 0 %, bypassed).
- **Who changes what:** Reveal only changes the track it sits on. Cut Masker: Reveal on the masker (e.g. guitars),
  the target (e.g. vocal) in its side chain. Lift Target: Reveal on the target, the masker in its side chain.
- Main view: excitation patterns of target (pink) and masker (orange), the target's masked threshold (dashed), masked
  regions (red dots: masked now and regularly) and the loudness loss per ERB band (lower lane: bars = average over
  2 s, line = recent peak). Axis: ERB-number, Bark or log Hz.
- Heatmap: loudness loss of the target over the last 6 s (time x frequency, colour scale in dB).
- Read-outs: target loudness alone and in the mix (sone, phon), loss (%, averaged over 2 s), masker loudness, levels.
- **Roles** (header): ANALYZER (full view) or TRACK (only broadcasts its analysis to the Analyzer instances of its
  group; minimal CPU and UI). Group name and delay-compensation offset in the status bar; the SESSION list shows all
  other instances (name, role, same / other process, alignment, lag). The calibration is shared by the group.
- **SESSION view** (Analyzer, status bar SIDE CHAIN / SESSION): all tracks of the group as thin lines, the selected
  target highlighted with its masked threshold from all other tracks (or one selected masker), the loss lane and the
  heatmap of that pair (12 s), the **matrix** "who masks whom" (loss % of the column track caused by the row track,
  long-term while the column track plays; click a cell to select the pair) - the matrix shows how much of the column
  track's loudness comes back when the row track is removed from the mix - and the **conflict list**: pairs where a
  track takes noticeable loudness from a track that is at least as important (**priority** per track, status bar:
  Auto from the name, Lead, Normal, Background; a lead vocal covering keys is intended, keys covering the lead vocal
  is a conflict). Each conflict: verdict (STRONG / AUDIBLE / SLIGHT), how much loudness the masker takes, a suggestion
  ("lower Guitars at 1.2 - 4.7 kHz by about 6 dB, only while Lead Vocal is masked: Lead Vocal gets about 4 % louder in
  the mix"; range at most 2 octaves, cut = what the masker costs the target there in dB, 3 - 12 dB), the side chain of
  the masker's Reveal (OK / missing / silent / wrong track, identified automatically) and a button **LOWER <track>**.
  The session view itself changes no audio: the button sets Cut Masker, the range, Max Cut, Amount 70 % and
  Sensitivity 50 % on the masker's Reveal (like turning its knobs). It only has an audible effect when the target is
  routed into that Reveal's side chain. Each row shows live what that Reveal does ("-3.2 dB right now", "no side chain,
  changes nothing", range, Max Cut; "set by LOWER" / "adjusted by hand"); after LOWER the button becomes **UNDO LOWER**
  (back to the settings before it). The masker's own window says in its status line that LOWER set it and has the same
  UNDO LOWER button. Two equally important tracks that mask each other (drums and bass) give one conflict - the stronger
  direction, marked as mutual - so the list never suggests lowering both. Matrix and list refresh once a second.
  Loudness of every track (sone, phon) in the read-outs.
- Stereo analysis (display): Mono (sum), Left / Right (each channel one ear) or Mid / Side.
- **Unmask panel**: Amount (1 dB of change per dB of loudness loss at 100 %), Sensitivity (threshold =
  (100 % − sensitivity) × 12 dB of loss), Attack, Release, Max Cut (Cut Masker) / Max Lift (Lift Target; the inactive
  one is greyed out), Low / High frequency limits, Mix, Output; Apply (Stereo / Mid / Side), Processing (Low Latency:
  0 samples, dynamic minimum-phase bells; Linear Phase: STFT, 2048 samples at 44.1/48 kHz, reported to the host),
  Listen (Off / Delta / Target: Masked Parts / Masker: Masking Parts). The curve on the right shows the live gain change
  per ERB band (dB scale). The decision comes from the auditory model (partial-loudness loss), computed in the audio
  thread (deterministic, sample-accurate with the side chain).
- The analysis runs on a background thread; the audio thread only copies samples into lock-free buffers
  (no allocations or locks in processBlock, unit-tested).

- Model and all equations/constants: [docs/psychoacoustic_model.md](docs/psychoacoustic_model.md)
- Central tuning file: `Source/maskcore/MaskTuning.h`
- Validation against published data: `python3 tools/validate_model.py` (needs `cmake --build build --target maskcore_c`),
  report: [docs/validation/report.md](docs/validation/report.md)
- Multi-instance communication (shared memory, roles, alignment) and the Logic test protocol:
  [docs/multitrack.md](docs/multitrack.md)
- Unit tests: `build/Reveal/reveal_tests`, `reveal_state_tests` (state, parameter texts, pass-through / no allocations, GUI snapshot)
