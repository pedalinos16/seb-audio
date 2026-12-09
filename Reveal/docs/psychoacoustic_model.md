# Reveal — psychoacoustic model ("maskcore")

This document lists every equation, constant and simplification of Reveal's auditory model, with its sources.
All constants live in one file, `Reveal/Source/maskcore/MaskTuning.h` (tables of the standards in `Auditory.cpp`).
Validation against published data: `tools/validate_model.py`, report and plots in `Reveal/docs/validation/`.
No machine learning is used anywhere; everything below is a classical, published model.

## 1. Overview

Per audio channel and analysis frame (hop 2.5 ms):

1. Level calibration (dB SPL) and multi-resolution short-time spectrum with frequency reassignment.
2. Outer/middle-ear transfer (free field, ANSI S3.4-2007).
3. Excitation pattern on the ERB-number scale (0.75 … 41.75 Cam in 0.5-Cam steps = 83 channels, 19.6 Hz – 20.6 kHz)
   with level-dependent roex(p) filters.
4. Tonality per channel (unpredictability of the spectrum).
5. Temporal masking from the masker's excitation history (forward masking, ~200 ms) and its future (backward
   masking, ~20 ms, analysis lookahead).
6. Masked threshold = noise-equivalent masker excitation × K (tonality dependent) + temporal masking + absolute
   threshold.
7. Specific loudness of the target alone and its partial specific loudness in the presence of the maskers
   (Moore, Glasberg & Baer 1997), time integration (Glasberg & Moore 2002), metrics.

Steps 1–4 run in every instance (the "Track" role broadcasts their result: excitation + tonality per channel);
steps 5–7 run wherever a target is evaluated against maskers.

## 2. Level calibration

A full-scale sine (peak 1.0, mean square 0.5) corresponds to `fullScaleSineDbSpl` (default 90 dB SPL, range
70–110, shown in the GUI). A component with mean-square value P (in full-scale units) therefore has the intensity

  I = P · 10^((X + 3.01)/10)   (re 20 µPa², i.e. 0 dB SPL = 1).

Masking and loudness are strongly level dependent, so this setting matters: it should match the playback level.

### 2a. Listening level, listening profiles, calibration assistant and the Level model

Because few users can measure their playback level, the calibration X has four modes (group-wide setting):

- **Auto: Quiet / Normal / Loud** — the mix is assumed to be listened to at 70 / 80 / 90 phon. The mix is the sum of
  the excitation patterns of all aligned tracks of the group (Analyzer; otherwise main input + side chain). Its
  loudness level is smoothed (exponential average, about 3 s) and X follows the error slowly:
  X ← X + clamp(0.02 · (target − phon), ±0.2 dB) every 10 ms, X limited to 40–130 dB SPL (silence < 1 sone is
  ignored). Mixes at −20, −10 and 0 dBFS end at X = 101.5, 92.2 and 82.7 dB SPL; the target's loudness loss stays
  65.4 / 65.3 / 65.2 % (unit test "Auto level"), i.e. the result no longer depends on the fader position of the
  master. This is a convention (mixes are commonly monitored around 80–85 phon), not a measurement.
- **Manual** — X as set (the classical calibration).
- **Profiles: Monitors / Headphones** — each with its own X (manual) and its own automatic level. Monitors: free-field
  frontal outer-ear transfer (section 4), stereo analysis Auto = Mono (both ears hear both loudspeakers).
  Headphones: diffuse-field outer-ear transfer (ANSI S3.4-2007 Table 1, diffuse field; headphones are usually
  equalised close to the diffuse field), stereo analysis Auto = Left / Right (each ear hears one channel; binaural
  release from masking, section 10).
- **Calibration assistant** — Reveal replaces its output with pink noise (Paul Kellet filter, gain measured once in
  prepare) at −20 dBFS RMS re a full-scale sine, both channels. The user measures the level at the listening position
  with an SPL meter or a phone app (C or Z weighting, slow) and types it in: X = L_measured + 20 dB (accepted range
  50–90 dB SPL, i.e. X = 70–110). This sets the active profile's X and switches to Manual. A phone app is typically
  accurate to ±2–3 dB, which changes the loss by only a few per cent at mixing levels. (A measurement-microphone
  path was tried and removed: its sensitivity depends on the preamp gain and needs an acoustic calibrator.)

