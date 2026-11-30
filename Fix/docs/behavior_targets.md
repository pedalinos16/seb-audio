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
| C3 | mouth mode: audible mouth clicks reduced, consonant onsets untouched, never worse than the input in any click region | [S] [A] |
| C4 | controls: sensitivity, click widening, frequency skew, mode, output clicks only | [S] [R] |

## Fix Crackle
| K1 | dense synthetic crackle (≥ 200 events/s): SI-SDR improvement ≥ 10 dB; crackle-only output contains < 1 % of the clean energy | [S] [A] |
| K2 | controls: amount, quality (AR order / block size vs CPU), output crackle only | [S] [R] |

## Fix Clip
| L1 | auto threshold from the histogram; hard clipping at −1 / −3 / −6 / −10 dB re. peak: SDR on the clipped samples improves by ≥ 5 / 8 / 8 / 6 dB | [S] [A] |
| L2 | consistency: unclipped samples unchanged (bit-exact before output gain), restored samples at or beyond the clip level | [S] |
| L3 | output headroom / automatic gain so the result does not exceed 0 dBFS; quality = iterations; latency reported | [S] [R] |

## Fix Noise
| N1 | white / pink / fan-with-whine noise at 0–20 dB SNR: SI-SDR improvement ≥ 6 dB (0 dB SNR) … ≥ 3 dB (20 dB SNR) at default settings | [S] [A] |
| N2 | residual noise level ≈ the set reduction (±3 dB) in speech pauses | [S] [A] |
| N3 | musical noise: kurtosis ratio of the residual (output vs. input noise) ≤ 1.5 | [S] [A] |
| N4 | learn (profile averaging), adaptive (minimum statistics), decision-directed a-priori SNR with LSA gain, gain smoothing and floor, reduction / threshold / artifact control / frequency smoothing / drawable curve, tonal handling; latency = FFT size, reported exactly | [S] [R] |
