# Ceiling — behaviour targets

| # | target | verified by |
|---|---|---|
| L1 | Brickwall: with true peak off, no output sample exceeds the ceiling (any style, oversampling, settings) | ceiling_tests [brickwall] |
| L2 | True peak on: 4× oversampled output peaks (independent 4×, long windowed sinc) never exceed the ceiling (+0.0 dB) | [truepeak] |
| L3 | No gain change below the ceiling: a signal 3 dB under passes unchanged (null at the latency) | [transparent] |
| L4 | Two stages: a short isolated transient recovers fast (transient release); sustained overload is handled by the slow stage with program-dependent release | [stages] |
| L5 | Linking: Transient and Release amounts act independently | [link] |
| L6 | Latency = lookahead + resampler + true-peak stage, exact (impulse peak at the reported latency) | [latency] |
| L7 | Loudness meter: EBU Tech 3341 test cases 1–5 (M, S, I) within ±0.1 LU; Tech 3342 LRA cases within ±1 LU; true-peak meter per BS.1770-4 | [loudness] |
| L8 | Dither: TPDF error statistics (triangular, variance LSB²/4 total), noise-shaping spectra follow 1 − H(z) | [dither] |
| L9 | THD+N on sines at 1–6 dB GR reported per style and oversampling | [thd] (report) |
| L10 | Unity Gain / Audition (input − output) exact | [unity] |
| L11 | Stable and click-free under fast automation; CPU at 48 kHz per oversampling | [mod], tools/ceiling_bench |