**Level model** (Model: Level, calibration-free): the same front end (spectrum, ERB channels, tonality) but
level-independent filter slopes (p_l = p_u at 51 dB/ERB), no absolute threshold and no temporal masking. Per channel
the target's audible fraction is 1 / (1 + E_M / (E_T · offset)) with E_M the masker excitation spread by the filters
and offset = 10^(K/10) (K of section 7.1 incl. tonality); band weights E_T^0.2 (a compressive "loudness-like"
weighting) give the loss in % and the loss per channel in dB (10 log10 of the audible fraction). Scaling all signals
by any gain leaves it unchanged (54.0 / 54.1 / 53.9 % for the test mix at −30 / −15 / 0 dB; the psychoacoustic
model gives 20.8 vs 64.3 % for −30 vs 0 dB). It answers "how much does the masker cover the target spectrally" and
ignores level effects (upward spread of masking, threshold in quiet), which is why the psychoacoustic model remains
the default. Read-outs in sone / phon are hidden in this mode.

## 3. Spectrum: multi-resolution FFT with frequency reassignment

Glasberg & Moore (2002) compute six spectra with Hann windows of 64, 32, 16, 8, 4 and 2 ms and use them in the
bands < 80, 80–500, 500–1250, 1250–2540, 2540–4050 and > 4050 Hz. maskcore does the same (window length rounded to
an even number of samples, zero-padded to the next power of two). All windows are centred on the frame time.

