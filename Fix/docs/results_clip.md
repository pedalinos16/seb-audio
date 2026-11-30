# Fix Clip — results against the behaviour targets

Measured in the Linux container (x86-64, Release). Reproduce: `ctest -R fixclip`, then
`python3 tools/test_corpus/make_corrupted.py clip && python3 tools/evaluate.py clip` (table: results_clip_corpus.md),
listening examples: `python3 tools/listening/make_listening.py clip`.

Constrained least-squares AR interpolation (classical LSAR declipping): all clipped samples of a frame are estimated
jointly (banded Cholesky in the compressed index), each must lie between its clipped value and +12 dB beyond (active
set), AR order 64 at 44.1 / 48 kHz, model and estimates refined over `quality` passes.

| id | target | measured | status |
|---|---|---|---|
| L1 | synthetic: SDR on the clipped samples +5 / 8 / 8 / 6 dB at −1 / −3 / −6 / −10 dB | music +20.5 / +21.4 / +14.6 / +5.8 dB; pulse-like voice +2.6 / +6.3 / +9.4 / +9.5 dB (see limits) | ✓ / limit documented |
| L1r | real speech / music, median ≥ 5 / 8 / 8 / 6 dB | median +20.5 / +12.1 / +9.6 / +7.8 dB (28 cases); worst −1.4 dB (deep male voice, 0.04 % of samples clipped) | ✓ |
| L2 | unclipped samples bit-exact; restored at or beyond the clip level | 0 changed, 0 below, in all 28 corpus cases and the unit test | ✓ |
| L3 | auto gain ≤ 0 dBFS; quality = iterations; latency reported | 6 dB into a 0 dBFS clip: output peak −0.30 dBFS (the gain is lowered one frame ahead); quality 1 → 5: +19.0 → +24.7 dB on music; latency 3072 samples (64 ms) at 48 kHz; clean input bit-exact; CPU 4.6 % of one core (stereo, 6 dB into the clip) | ✓ |
| — | auval / pluginval | macOS CI (FxCl added) | pending CI |

## What the measurements changed

- **Auto detection = flat tops**: "at the running peak" alone treated the normal peaks of clean music as clipped; digital
  clipping is exactly flat, so two equal samples at the peak are required (manual threshold: every sample above it).
- **Bounds per sample**: the lower bound is the sample's own clipped value (an auto margin had left restored samples a
  hair below it), the upper bound +12 dB — without it heavily clipped material overshot.
- **Auto gain one frame ahead**: reacting at the output let the first restored peak through (+0.26 dBFS).
- **AR order 32 → 64**: +3 to +7 dB on music.
- The synthetic test voice was replaced by one with glottal pulses: the square-wave source of the shared test voice
  had 28 % of its samples clipped at −6 dB, far from real speech.

## Known limits

- A least-squares interpolation underestimates very sharp peaks: a voice with sharp glottal pulses clipped only at the
  pulse tips gains little (−1.4 … +2.6 dB).
- More passes improve the median but can cost the worst case on pulse-like voices (−1.0 → −1.5 dB at −1 dB clipping).
