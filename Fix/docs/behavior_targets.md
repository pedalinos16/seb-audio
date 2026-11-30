# Fix — behaviour targets

Legend: **[R]** from the reference research, **[S]** from the specification, **[A]** assumption (my choice, to be calibrated).
All levels re. the clean original; "SI-SDR" = scale-invariant signal-to-distortion ratio of the output vs. the clean signal.
Common to every module [S]: exact latency reporting, 64-bit processing, no allocation / locks in processBlock, click-free
parameter changes, full state recall, "output removed only" (delta) and bypass, display of what is removed, tuning constants in
one documented tuning header per module, stability with silence / DC / full-scale noise / sample-rate changes.

## Fix Hum
| id | target | source |
|---|---|---|
| H1 | auto-detects 50 vs 60 Hz and tracks drift of ±1 % (slow, time constant ≈ 1 s) | [S] |
| H2 | hum residual (fundamental + harmonics) reduced by ≥ 30 dB at the default settings, with ±0.3 Hz slow drift | [S] |
| H3 | at 10 dB hum-to-signal ratio the output SI-SDR is no more than 2 dB below the bound of the notch bank itself (the same notches applied statically to the clean signal); with "protect music" on it lies above that bound. Revised from "≥ 15 dB": measurement showed every notch removes the signal inside its bandwidth, which limits SI-SDR to ≈ 13–22 dB with 16 notches at Q 25 — no notch filter can reach 25 dB | [A], revised after measurement |
| H4 | spectrum away from the hum lines (outside ±2 notch bandwidths) changes < 0.5 dB | [S] |
| H5 | up to 40 harmonics; per-group reduction (fundamental / harmonics), Q, slope in dB/octave of harmonic number | [S] [R] |
| H6 | minimum-phase IIR notch bank (modulation-stable state-variable filters), zero latency; linear-phase FIR option with exact latency | [S] [R] |
| H7 | "protect music": harmonics without a stationary narrow peak are not notched (a sustained sung note with vibrato on a harmonic changes < 1 dB). Inherent limit: a perfectly steady tone at exactly k·f0 cannot be told from hum. Option, off by default; when on, H2 relaxes to ≥ 25 dB and H4 to < 1 dB on dense music (lines briefly covered by notes are notched less) | [S] |
| H8 | output hum only (delta) deviates from the true hum by no more than 1.3 × the signal the notch bank itself removes (static notches on the clean signal; ≈ 3 % with 16 notches at Q 25 on dense music). Revised from "< 1 %" for the same reason as H3 | [A], revised after measurement |
| H9 | CPU at 48 kHz, 40 harmonics, IIR: < 3 % of one core (container) | [A] |
| H2r | real corpus (`tools/test_corpus`: 3 LibriSpeech utterances, 4 music recordings; 50 / 60 Hz hum with drift, `tools/evaluate.py`): correct 50/60 detection everywhere; default settings with hum 10 dB below the signal: hum reduction median ≥ 30 dB, every case ≥ 20 dB; hum 25 dB below the signal with 24 lines (masked by the signal) ≥ 10 dB; protect music ≥ 10 dB (hum 10 dB below); linear phase ≥ 25 dB (hum 10 dB below) | [A], set after the first corpus measurement |
| H3r | real corpus: output SI-SDR ≥ notch-bank bound − 2 dB in every case and mode | [A] |
| H4r | real corpus: spectrum away from the lines changes < 0.5 dB (default), < 1 dB (protect music; linear phase, whose notches are ≥ 6 Hz wide) | [A] |

