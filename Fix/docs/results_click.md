# Fix Click — results against the behaviour targets

Measured in the Linux container (x86-64, Release). Reproduce: `ctest -R fixclick`, then
`python3 tools/test_corpus/make_corrupted.py click && python3 tools/evaluate.py click` (table: results_click_corpus.md),
listening examples: `python3 tools/listening/make_listening.py click`.

Based on the parked declick work: AR detection with forward and backward prediction error, LSAR interpolation with a
banded Cholesky solve, mouth mode on the band above 1.5 kHz.

| id | target | measured | status |
|---|---|---|---|
| C1 | synthetic music, clicks 1–40 samples: recall ≥ 95 %, ≥ 20 dB error reduction | 60 / 60, 32.1 dB | ✓ |
| C1r | real music: ≥ 90 % found, median per-click reduction ≥ 20 dB, ≤ 5 % worse | 224 / 240 (93.3 %, after the periodic protection added with Fix Crackle), median 20.8 dB, 6 click regions worse (2.5 %) | ✓ |
| C2 | no repairs on clean music / speech; drums ≤ 2 / s, change ≥ 40 dB below | clean: 0 repairs, bit-exact; drums: 2 repairs in 8 s, 75 dB below | ✓ |
| C2r | unprocessed recordings ≤ 0.75 repairs / s, change ≥ 35 dB below | 0–0.5 / s, 37–44 dB below (or bit-exact) | ✓ |
| C3 | mouth mode, synthetic: audible clicks ≥ 90 % repaired, ≥ 10 dB, none worse | 21 / 22, 12.6 dB, 0 worse | ✓ |
| C3r | real speech: clicks in pauses ≥ 90 % (≥ 10 dB); standing out during speech ≥ 50 %; none worse | pauses 28 / 29 (97 %), 15.5 dB; during speech 16 / 27 (59 %); 0 worse; masked clicks left alone | ✓ |
| C4 | sensitivity, widening, skew, mode, output clicks only | all present; negative skew finds 24 / 30 low, wide clicks instead of 12 with clean music still untouched; listen mode outputs only what is removed; latency 1620 samples (34 ms) at 48 kHz, reported | ✓ |
| — | auval / pluginval | macOS CI (FxCk added) | pending CI |

## What the measurements changed

- **Plausibility guard on the interpolation**: on band-limited real recordings the AR model can be ill-conditioned
  and an interpolation blew up (output 3.3 instead of ±0.5); an interpolation louder than 1.5 × its surroundings now
  falls back to a straight line, and the interpolation models get a −30 dB white-noise floor (detection does not).
- **A hit goes on, a click is over**: the high band right after the gap is compared with the gap (drum hits were
  "repaired": 14 repairs on 8 s of drums, now 2).
- **Backward widening limited** (16 samples): it used up the length budget and left click tails standing.
- **Mouth mode**: onset checks on the high band (the voice goes on underneath), a tighter residual limit for clicks far
  above their surroundings, and a high-band interpolation for clicks in pauses (≥ 20 dB above the surroundings).
- **Frequency skew**: a low-passed detection signal does not work (smooth signals are always predictable); negative
  skew now lowers the threshold by up to 35 % and allows longer, wider clicks.
- Tests made deterministic (each test seeds its own random generator); the error-reduction metric is taken over the
  repaired clicks, misses are counted by the recall.

## Known limits

- A click on top of a sharp transient of the music itself cannot be told apart from it; the interpolation then also
  replaces part of the transient (2.5 % of the corpus clicks got slightly worse, mostly on a string orchestra).
- Mouth clicks during loud speech that do not stand clearly out of the voice's high band are left alone on purpose;
  41 % of the clearly audible ones during speech are not caught.
- A hard cut to digital silence is treated as a click.
