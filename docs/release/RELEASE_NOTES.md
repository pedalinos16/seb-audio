# Seb Audio 2.2

Seb Audio 2.1 was not published separately; its changes (the repair suite Fix and the calibration) are part of 2.2 and
listed under 2.1 below.

- **Windows** (new) – every plug-in now also runs on Windows 10 (version 1809 or later) and Windows 11, 64-bit (x64), as VST3
  (Align: VST3 with ARA 2). Installer with plug-in selection; manual install from the zip is possible too.
- **Align** (new) – vocal alignment: a dub (double, backing vocal, ADR) is aligned to a guide in time and, optionally, in pitch
  (Contour or Notes, formants kept) and level. ARA 2 plug-in (macOS: Audio Unit, Windows: VST3; insert it on the guide track
  and on the dub tracks, every dub region is aligned in the background and plays back aligned), manual sync points in the
  shift lane, Flexibility / Max Shift / Transient Protection, Monitor (Guide / Dub / Aligned / Guide + Aligned).
  - Transparent sound: the aligned dub stays the original recording, only shifted in time; the shift changes by short,
    phase-matched splices, preferably in pauses, breaths and just before consonants (on a real double about 90 % of the
    result is the untouched original). The shift lane shows the shift actually played (solid) and the computed target (dashed).
  - **Transfer** for hosts without ARA works automatically: every instance records while the host plays (any passages, any
    order; passages not played yet are hatched); when playback stops, the dub tracks align themselves. Edited passages are
    detected on the next pass and only those are aligned again. The first instance becomes the guide, further ones dubs; a
    dub can choose its guide track, the guide window lists the dub tracks and their state. EXPORT / DRAG ALIGNED saves the
    aligned dub or drops it into the arrangement. Recordings cover the first 10 minutes and use memory only for the passages
    played; the guide recording is kept with the project. A hint appears when a dub is shifted by an even amount (latency
    of a plug-in before Align); passages played at another speed (varispeed) are not recorded.
- **Reveal** (new) – psychoacoustic masking analyzer and unmasking processor: shows which tracks mask which with an auditory model
  (excitation patterns, masked threshold, loudness loss per band, heatmap) and lowers the masker only where and while it masks the
  target (Cut Masker) or lifts the target (Lift Target). Several instances form a group: session view with masking matrix,
  conflict list with suggestions and track priorities. LOWER in the conflict list shows live what the masking track's Reveal
  does and can be undone (UNDO LOWER). Listening level automatic or calibrated (Monitors / Headphones).
- **Mixing Assist** in **Equal**, **Press**, **Ceiling**, **Bands** and **Calm** – choose the source, play, LEARN: rule-based
  starting points with a short reason for each (Equal: EQ moves as ghost bands; Calm: depth-curve nodes; Press / Ceiling /
  Bands: parameter changes). ADD applies one proposal, ADD ALL the rest, one undo step; no machine learning. Checked with the
  real plug-ins on real recordings: Equal leaves sung notes and their harmonics alone and stays moderate (narrow cuts at most
  −6 dB, at most two resonance cuts); Press proposes thresholds that take off what they say; Ceiling reaches the streaming
  target within about 0.5 LU; Bands proposes at most two bands with gentle ratios for ranges that jump out of the balance;
  Calm finds narrow resonances and harsh / sibilant / boxy ranges (replaces the former LEARN). The proposal list scrolls
  when it does not fit.
- **Help texts in every plug-in** – rest the mouse on a control for a short explanation; the **?** button in the header switches
  them off or on for all Seb Audio plug-ins at once.
- **Uniform knob operation in every plug-in** (Align included) – Shift+drag = fine, mouse wheel, double-click = type a value,
  Alt/Option-click = default; Cmd+Z / Cmd+Shift+Z (Windows: Ctrl) for undo / redo.
- **Equal** – IN / OUT peak meters; a floating band card on hover (values, Solo and On).
- **Bands** – a floating band card on hover (mode, range, threshold / ratio / range, live gain, Solo / Mute / Bypass).
- **New names**: PEQ is now **Equal**, Rider is now **Ride** (display names only: sessions, presets and automation keep working).
- Manual with chapters for Align and Reveal, Windows installation and new screenshots of every plug-in.

# Seb Audio 2.1 (not published separately, part of 2.2)

