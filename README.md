# Seb Audio

Free, open-source audio plug-ins for mixing, mastering, vocal production and repair: twelve tools plus the repair suite **Fix** (seven modules, each as its own plug-in and all together in one) – Audio Unit and VST3 for macOS (Apple Silicon + Intel) and VST3 for Windows (x64).

| | | | |
|---|---|---|---|
| <img src="docs/v2/peq.png" width="200"><br>Equal | <img src="docs/v2/ess.png" width="200"><br>Ess | <img src="docs/v2/calm.png" width="200"><br>Calm | <img src="docs/v2/bands.png" width="200"><br>Bands |
| <img src="docs/v2/ceiling.png" width="200"><br>Ceiling | <img src="docs/v2/press.png" width="200"><br>Press | <img src="docs/v2/rider.png" width="200"><br>Ride | <img src="docs/v2/compare.png" width="200"><br>Compare |
| <img src="docs/v2/reveal.png" width="200"><br>Reveal | <img src="docs/v2/align.png" width="200"><br>Align | <img src="docs/v2/hours.png" width="200"><br>Hours | <img src="docs/v2/fixsuite.png" width="200"><br>Fix |

| Plug-in | What it does |
|---|---|
| **Equal** | 24-band dynamic parametric EQ – Zero Latency, Natural Phase and Linear Phase, band solo, analyzer, Mixing Assist |
| **Ess** | De-esser that recognises sibilants by their character – wide band, split band or spectral |
| **Calm** | Dynamic resonance suppressor with harmonic protect, Learn and Freeze |
| **Bands** | Multiband dynamics – up to six free bands, compress / limit / expand / gate / upward |
| **Ceiling** | True-peak mastering limiter with 8 styles, up to 32× oversampling and loudness metering |
| **Press** | Compressor with 14 styles, character saturation, lookahead and side-chain EQ |
| **Ride** | Automatic vocal leveler with music side chain and automation write / read |
| **Compare** + **CompareSend** | Reference-track comparison with level match, alignment, loops and tonal analysis |
| **Reveal** | Masking analyzer and unmasking processor – shows with an auditory model which track covers which and lowers the masker only where and while it masks |
| **Align** | Vocal alignment – doubles, backing vocals and ADR aligned to a guide in time, pitch and level (ARA 2: Audio Unit on macOS, VST3 on Windows) |
| **Hours** | Project time tracking – counts real work only, tasks, hourly rate, budget, CSV / report export, zero CPU |
| **Fix** | The repair suite – all seven Fix modules as stations of one chain (on / off, reorderable, own pages); latency of active stations only |
| **Fix Hum** | Hum removal (repair suite “Fix”) – detects and tracks 50 / 60 Hz hum, up to 40 harmonics, zero latency or linear phase, protect music |
| **Fix Plosive** | Pop removal – finds plosive pops and lowers only their low end, with lookahead |
| **Fix Breath** | Breath control – lowers breaths by a fixed amount or to a target level, voice untouched |
| **Fix Click** | Click removal – digital, edit and vinyl clicks by interpolation, mouth clicks in vocals |
| **Fix Crackle** | Crackle removal – dense vinyl, shellac and interface crackle, in up to three passes |
| **Fix Clip** | Declipping – rebuilds clipped peaks, unclipped samples untouched, automatic headroom |
| **Fix Noise** | Noise reduction – adaptive or learned profile, separate tonal reduction, drawable reduction curve |

171 factory presets are included – vocals, drums, guitar, bass, keys, mix bus and mastering, plus repair presets for dialogue, podcast, voice-over, vinyl and music.
Every plug-in has hover help texts (switch them off with **?** in the header) and the same knob operation; Equal, Calm, Press, Ceiling and Bands have a rule-based **Mixing Assist**.
Screenshots of every plug-in: [`docs/v2`](docs/v2). Manual: [`docs/release/SebAudio-Manual.pdf`](docs/release/SebAudio-Manual.pdf).

## Download
Get the latest version from **[Releases](../../releases)**:
- **macOS** (11 or later, Apple Silicon + Intel): open the `.pkg` in `SebAudio-<version>-macOS.zip` and choose formats and
  plug-ins on the “Installation Type” page. The package is not notarized: right-click the `.pkg` → *Open* the first time.
- **Windows** (10 version 1809 or later / 11, x64): run `SebAudio-<version>-Windows-Setup.exe` from
  `SebAudio-<version>-Windows.zip` and choose the plug-ins. The installer is not code-signed yet: on the SmartScreen
  warning click *More info* → *Run anyway*.

## Build from source (macOS)
Requirements: Xcode Command Line Tools, CMake ≥ 3.22. JUCE 8 is fetched automatically.

```bash
./build.sh                          # build, test, install the Audio Units to ~/Library and validate with auval
tools/release/package_macos.sh      # universal AU + VST3, installer .pkg and zip in dist/
```
## Build from source (Windows)
Requirements: Visual Studio 2022 (Desktop development with C++), CMake ≥ 3.22; Git Bash and Inno Setup 6 for the installer.

```bash
cmake -S . -B build -DPEQ_BUILD_VST3=ON && cmake --build build --config Release   # VST3s, tests: (cd build && ctest -C Release)
tools/release/package_windows.sh    # VST3 installer (Inno Setup) and zip in dist/
```

Linux (development / tests): `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build && (cd build && ctest)`

## License
Seb Audio is free software: you can redistribute it and/or modify it under the terms of the **GNU Affero General Public
License v3** (see [LICENSE](LICENSE)). It uses JUCE (AGPLv3 / JUCE licence) and the VST3 SDK (GPLv3 / Steinberg licence) –
see [`docs/release/THIRD_PARTY_NOTICES.txt`](docs/release/THIRD_PARTY_NOTICES.txt).
VST is a registered trademark of Steinberg Media Technologies GmbH. Audio Units is a trademark of Apple Inc.

---
Made by Sebastian Pedalino · built with Claude by Anthropic
