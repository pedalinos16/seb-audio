# Behaviour targets for Ess (each one is an automated test)

Legend: **[R]** derived from the reference research, **[S]** from the user's specification, **[A]** assumption.

| ID | Target | Origin | Test |
|---|---|---|---|
| T1 | Signal below threshold passes unchanged (only delayed by the reported latency): null ≤ −120 dB (wide band). | [S] | `[allround] below threshold` |
| T2 | Allround: steady HF tone above threshold is reduced by min(Range, overshoot) ± 0.5 dB (limiter-like). | [R] Allround = HF limiter, [A] ratio ∞ | `[allround] steady reduction` |
| T3 | Reduction never exceeds Range. | [R] | `[allround] range limit` |
| T4 | Content outside the HP/LP detection band does not trigger (500 Hz tone at 0 dBFS → < 0.1 dB). | [R] detection band | `[allround] band selectivity` |
| T5 | Lookahead L ms: reduction starts before the sibilant onset (≥ 1 dB reduction within L ms before onset in output time); lookahead 0: output before onset identical to input. | [S] | `[allround] lookahead` |
| T6 | Reported latency = lookahead (+ split-band FIR + oversampling FIR) exactly; lookahead 0 + wide + no OS = 0 samples. | [R][S] | `[latency]` |
| T7 | Split band at 0 dB reduction nulls against the delayed input below −100 dB. | [S] | `[split] null` |
| T8 | Split band reduces only above the processing crossover (tone below crossover changes < 0.1 dB while HF is reduced). | [R] | `[split] only HF` |
| T9 | Oversampling 1×/2×/4× changes latency as reported, keeps T1/T7. | [R][S] | `[os]` |
| T10 | Stereo link 100 %: identical gain on L and R; 0 %: independent (a sibilant only in L leaves R unchanged < 0.1 dB). | [R][S] | `[stereo]` |
| T11 | Mid-only: a side-only sibilant is not reduced and the mid part of a mid sibilant is; Side-only symmetric. | [R][S] | `[stereo] ms` |
| T12 | Single Vocal: synthetic vowel (f0 150–300 Hz, formants) with 5–9 kHz noise bursts → bursts reduced ≥ 6 dB, voiced parts changed < 0.5 dB. | [S] | `[vocal] bursts` |
| T13 | Single Vocal: bright voiced tone with strong 6–8 kHz partials, no noise → < 1 dB reduction; Allround may reduce it. | [S] | `[vocal] bright voiced` |
| T14 | Listen "trigger" outputs the band-limited detection signal; Listen "delta" output + wet output = delayed dry (null ≤ −100 dB). | [R][S] | `[listen]` |
| T15 | Automation of threshold/range at audio rate: no NaN/Inf, no clicks (2nd-difference bound). | [S] | `[mod]` |
| T16 | Real speech (CC BY corpus): report median reduction on /s/,/ʃ/ frames vs vowel frames (target: ≥ 4 dB vs ≤ 0.5 dB at a suitable threshold) **[A]**. | [S] | `tools/speech_report.py` |