- **Power scaling:** P_k = 2 |X_k|² / (N Σ w_n²), so that Σ P_k equals the mean square for tones and noise alike.
- **Frequency reassignment** (Auger & Flandrin 1995): with the window derivative w'_n,
  f̂_k = f_k − (fs/2π) · Im(X_k^{w'} · conj(X_k^{w})) / |X_k^{w}|² (clamped to ±2 window bins). Both transforms come
  from one complex FFT of (x·w) + j (x·w'). Each bin becomes a component at its reassigned frequency, so a steady tone
  becomes (almost) a line component, as in the spectral input of ANSI S3.4-2007. Bins are assigned to a resolution
  band by their reassigned frequency (analysed with a 3-bin margin), so a tone near a band edge is not split.
- **Update rate:** windows are updated at least every L/4 (75 % overlap): the 64-ms window every 6 hops, the 32-ms
  window every 3 hops, all others every hop. (Simplification for CPU; the long windows smear time far more than this.)
- Components below 10⁻⁴ (−40 dB at the cochlea) are dropped.

Accuracy: steady tones analysed this way give the same loudness as the exact spectral input within 1 %
(unit test "streaming loudness of steady tones").

## 4. Outer and middle ear

Free-field (frontal) outer-ear transfer and middle-ear transfer of ANSI S3.4-2007 (Table 1 of the standard; the
same functions as ISO 532-2), interpolated linearly over log frequency; below 20 Hz / above 20 kHz the end values are
held. Applied per component: I_cochlea = I · 10^((T_outer(f̂) + T_middle(f̂))/10).

Listening profile Headphones uses the diffuse-field outer-ear transfer of the same table instead (section 2a). Real
headphones deviate from the diffuse field by several dB at high frequencies; individual headphone curves are not
modelled.

## 5. Excitation pattern (roex filters)

Glasberg & Moore (1990), as standardised in ANSI S3.4-2007 / ISO 532-2:

- ERB(f) = 24.7 (4.37 f/1000 + 1) Hz; ERB-number (Cam) = 21.4 log10(4.37 f/1000 + 1).
- Filter with centre fc, weight of a component at f: W(g) = (1 + p|g|) e^(−p|g|), g = (f − fc)/fc.
- Upper side (f > fc): p_u = 4 fc / ERB(fc). Components with g > 2 are ignored (ANSI).
- Lower side (f < fc), level dependent: p_l = p_u − 0.35 (p_u / p_u(1 kHz)) (X − 51), floored at 0.1,
  X = level of the input in one ERB around the component (dB). Lower p_l at high levels = more upward spread of
  masking.
- Excitation E(fc) = Σ I_m W(g_m).

Implementation notes / simplifications:
- W is read from a table of (1+u)e^(−u) (step 1/64, linear interpolation, relative error < 10⁻⁴), u > 35 ⇒ 0.
- X uses a rectangular one-ERB window around each component instead of ANSI's symmetric roex(4fc/ERB) filter (same
  equivalent bandwidth: identical for tones and smooth spectra; O(n) instead of O(n²)).
- Per component the channel loops stop where its contribution falls below −40 dB (44 dB below the internal
  threshold).
- Channel spacing 0.5 Cam (ANSI: 0.1 Cam). Loudness integrated over 0.5 Cam differs from the 0.1-Cam grid by < 0.1 %
  (validation section 10). Loudness is summed over 1.8–38.9 Cam (50 Hz – 15 kHz) as in ANSI; channels outside are
  kept for display and masking (at extreme levels the roex lower skirt makes channels above 15 kHz unrealistic).

## 6. Specific loudness (Moore, Glasberg & Baer 1997; ANSI S3.4-2007)

Per channel (E in linear units, 0 dB = 1; C = 0.046871 per ear):

- E_THRQ: internal excitation at threshold; 3.73 dB for f ≥ 500 Hz, below from the table of MGB97/ANSI
  (50 Hz 28.18, 63 23.90, 80 19.20, 100 15.68, 125 12.67, 160 10.09, 200 8.08, 250 6.30, 315 5.30, 400 4.50,
  500 3.73 dB; log-frequency interpolation, held below 50 Hz).
- G = E_THRQ(≥500 Hz) / E_THRQ(f) (low-frequency cochlear gain), A(G), α(G): ANSI S3.4-2007 Table 4 (polynomial fits;
  A = 4.72, α = 0.2 for G = 0 dB).
- N' = C [(G E + A)^α − A^α]                       for E_THRQ ≤ E ≤ 10¹⁰
- N' = C (2E/(E + E_THRQ))^1.5 [(G E + A)^α − A^α]  for E < E_THRQ
- N' = C (E / 1.0707)^0.2                           for E > 10¹⁰ (ANSI 2007 form)
- Loudness N = 2 × Σ N' ΔCam for a sound heard with both ears (diotic); for L/R evaluation each channel counts once.
- Loudness level (phon) by inverse interpolation of the model's own loudness of 1-kHz tones (−10 … 130 dB).

## 7. Masking

### 7.1 Simultaneous masking, K and tonality
MGB97: the masked threshold of a signal in noise corresponds to a signal excitation E_THRN = K E_NOISE + E_THRQ.
K(f) is −3 dB at ≥ 1 kHz and rises towards low frequencies (MGB97 Fig. 9; polynomial fit in log f, e.g. +13 dB at
50 Hz, +4.9 dB at 100 Hz, −0.5 dB at 500 Hz).

Tonal maskers mask less than noise maskers of equal level (Hellman 1972; Johnston 1988; ISO 11172-3 psychoacoustic
model 2: tone-masking-noise 18 dB vs. noise-masking-tone 6 dB). maskcore: K_eff = K − T · 18 dB, T = masker tonality
0…1 (excitation weighted over all maskers). A pure-tone masker's threshold thus lies about 21 dB below its excitation.

**Tonality estimate** (unpredictability as in ISO 11172-3 model 2, adapted to multi-resolution frames): per bin
c = |X_t − X̂| / (|X_t| + |X̂|), X̂ = the same bin one window length earlier, phase advanced by 2π f̂ Δt. c is averaged
per channel with the excitation weights; T = clamp((0.6 − c)/(0.6 − 0.15), 0, 1), smoothed with 30 ms.
For independent Gaussian noise E[c] = 0.71, for a steady tone c < 0.05 (unit test: tone 1.00, noise 0.05).

### 7.2 Temporal masking
Forward masking (Jesteadt, Bacon & Lehman 1982): M(Δt) = a (b − log10 Δt[ms]) (L_SL − c), a = 0.2, b = 2.3
(masking ends at 10^b = 200 ms), c = 20, with L_SL the masker's excitation level above E_THRQ in each channel.
maskcore keeps the masker excitation of the last 200 ms per channel and takes the maximum of M over all past frames
(the frame k hops ago has Δt = k × 2.5 ms). This is equivalent to applying Jesteadt's law to every past masker
level, i.e. level-dependent decay in dB that is linear in log time. (A temporal-window model, Plack & Oxenham 1998,
is the physiologically motivated alternative; the max-over-lags form was chosen because it reproduces the published
law exactly and costs ~7 k multiply-adds per frame.)

Backward masking: same form with a = 0.3, b = 1.3 (ends after 20 ms), c = 20, evaluated over the masker's next
20 ms. This needs 20 ms of analysis lookahead (analysis-only latency; the audio path is unaffected). Values chosen
within the ranges reported for backward masking (≈ 10–20 dB at 1–2 ms for an 80-dB masker, gone after ~20 ms;
Elliott 1962, Moore 2012 ch. 4); not validated quantitatively.

Temporal and simultaneous masking are combined by adding the noise-equivalent excitations:
E_THRN = K_eff · E_M + E_THRQ · (10^(M_f/10) − 1) + E_THRQ · (10^(M_b/10) − 1) + E_THRQ.
(Additivity of masking is a simplification; real combinations of maskers often give "excess masking".)

### 7.3 Detection and the audibility margin
Audibility margin = 10 log10(E_T / E_DET) per channel, E_DET = E_THRN with the absolute-threshold term reduced by
2.5 dB for diotic listening (binaural summation at threshold, typically 2–3 dB; the value is the mean offset between
the monaural model threshold and ISO 226:2003 T_f from 100 Hz to 10 kHz). The loudness law itself is unchanged.
A signal is taken as audible when its best channel reaches 0 dB margin (used for all threshold validations).

### 7.4 Partial loudness (MGB97 eqs. 17–20)
With E_SIG (target), E_NOISE (simultaneous masker excitation) and E_THRN from 7.2:

- E_SIG ≥ E_THRN: N'_P = C{[(E_SIG + E_NOISE)G + A]^α − A^α} − C{[(E_NOISE + E_THRN)G + A]^α − (E_THRQ G + A)^α} (E_THRN/E_SIG)^0.3
- E_SIG < E_THRN: N'_P = C (2E_SIG/(E_SIG + E_THRN))^1.5 · [(E_THRQ G + A)^α − A^α] / {[(E_NOISE + E_THRN)G + A]^α − (E_NOISE G + A)^α} · {[(E_SIG + E_NOISE)G + A]^α − (E_NOISE G + A)^α}
- above 10¹⁰: eqs. 19/20 with exponent 0.2 and C₂ = C/1.0707^0.2.

With no masker the formulas reduce to the loudness in quiet (unit-tested). Generalisation: E_THRN includes temporal
masking and tonality, so a target right after a loud masker also loses partial loudness (Glasberg & Moore 2005 use
the same idea with their time-varying model).

## 8. Time integration and metrics

Instantaneous (per-frame) loudness → short-term loudness with attack 21.7 ms / release 49.5 ms (GM2002: coefficients
0.045 / 0.02 per 1 ms), long-term loudness with 99.5 ms / 2 s. Per-channel specific loudness (alone and partial) is
smoothed with the short-term constants.

Metrics of a target against its maskers:
- **Loudness loss (total):** % = 100 (1 − N_P/N), and phon = L_N(N) − L_N(N_P) (short-term loudness).
- **Loudness loss per band (dB-equivalent):** 10 log10(E(N'_T) / E(N'_P)), where E(n) inverts the specific-loudness
  law: "in this band the target is as loud as if it were X dB quieter". Clamped to 0…60 dB.
- **Audibility margin:** per band (7.3); negative = inaudible.
- **Pairwise matrix:** for every pair, A as the masker of B and vice versa (and all others as maskers), per band
  and in total (Phase D/E).

## 8a. Unmasking processor (decision and gain)

The processor decides in the audio thread (deterministic, sample-accurate with the host's side chain); the display
analysis on the background thread is not used for processing.
- **Decision model:** the same model as above with 5-ms hop, longest analysis window 32 ms (instead of 64 ms below
  80 Hz) and no backward masking, so the decision lags the audio by 16 ms (window centre) instead of ~52 ms.
  Target and masker are analysed as mono sums.
- **Per ERB channel:** loss = loudness loss of the target in dB-equivalent (section 8, short-term specific loudness),
  only where the target is audible on its own. threshold = (1 − Sensitivity) × 12 dB.
  Cut Masker: g = −min(Max Cut, Amount × max(0, loss − threshold)); Lift Target: g = +min(Max Lift, …).
  Outside the frequency limits g = 0 (0.5-Cam taper). Spectral smoothing over ±1 Cam (triangular weights 0.25, 0.5,
  1, 0.5, 0.25), then attack / release per channel (attack when |g| grows).
- **Low latency (0 samples):** 26 dynamic bells (PEQ's analog-matched band filters, minimum phase) at 2 … 39.5 Cam
  (1.5-Cam spacing, Q = f / (1.5 ERB)); band gains = least-squares fit (Tikhonov λ = 0.02) of the bells' dB responses
  to the channel gains; 4-ms glide per 16-sample sub-block.
- **Linear phase:** STFT with sqrt-Hann windows, N = 2048 at 44.1/48 kHz (4096 at 88.2/96 kHz), hop N/8, per-bin
  gains interpolated from the channel gains; latency exactly N (reported to the host); Mid / Side via packed
  complex FFT of the two channels.
- **Listen:** Delta (output − input), "Target: Masked Parts" / "Masker: Masking Parts": the respective signal minus the
  same signal with 30-dB cuts in the bands where the decision acts (= solo of those regions).
- Measured (unit test, synthetic vocal-like target 62 dB SPL with syllables, guitar-like masker 66 dB SPL,
  Amount 80 %, Sensitivity 60 %, Max Cut 9 dB): target loudness loss 75.9 % → 49.9 % (low latency) / 49.5 %
  (linear phase); masker unchanged above 13 kHz (±0.3 dB) and bit-exact unchanged while the target is silent.

## 8b. Multi-track analysis (Analyzer, session view)

- Input: the aligned frames of all instances every 10 ms (excitation and tonality per ERB channel, see
  `docs/multitrack.md`).
- Selected pair: target vs. all other tracks (or one masker), evaluated with the full model of sections 7-8 at a
  10-ms frame rate (temporal masking included; history reset on transport jumps and on a new selection).
- Matrix and conflicts (every 100 ms, simultaneous masking, Analyzer only; revised after the real-music check of
  2026-12-07, see below). For every target B that plays (loudness > 0.05 sone):
  - **B in the whole mix:** all other aligned tracks are maskers at once; their noise excitations E_N and masked
    thresholds K·10^(−t·offset/10)·E_A add in power (as in the evaluator). N'_P,all per band, loss_B = 1 − Σ N'_P,all / Σ N'_B.
  - **What A costs B (leave-one-out):** the same without A. contribution_AB = Σ (N'_P,−A − N'_P,all) / Σ N'_B (% of B's
    loudness alone that comes back without A). This is the matrix value ("loudness taken"). Leave-one-out is the
    actionable quantity ("what if I lowered A"); when two maskers overlap, each one's contribution is small although
    together they mask a lot - the target's total loss in the mix is shown separately.
  - **Cuts:** for pairs with contribution ≥ 3 % (or listed), the same with A attenuated by 3 / 6 / 9 / 12 dB.
  - Long-term averages over 4 s of B playing; time share = average of [contribution ≥ 5 %].
- **Priorities** (per instance: Lead / Normal / Background; Auto from the track name: vocal / vox / lead / voice ->
  Lead; backing / bvox / choir / harmony / pad / ambience / room / fx -> Background; otherwise Normal). A pair A -> B
  is a conflict only if priority(A) ≤ priority(B) and B is not Background: a lead vocal covering keys is the intended
  balance, keys covering the lead vocal is a conflict. The matrix shows all pairs either way.
- **Verdict** (contribution in %, time share): target Lead: audible ≥ 8 % and ≥ 25 % of the time, strong ≥ 15 % and
  ≥ 40 %; target Normal: audible ≥ 12 %, strong ≥ 22 %. Listed when audible, kept until below 70 % of the audible
  threshold (hysteresis); a listed pair below "audible" shows as slight.
- **Range:** the bands where removing A gives B the most loudness: contiguous bands ≥ 25 % of the peak band, then the
  window of at most 2 octaves with the largest gain. Hysteresis: the shown range stays while it holds ≥ 90 % of the new
  window's gain or its edges are within 1 Cam.
- **Cut:** the dB-equivalent loss A causes B in that range, L = gain-weighted mean of 10 log10(E(N'_P,−A) / E(N'_P,all))
  (E() = inverse specific-loudness law), rounded to 3 dB steps, 3-12 dB ("at the limit" above 13.5 dB). A dynamic dip
  of that size gives B back roughly what A takes there. The model's estimate of the loudness B regains with that cut
  (from the 3 / 6 / 9 / 12 dB runs) is shown with it. Reason for this rule: the share of the full-removal gain that a
  cut of X dB gets back is nearly independent of the masker level in the model (partial loudness falls with the masker
  roughly as a power law), so a "get back half" rule always gives ~9 dB; the loss in dB follows how much louder the
  masker is (unit test: masker 8 / 4 / 0 / −4 dB below a flat target -> 6 / 9 / 12 / 12+ dB).
- Side-chain identification: every instance also publishes its side-chain level (dBFS RMS over 10 ms) per frame.
  For each instance with a side chain, the side-chain level envelope (dB, floor −80) is correlated with every other
  track's level envelope (exponential averages over ~5 s while the transport plays, at least ~3.5 s of material, both
  with > 2 dB standard deviation). Best Pearson r ≥ 0.6 and ≥ 0.1 ahead of the second best identifies the track (only
  the shape of the envelope matters, so pre- or post-fader sends work); otherwise "not identified". A side-chain level
  below −70 dBFS (averaged, ~5 s fall) counts as silent. Unit test: vocal in the guitar's side chain identified with
  r = 0.84; silent and missing side chains reported.

**Real-music check (2026-12-07).** `reveal_corpus_eval` on 5 CC BY / CC0 stem packs (3-5 stems: vocal, guitar, bass,
drums, keys). With the first rules (masker alone vs. target, no priorities, cut = half the peak band loss) nearly every
pair was "strong", the cut was 9 dB (the cap) almost always and ranges spanned up to 6 octaves. With the rules above:
1-5 conflicts per song, centred on the lead vocal, cuts 3-12 dB, ranges ≤ 2 octaves; the main conflict stays the same
over the 45-s excerpts, pairs near the threshold come and go with the arrangement. CPU about 5 % of a (slow) core per
instance. Limits: stems are exported at their own levels (not necessarily the mix balance); whether the suggestions
sound right has to be judged by ear.

**Display averaging.** The loss lane shows the per-band loss averaged over ~2 s of target activity (bars) and a
recent peak (line, falls 4 dB/s); the red "masked" marks need both a negative margin now and an average loss ≥ 1.5 dB;
the loss read-out (%) is averaged over ~2 s of target activity. The heatmap keeps the frame-by-frame values.

## 9. Bark mode (comparison model)

For comparison and display: critical-band rate z = 13 arctan(0.76 f/kHz) + 3.5 arctan((f/7.5 kHz)²) (Zwicker &
Terhardt 1980), 0.5-Bark grid. Excitation: each component spread with 0 dB over its own critical band and slopes of
27 dB/Bark below and (−24 − 230/f + 0.2 L) dB/Bark above (Terhardt 1979). Specific loudness after Zwicker:
N' = 0.08 (E_TQ/E₀)^0.23 [(0.5 + 0.5 E/E_TQ)^0.23 − 1] (Zwicker & Fastl 1999), E_TQ = E_THRQ of section 6, calibrated to
1 sone at 1 kHz / 40 dB. Masked threshold in Bark mode = excitation − 5 dB (noise) − T × 18 dB.
This is a simplified Zwicker-type model, **not** an ISO 532-1 implementation (no third-octave filter bank, no slope
table); see validation section 9 for its deviations.

## 10. Stereo and binaural release from masking

Each audio channel is analysed separately (L/R, or M/S when selected). In L/R mode each channel is treated as one
ear (loudness = sum); a mono track counts as diotic (×2). An optional, clearly approximate binaural release from
masking (BMLD) will lower K_eff depending on the interaural coherence and level differences of target and masker: the
equalisation–cancellation model (Durlach 1963) predicts the largest release (≈ 15 dB at 500 Hz, decreasing to
≈ 3 dB above 1.5 kHz) when target and masker differ in interaural phase/level; for typical studio stereo the
release is much smaller. Implemented in a later phase, off by default.

## 11. Validation summary (`tools/validate_model.py`, see `validation/report.md`)

| Area | Reference | Result |
|---|---|---|
| Loudness, 1 kHz tones 0–120 dB | ANSI S3.4-2007 Table 7 | within 5 % or 0.5 phon (1 kHz / 40 dB: 1.001 sone) |
| Loudness, other worked examples (3 kHz, 100 Hz, noise bands, pink noise, third-octave spectra, multi-tones, tone + noise) | ANSI S3.4-2007 / ISO 532-2 | within 5 % |
| Same through the time-domain path | ANSI values | within 8 % (1 kHz / 40 dB within 5 %) |
| Absolute threshold 100 Hz – 10 kHz | ISO 226:2003 T_f | within 2 dB (after the 2.5-dB diotic detection offset) |
| Equal-loudness contours | ISO 226:2003 | informational, rms 2–3 dB |
| Masking patterns, 1-Bark noise at 0.25/1/4 kHz, 40/60/80 dB | Zwicker (classic data, parametric form with Terhardt slopes) | peaks within 3 dB; shape rms ≤ 3 dB at 1 kHz and 4 kHz/40 dB; deviations at 250 Hz and 4 kHz ≥ 60 dB (below) |
| Upward spread grows with level | Terhardt 1979 (0.2 dB/Bark per dB) | yes, 5.5–9.4 dB/Bark from 40 to 80 dB |
| Tonal vs. noise masker | ISO 11172-3 model 2, Johnston 1988, Hellman 1972 | noise masks 14 dB more (expected 10–22) |
| Forward masking 10/20/50/100 ms, 40/60/80 dB SL | Jesteadt et al. 1982 | within 1.1 dB |
| Critical ratio at 1 kHz | Hawkins & Stevens 1950 (≈ 18 dB) | 18.5 / 19.0 dB |
| Partial loudness | MGB97 eqs. and properties | exact law; approaches loudness in quiet at high SNR; steep growth above threshold |

### Where the model deviates from literature data, and why
1. **Masking patterns at 250 Hz** (upper side up to 18 dB lower than the classic critical-band data, rms 6–11 dB).
   The model's auditory filters are ERB-wide (52 Hz at 250 Hz, Glasberg & Moore 1990), the classic data reflect
   critical bands of about 100 Hz below 500 Hz. Notched-noise measurements support the narrower filters, and
   ISO 532-2 uses them, so the model is kept; Reveal will therefore show somewhat less low-frequency upward spread than
   a Bark-based analyser.
2. **Masking patterns at 4 kHz, 60–80 dB** (rms 3.1/4.5 dB, worst −8.5 dB on the lower side, + up to 6 dB on the far
   upper skirt). 1 Bark is about 1.5 ERB at 4 kHz, and at high levels the probe's own upward spread (level-dependent
   roex) allows off-frequency detection, which compresses the growth of the lower slope.
3. **Partial loudness of a tone at masked threshold** is about 8× the loudness of the same tone at absolute threshold
   (0.025 vs. 0.003 sone), although per channel the two are identical by construction (MGB97). The masked tone's
   excitation pattern runs parallel to the masker's, so many channels sit near threshold at once. Thresholds are
   therefore computed with the per-channel audibility margin, not with a total-partial-loudness criterion.
4. **Absolute threshold** needs the 2.5-dB diotic detection offset (7.3); without it the model's (monaural)
   threshold lies 2–3 dB above ISO 226.
5. **Bark mode** is 6–10 % louder than the sone rule for 1-kHz tones at 50–90 dB and 23 % at 100 dB (Terhardt's
   level-dependent slope spreads more than ISO 532-1), and 14 % softer than the ERB model for broadband noise
   (known difference between the Zwicker and Moore–Glasberg loudness models).
6. **Forward masking** reference: the parameters a = 0.2, b = 2.3, c = 20 are the values commonly reproduced from
   Jesteadt et al. (1982); the original per-frequency fits were not accessible from the build environment and should
   be checked against the paper. Backward masking is not validated quantitatively.
7. **Partial-loudness examples:** no tabulated numeric examples of MGB97 / GM2005 were accessible; the validation
   checks the published equations, their limiting properties and the critical ratio instead.

## 12. References

- ANSI S3.4-2007, *Procedure for the computation of loudness of steady sounds*. ASA, New York.
- ISO 532-2:2017, *Acoustics — Methods for calculating loudness — Part 2: Moore-Glasberg method*.
- ISO 532-1:2017, *… Part 1: Zwicker method*.
- ISO 226:2003, *Acoustics — Normal equal-loudness-level contours*. ISO 389-7:2005 (threshold, free field).
- Glasberg, B. R., & Moore, B. C. J. (1990). Derivation of auditory filter shapes from notched-noise data.
  *Hearing Research*, 47, 103–138.
- Moore, B. C. J., Glasberg, B. R., & Baer, T. (1997). A model for the prediction of thresholds, loudness, and
  partial loudness. *J. Audio Eng. Soc.*, 45(4), 224–240.
- Glasberg, B. R., & Moore, B. C. J. (2002). A model of loudness applicable to time-varying sounds. *J. Audio Eng.
  Soc.*, 50(5), 331–342.
- Glasberg, B. R., & Moore, B. C. J. (2005). Development and evaluation of a model for predicting the audibility of
  time-varying sounds in the presence of background sounds. *J. Audio Eng. Soc.*, 53(10), 906–918.
- Moore, B. C. J., & Glasberg, B. R. (2007). Modeling binaural loudness. *JASA*, 121(3), 1604–1612.
- Moore, B. C. J. (2012). *An Introduction to the Psychology of Hearing* (6th ed.). Brill.
- Zwicker, E., & Fastl, H. (1999). *Psychoacoustics: Facts and Models* (2nd ed.), ch. 2, 4, 8. Springer.
- Zwicker, E., & Terhardt, E. (1980). Analytical expressions for critical-band rate and critical bandwidth as a
  function of frequency. *JASA*, 68, 1523–1525.
- Terhardt, E. (1979). Calculating virtual pitch. *Hearing Research*, 1, 155–182 (spreading-function slopes).
- Schroeder, M. R., Atal, B. S., & Hall, J. L. (1979). Optimizing digital speech coders by exploiting masking
  properties of the human ear. *JASA*, 66, 1647–1652 (spreading function; alternative not used).
- Johnston, J. D. (1988). Transform coding of audio signals using perceptual noise criteria. *IEEE J. Sel. Areas
  Commun.*, 6(2), 314–323.
- ISO/IEC 11172-3:1993, Annex D, psychoacoustic model 2.
- Hellman, R. P. (1972). Asymmetry of masking between noise and tone. *Perception & Psychophysics*, 11, 241–246.
- Hall, J. L. (1997). Asymmetry of masking revisited. *JASA*, 101, 1023–1033.
- Jesteadt, W., Bacon, S. P., & Lehman, J. R. (1982). Forward masking as a function of frequency, masker level, and
  signal delay. *JASA*, 71, 950–962.
- Plack, C. J., & Oxenham, A. J. (1998). Basilar-membrane nonlinearity and the growth of forward masking. *JASA*,
  103, 1598–1608 (temporal-window model).
- Elliott, L. L. (1962). Backward masking: monotic and dichotic conditions. *JASA*, 34, 1108–1115.
- Hawkins, J. E., & Stevens, S. S. (1950). The masking of pure tones and of speech by white noise. *JASA*, 22, 6–13.
- Durlach, N. I. (1963). Equalization and cancellation theory of binaural masking-level differences. *JASA*, 35,
  1206–1218.
- Auger, F., & Flandrin, P. (1995). Improving the readability of time-frequency and time-scale representations by
  the reassignment method. *IEEE Trans. Signal Process.*, 43, 1068–1089.