- **Fix Hum** (new, first module of the repair suite “Fix”) – removes 50 / 60 Hz mains hum and up to 40 harmonics, detects the
  mains frequency and follows its drift, zero-latency notches or linear phase, “protect music”, output-removed-only listening,
  11 presets. Measured on speech and music: 30–40 dB hum reduction at the default settings.
- **Fix Plosive** (new) – finds plosive pops and lowers only the low end for their duration, 18 ms lookahead, gentle / strong,
  frequency limit, output-removed-only listening, 9 presets.
- **Fix Breath** (new) – finds breaths (pitchless, not sibilant, quieter than the voice) and lowers them by a fixed amount
  or to a target level, with fades and 200 ms lookahead; voice and consonants untouched, 8 presets.
- **Fix Click** (new) – removes digital, edit and vinyl clicks by interpolation and mouth clicks in vocals (high band only),
  click widening, frequency skew, output-clicks-only listening, 8 presets.
- **Fix Crackle** (new) – removes dense vinyl / shellac / interface crackle in up to three passes, protects brass and
  buzzy voices, constant latency at every quality, 8 presets.
- **Fix Clip** (new) – restores clipped peaks by constrained autoregressive interpolation, auto detection of digital
  clipping or a manual threshold for soft clipping, level histogram, automatic headroom, 8 presets.
- **Fix Noise** (new) – broadband and tonal noise reduction: adaptive noise estimate or a learned profile (stored with
  the session), separate reduction for tonal noise, drawable reduction curve, artifact control, output-noise-only
  listening, 9 presets.
- **Fix** (new) – the repair suite as one plug-in: all seven modules as stations of a chain, each with its full page,
  switchable and reorderable, only the latency of active stations is reported, chain presets. The single plug-ins remain.
- **Ceiling** – “Modern” recovers faster after isolated short peaks (closer to the reference behaviour).
- **Calibration of the dynamics and EQ plug-ins** against reference bounces of established processors (details and per-plug-in
  numbers: `docs/calibration_results.md`). User-visible changes:
  - **PEQ** – the Q value acts like the reference (bells, notch, band pass, cuts, shelves); the **Tilt Shelf gain is now the level of its
    high side** (+6 dB = +6 dB up, −6 dB down; before: ±3 dB); dynamic bands: detector 1.8 dB hotter, defaults 14 / 94 ms;
    offline bounces in Natural / Linear phase no longer pass the first milliseconds unfiltered.
  - **Press** – all styles re-fitted (error vs. reference 0.1–0.6 dB instead of 0.5–2.2 dB), Attack / Release / Ratio / Hold act as in the
    reference, Upward and the character modes (Tube / Diode / Bright: the detector hears the saturated signal) re-tuned.
  - **Ess** – new gain law (reduction proportional to Range, saturating), Threshold law, ballistics.
  - **Calm** – new detection / envelope / depth law (Depth has a stronger effect at high values).
  - **Bands** – Expand mode starts 15 dB earlier with a gentler slope (matches the reference).
  - **Ceiling** – attack / release defaults 274.9 / 400 ms; the fast stage holds its reduction (50 Hz distortion now matches the
    reference per style); all eight styles re-fitted.
- **Installer** – the welcome page lists every plug-in and no longer shows garbled dashes.

# Seb Audio 2.0

First public release: ten plug-ins in Audio Unit and VST3 format for macOS (universal: Apple Silicon + Intel).

- **Equal** – 24-band dynamic parametric EQ, Zero Latency / Natural Phase / Linear Phase, band solo, analyzer
- **Ess** – de-esser with vocal-aware detection, wide band / split band / spectral processing, Learn, statistics
- **Calm** – dynamic resonance suppressor with harmonic protect, Learn, Freeze, delta and auto gain
- **Bands** – multiband dynamics with up to 6 free bands, 5 modes per band, separate trigger range
- **Ceiling** – true-peak mastering limiter, 8 styles, up to 32× oversampling, dither, full loudness metering
- **Press** – compressor with 14 styles, character saturation, lookahead, 6-band side-chain EQ
- **Ride** – automatic vocal leveler with music side chain and automation write / read
- **Hours** – project time tracking: counts only real work (DAW in front + activity, or playback), tasks, rates, budget, CSV / report export, never loses time
- **Compare + CompareSend** – reference-track comparison with level match, track align, loops and tonal / width / punch analysis

102 factory presets (vocals, drums, guitar, bass, keys, mix bus, master), also available in your DAW's preset menu.

Installation: open the .pkg (see INSTALL.txt). Manual: SebAudio-Manual.pdf.
