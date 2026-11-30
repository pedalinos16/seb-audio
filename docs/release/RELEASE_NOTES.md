# Seb Audio 2.1 (in preparation)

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

# Seb Audio 2.0

First public release: ten plug-ins in Audio Unit and VST3 format for macOS (universal: Apple Silicon + Intel).

- **PEQ** – 24-band dynamic parametric EQ, Zero Latency / Natural Phase / Linear Phase, band solo, analyzer
- **Ess** – de-esser with vocal-aware detection, wide band / split band / spectral processing, Learn, statistics
- **Calm** – dynamic resonance suppressor with harmonic protect, Learn, Freeze, delta and auto gain
- **Bands** – multiband dynamics with up to 6 free bands, 5 modes per band, separate trigger range
- **Ceiling** – true-peak mastering limiter, 8 styles, up to 32× oversampling, dither, full loudness metering
- **Press** – compressor with 14 styles, character saturation, lookahead, 6-band side-chain EQ
- **Rider** – automatic vocal leveler with music side chain and automation write / read
- **Hours** – project time tracking: counts only real work (DAW in front + activity, or playback), tasks, rates, budget, CSV / report export, never loses time
- **Compare + CompareSend** – reference-track comparison with level match, track align, loops and tonal / width / punch analysis

102 factory presets (vocals, drums, guitar, bass, keys, mix bus, master), also available in your DAW's preset menu.

Installation: open the .pkg (see INSTALL.txt). Manual: SebAudio-Manual.pdf.
