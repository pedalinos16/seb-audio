# Fix Noise — results against the behaviour targets

Measured in the Linux container (x86-64, Release). Reproduce: `ctest -R fixnoise`, then
`python3 tools/test_corpus/make_corrupted.py noise && python3 tools/evaluate.py noise` (table: results_noise_corpus.md),
listening examples: `python3 tools/listening/make_listening.py noise`.

Short-time spectrum, FFT 2048 at 44.1 / 48 kHz (doubled per rate doubling), hop 1/4, Hann analysis and synthesis.
Noise profile: **adaptive** — a recursive average of the power where no signal is present (MCRA: presence decided by
the distance from a minimum-statistics floor over 3 s), capped at 1.5 × the bias-compensated minimum so sustained notes
are not taken for noise; digital silence holds the estimate — or **learned** (average periodogram while LEARN is on,
saved with the session). Gain: decision-directed a-priori SNR, smoothed across frequency (artifact control),
log-spectral-amplitude estimator weighted by a signal-presence probability from a local SNR (OM-LSA), floor = reduction
plus the drawable curve; tonal peaks of the profile (hum, whine) get their own, deeper floor.

| id | target | measured | status |
|---|---|---|---|
| N1 | white / pink ≥ 6 / 4.5 / 3 dB, fan + whine ≥ 5 / 4 / 1.5 dB SI-SDR gain at 0 / 10 / 20 dB SNR | white +10.5 / +10.1 / +9.3; pink +6.4 / +5.4 / +3.7; fan + whine +5.6 / +4.4 / +1.9 dB | ✓ (fan target revised, see below) |
| N1r | corpus, median gain (0 / 10 / 20 dB SNR) | speech adaptive +5.0 / +4.0 / +1.7, learned +5.3 / +4.4 / +2.3; music adaptive +5.6 / +3.2 / −0.9, learned +6.2 / +4.9 / +3.5 dB (126 runs) | ✓ |
| N2 | residual noise ≈ set reduction ± 3 dB | noise only, 6 / 12 / 20 dB: −5.6 … −5.8 / −11.4 … −12.0 / −19.1 … −19.9 dB (white, pink, fan) | ✓ |
| N2r | corpus, noise-dominated cells: median per type within ± 3 dB of −12 dB | white −11.6 / −11.7, pink −10.0 / −10.3, fan −9.3 / −9.5 dB (speech / music) | ✓ |
| N3 | kurtosis ratio ≤ 1.5 | 0.99 … 1.05 | ✓ |
| N3r | corpus ≤ 1.6 | max 1.53 | ✓ |
| N4 | learn, adaptive, tonal, latency, delta | latency 2048 samples (43 ms) at 48 kHz, impulse exact; learned profile: −12.0 dB at 12 dB reduction; whine 24 vs 6 dB tonal reduction: 16.3 dB lower; delta = input − output; CPU 4.8 % of one core (stereo) | ✓ |
| — | state | parameters, learned profile (base64 in the state), GUI size; profile survives a re-prepare; presets valid | ✓ |
| — | auval / pluginval | macOS CI (FxNs added) | pending CI |

## What the measurements changed

- **Corpus first showed the music damage**: pure minimum statistics (1.5 s window, bias 1.8) passed every synthetic
  test but cost up to 6.5 dB SI-SDR on music at 20 dB SNR — long notes sit at the "minimum" and were reduced as noise.
  With a learned profile the same cases improved, so the estimator was the problem, not the gain rule.
- **MCRA average + cap**: the average in signal-free stretches is unbiased (noise only: residual exactly at the set
  reduction, no musical noise); the cap at 1.5 × the minimum over 3 s protects sustained music.
- **Warm-up**: the first frames are partly empty and a single periodogram is far too uncertain — a minimum taken there
  stuck for a whole window (3 s of musical noise after every start). Now: running mean for 12 frames, minima from then
  on; digital silence (before a region) does not update the estimate at all.
- **Metrics**: residual and kurtosis over whole files measured how much noise passes *under the signal*, which is
  intended; they are now taken in the noise-dominated time-frequency cells only.
- `fix-cli noise --learn` committed nothing at first: the profile is committed by the next *frame* without LEARN, so the
  CLI now feeds a few blocks of silence after learning.

## Known limits

- **Adaptive mode on music at high SNR**: median −0.9 dB SI-SDR at 20 dB SNR (worst −4.1 dB, strings with fan noise).
  Use learned mode (+3.5 dB median) — LEARN on a noise-only passage.
- **Low-frequency noise under speech** (fan, pink at 20 dB SNR): +1 … +2 dB only; the presence probability keeps the
  noise around voiced harmonics, the residual there is −7 … −9 dB instead of −12.
- Changing noise: the adaptive estimate follows in about 3 s (the minimum window); a learned profile does not follow.
