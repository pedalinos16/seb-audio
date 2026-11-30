# Fix Plosive — results against the behaviour targets

Measured in the Linux container (x86-64, Release). Reproduce: `ctest -R fixplosive`, then
`python3 tools/test_corpus/make_corrupted.py plosive && python3 tools/evaluate.py plosive` (table: results_plosive_corpus.md),
listening examples: `python3 tools/listening/make_listening.py plosive`.

| id | target | measured | status |
|---|---|---|---|
| P1 | recall ≥ 90 %, ≤ 1 false alarm / min (synthetic speech) | 39 / 39 pops (100 %), 0 false alarms in 60 s of clean synthetic speech | ✓ |
| P1r | recall ≥ 90 % on real speech | 47 / 48 inserted pops (97.9 %) on LibriSpeech | ✓ |
| P2 | pop LF ≥ 10 dB lower; outside pops < 0.1 dB | synthetic: 13.6 dB, outside −0.002 dB (difference 64 dB below the signal) | ✓ |
| P2r | real speech: median ≥ 10 dB; elsewhere < 0.25 dB | median 11.6 dB (gentle) / 14.7 dB (strong), min 7.1 dB; elsewhere ≤ 0.18 dB (the low-end-heavy speaker), ≤ 0.002 dB on the others | ✓ |
| P3 | controls; lookahead ≤ 20 ms reported | sensitivity, strength, frequency limit 50–500 Hz, gentle / strong, delta, bypass; latency 864 samples (18 ms) at 48 kHz, reported to the host; delta + output = delayed input exactly; bypass bit-exact | ✓ |
| — | CPU, stability | 0.2 % of one core (stereo, 48 kHz); silence / DC / full-scale noise stable | ✓ |
| — | auval / pluginval | macOS CI (FxPl added) | pending CI |

## What the measurements changed

- **Lookahead 10 → 18 ms**: the 20–80 Hz detection filters delay the detector by ~8–10 ms; with 10 ms the reduction
  arrived after the pop's first, loudest cycle (only ~4 dB removed).
- **Reduction = crossfade between the input and its 4th-order high-pass** instead of "input minus low band": a
  minimum-phase low band is not phase-complementary, which capped the reduction at ~4 dB.
- **Background in dB with a rise limit** (a pop used to raise its own reference within 40 ms).
- **Pop vs. voice**: the low end is compared with the voice band (150 Hz–3 kHz), and with the speaker's own typical
  low-end ratio, learned continuously; otherwise a deep or close-miked voice triggers on every syllable.
- The LibriSpeech recordings contain real pops of their own (19 detections in 36 s, all short low-frequency bursts
  15–25 dB above what precedes them); they are listed in the corpus table and excluded from the "elsewhere" metric.

## Known limits

- A voice whose own low end is as strong as a pop (speech_f2: about 5 dB below the voice band on average) cannot be
  separated perfectly: the detector occasionally also treats syllable onsets there (−0.18 dB elsewhere).
- Pops much weaker than the recording's own low end are not treated — they are not audible as pops either.
