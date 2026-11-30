# Fix Breath — results against the behaviour targets

Measured in the Linux container (x86-64, Release). Reproduce: `ctest -R fixbreath`, then
`python3 tools/test_corpus/make_corrupted.py breath && python3 tools/evaluate.py breath` (table: results_breath_corpus.md),
listening examples: `python3 tools/listening/make_listening.py breath`.

| id | target | measured | status |
|---|---|---|---|
| B1 | breaths within ±2 dB of the gain / target setting (synthetic) | gain −15 dB: 21 / 21 (worst 0.0 dB); target −45 dBFS: 14 / 14 (worst 1.8 dB) | ✓ |
| B1r | real speech, ≥ 90 % within ±2 dB | 42 / 42 (100 %), gain and target mode | ✓ |
| B2 | voiced segments and sibilants change < 0.5 dB | synthetic: 0.00 dB; LibriSpeech (whole files, voiced / sibilant frames): ≤ 0.027 dB / 0.000 dB | ✓ |
| B3 | gain −3…−40 dB, target (dBFS), fades 5–100 ms, sensitivity; lookahead reported | all present; latency 200 ms (9600 samples at 48 kHz) reported; gain ramps follow the fade (longest 25.8 ms at 30 ms); delta + output = delayed input exactly; bypass bit-exact | ✓ |
| — | CPU, stability | 1.7 % of one core (stereo, 48 kHz); silence / DC / full-scale noise stable | ✓ |
| — | auval / pluginval | macOS CI (FxBr added) | pending CI |

Reuses the voicing / sibilance detector of Ess (`ess::SibilanceDetector`: autocorrelation periodicity and the energy
ratio above 4 kHz vs. below 3 kHz).

## What the measurements changed

- **Voice reference as a power average** of voiced frames (a dB average sat 10 dB too low, so loud breaths looked
  too close to the voice and were missed).
- **Breath level as a power mean** for target mode (a dB mean read 3–4 dB low).
- **Confirmation needs ≥ 90 ms with ≥ 60 % breath-like frames**: a consonant cluster between two vowels in
  LibriSpeech was lowered by 15 dB with 70 ms / no share requirement.
- An honest B2 metric on all voiced and sibilant frames of the whole file (an earlier version excluded the regions
  the detector itself had flagged, which hid exactly that mistake).

## Known limits

- Pitchless consonants that last long and are quiet (a sustained “h”, a whispered passage) can be taken for breaths;
  lower the sensitivity for whispered material.
- 200 ms latency (reported to the host; for live use the plug-in is not meant).
