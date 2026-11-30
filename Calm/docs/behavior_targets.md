# Behaviour targets for Calm (each is an automated test)

[R] from research, [S] from the user's spec, [A] assumption.

| ID | Target | Origin | Test |
|---|---|---|---|
| C1 | Depth 0 (or Mix 0): output = input delayed by the reported latency, null ≤ −100 dB (perfect STFT reconstruction). | [S] COLA | `[null]` |
| C2 | Reported latency = FFT size of the resolution (Low/Normal/High = 1024/2048/4096 @48 kHz, scaled with fs). | [S] | `[latency]` |
| C3 | Pink noise at default settings: every 1/3-octave band changes < 1.0 dB, overall < 0.5 dB (tonal balance intact). | [S] principle | `[pink]` |
| C4 | A narrow resonance (+20 dB sine on pink noise) is reduced ≥ 6 dB at default depth; 1/3-octave bands ≥ 1 octave away change < 1 dB. | [S] | `[resonance]` |
| C5 | Higher Depth → more reduction (monotonic); Max Cut caps the per-bin reduction. | [R] depth, max cut | `[depth]` |
| C6 | Higher Detail → narrower, more selective cuts (broad bump reduced less, narrow peak reduced ≥ as much). | [R] detail = sharpness + selectivity | `[detail]` |
| C7 | Delta + wet = delayed dry (null ≤ −100 dB); Mix 50 % sits between. | [R] | `[delta]` |
| C8 | Weighting curve: a region weighted to −∞ (cut) gets no reduction; boosting a region increases reduction there. | [R] depth curve | `[weight]` |
| C9 | Attack/release: reduction of a resonance switched on reaches ≥ 90 % within 4× the attack setting; release frequency dependent (faster at HF). | [R] | `[timing]` |
| C10 | Stereo: link 100 % → identical gains L/R; 0 % → a resonance only in L leaves R unchanged (< 0.1 dB); M/S mode processes M and S. | [R] | `[stereo]` |
| C11 | Sidechain: detection from the external input. | [R] | `[sidechain]` |
| C12 | Soft mode is (nearly) level independent: same material at −20 dB vs. 0 dB gets reduction within 1 dB; Hard mode reduces more at higher level. | [R] soft/hard | `[mode]` |
| C13 | Fast parameter automation: no NaN/Inf, bounded output. | [S] | `[mod]` |
| C14 | Whistle/ring test: a decaying ringing tone on a drum-like noise burst is attenuated ≥ 6 dB in its decay. | [S] | `[ring]` |
