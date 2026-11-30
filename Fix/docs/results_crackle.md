# Fix Crackle — results against the behaviour targets

Measured in the Linux container (x86-64, Release). Reproduce: `ctest -R fixcrackle`, then
`python3 tools/test_corpus/make_corrupted.py crackle && python3 tools/evaluate.py crackle` (table: results_crackle_corpus.md),
listening examples: `python3 tools/listening/make_listening.py crackle`.

A cascade of up to three passes of the Fix Click engine tuned for crackle (events ≤ 0.3 ms, no widening).

| id | target | measured | status |
|---|---|---|---|
| K1 | synthetic dense crackle (300 / s): SI-SDR ≥ +10 dB; crackle-only output < 1 % clean | +10.7 dB (peaks −40…−20 dBFS), +13.7 dB (−32…−12 dBFS); 0.000 % removed away from the events; clean music / speech bit-exact | ✓ |
| K1r | real speech / music, no recording worse; audible crackle on High median ≥ +8 dB; Medium median ≥ +5 dB; < 1 % removed away from the events | worst +0.1 dB; High median +8.6 dB (orchestra up to +15.2); Medium median +6.7 dB; max 0.15 %; unprocessed recordings ≥ 36 dB below | ✓ |
| K2 | amount, quality, output crackle only | quality = passes: low / medium / high +5.4 / +14.4 / +20.3 dB on the synthetic test; latency 4860 samples (101 ms) at every quality; delta + output = delayed input; bypass bit-exact; CPU 13 % of one core (stereo, High) | ✓ |
| — | auval / pluginval | macOS CI (FxCr added) | pending CI |

## What the measurements changed (also in Fix Click, which shares the engine)

- **Second and third pass**: one pass found about half the events (crackle masks crackle); two passes gave +11 / +16 dB.
- **Periodic protection**: the prediction error of brass peaks once per period; a candidate with similar peaks one
  period before and after (2–12.5 ms) is left alone.
- **Straight-line fallback only in near-silence** (surroundings < −60 dBFS): in music a straight line did more harm than
  the click — the trumpet recording got 3–4 dB worse with crackle removal before, +0.6 dB better now.
- The "removed beyond the crackle" metric was replaced: it counted crackle that was *not* removed as signal damage.
  Now: what was removed away from the crackle events (± 4 samples), which can only be signal.

## Known limits

- Quiet crackle on loud, bright material (−40 dBFS peaks on a trumpet) is mostly left in place: there it cannot be
  separated from the music's own fine structure (+0.8 dB).