## Fix Plosive
| P1 | detects synthetic LF bursts (10–80 ms, below ~200 Hz, ≥ 10 dB above the LF background) with recall ≥ 90 %, false positives ≤ 1 per minute of speech | [S] [A] |
| P2 | LF energy inside bursts reduced by ≥ 10 dB at default strength; outside bursts < 0.1 dB change | [S] [A] |
| P3 | controls: sensitivity, frequency limit (50–500 Hz), strength, mode gentle / strong; lookahead ≤ 20 ms reported | [S] [R] |
| P1r | real speech (LibriSpeech, pops inserted 10–25 dB above the recording's own 20–80 Hz level, `tools/evaluate.py plosive`): recall over all pops ≥ 90 % | [A], set after measurement |
| P2r | real speech: median pop LF (< 100 Hz) reduction ≥ 10 dB at the default settings; level away from all pops (inserted and the recordings' own) changes < 0.25 dB — on a voice with strong low end of its own the detector occasionally also fires on syllable onsets (0.1 dB on 0.1 is not reachable there) | [A], set after measurement |

## Fix Breath
| B1 | breaths (labelled by energy / spectral flatness / voicing heuristic) attenuated to within ±2 dB of the gain or target setting | [S] [A] |
| B2 | voiced segments and sibilants change < 0.5 dB | [S] |
| B3 | gain mode (−3 … −40 dB) and target mode (dBFS), fades 5–100 ms, sensitivity; lookahead reported | [S] [R] |
| B1r / B2r | real speech (LibriSpeech phrases with breaths 12–25 dB below the active speech level inserted between them): ≥ 90 % of breaths within ±2 dB of the setting (gain −15 dB and target −50 dBFS); voiced frames and sibilant frames of the whole files change < 0.5 dB | [A], set after measurement |

## Fix Click
| C1 | clicks 1–40 samples, −20…−3 dBFS in music: recall ≥ 95 %, ≥ 20 dB error reduction in the click regions | [S] [A] |
| C2 | no repairs on clean speech / music; ≤ 2 per second on dense drums, drum change ≥ 40 dB below the signal | [S] [A] |
| C3 | mouth mode: audible mouth clicks (high band ≥ 6 dB above the voice's around them) ≥ 90 % repaired and ≥ 10 dB lower; clicks masked by the voice left alone; consonant onsets untouched; never worse than the input in any click region | [S] [A], made measurable after the first run |
| C4 | controls: sensitivity, click widening, frequency skew, mode, output clicks only | [S] [R] |
| C1r | real music (4 recordings, clicks 1–40 samples, −20…−3 dBFS): ≥ 90 % of all clicks found (clicks on drum hits are left alone by design), median per-click error reduction ≥ 20 dB (median over the files), ≤ 5 % of all click regions worse than the input (a click on a sharp transient of the music itself cannot be told apart) | [A], set after measurement |
| C2r | unprocessed real recordings: ≤ 0.75 repairs / s, change ≥ 35 dB below the signal (the close-miked LibriSpeech reader has a few mouth noises of their own: 0.5 / s there) | [A] |
| C3r | real speech (LibriSpeech + mouth clicks): clicks in pauses ≥ 90 % repaired with a median ≥ 10 dB; clicks standing ≥ 10 dB above the voice's high band during speech ≥ 50 %; masked clicks left alone; none worse | [A], set after measurement |

## Fix Crackle
| K1 | dense synthetic crackle (≥ 200 events/s): SI-SDR improvement ≥ 10 dB; crackle-only output contains < 1 % of the clean energy | [S] [A] |
| K2 | controls: amount, quality (number of passes vs CPU), output crackle only; constant latency across qualities | [S] [R], quality realised as passes |
| K1r | real speech / music (7 recordings × crackle at two levels): no recording worse at any quality; clearly audible crackle (−32…−12 dBFS peaks) at High: SI-SDR median ≥ +8 dB; Medium, all cases: median ≥ +5 dB; removed away from the crackle events < 1 % of the clean energy; unprocessed recordings change ≥ 35 dB below the signal | [A], set after measurement |

## Fix Clip
| L1 | auto threshold from the histogram; hard clipping at −1 / −3 / −6 / −10 dB re. peak: SDR on the clipped samples improves by ≥ 5 / 8 / 8 / 6 dB | [S] [A] |
| L2 | consistency: unclipped samples unchanged (bit-exact before output gain), restored samples at or beyond the clip level | [S] |
| L3 | output headroom / automatic gain so the result does not exceed 0 dBFS; quality = iterations; latency reported | [S] [R] |
| L1r | real speech / music (7 recordings, hard clipping 1 / 3 / 6 / 10 dB below the peak): SDR on the clipped samples improves by a median of ≥ 5 / 8 / 8 / 6 dB; consistency (L2) in every case. Known limit: a voice with sharp glottal pulses clipped only at its pulse tips gains little (worst case −1.4 dB on 0.04 % of the samples) | [A], measured |

## Fix Noise
| N1 | white / pink noise at 0 / 10 / 20 dB SNR: SI-SDR improvement ≥ 6 / 4.5 / 3 dB at default settings; fan-with-whine ≥ 5 / 4 / 1.5 dB (revised from 6 / 4.5 / 3 after the corpus: the cap on the adaptive estimate that keeps sustained music from being taken for noise costs low-frequency reduction at high SNR — learned mode is meant for that case) | [S] [A] |
| N2 | residual noise level ≈ the set reduction (±3 dB) where there is only noise | [S] [A] |
| N3 | musical noise: kurtosis ratio of the residual (output vs. input noise) ≤ 1.5 | [S] [A] |
| N4 | learn (profile averaging), adaptive (MCRA average capped by minimum statistics), decision-directed a-priori SNR with LSA gain and signal-presence probability, floor, reduction / threshold / artifact control / frequency smoothing / drawable curve, tonal handling; latency = FFT size, reported exactly | [S] [R] |
| N1r | real speech / music (7 recordings × white / pink / fan noise × 0 / 10 / 20 dB SNR), median SI-SDR gain: speech adaptive ≥ 4.5 / 3.5 / 1.2 dB, speech learned ≥ 4.5 / 3.5 / 1.8 dB, music adaptive ≥ 4 / 2 / −2 dB, music learned ≥ 5 / 3.5 / 2.5 dB. Real speech has far fewer gaps than the synthetic voice, and on music at 20 dB SNR the adaptive estimate costs more than it removes — learned mode is the recommendation there | [A], set after measurement |
| N2r | residual noise in the noise-dominated time-frequency cells (clean < noise − 10 dB): median per noise type and material within ±3 dB of the set reduction | [A], set after measurement |
| N3r | kurtosis ratio in the same cells ≤ 1.6 in every case | [A], set after measurement |

## Fix (suite)
| S1 | one plug-in with all seven modules as stations of a chain: on / off, reorderable, a page per station (the module's own editor); the single plug-ins remain | [R] |
| S2 | latency = sum of the active stations only, updated when a station is switched or changes its own latency | [S] [R] |
| S3 | a chain with one active station is sample-identical to the single plug-in; bypass = input delayed by the reported latency; state holds order, stations and every module's settings | [S] |
