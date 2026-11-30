# Feature package (requested 2026-11-28)

| # | Plugin | Feature | Status |
|---|---|---|---|
| C1 | Calm | Harmonic Protect (0–100 %, default 50 %) | DONE: f0 by harmonic summation, voicedness = harmonic energy share (>= 3 partials), occupancy-based stationarity; test: gliding voice harmonics -2.07 -> -0.72 dB, fixed ring still -5.65 dB |
| C6 | Calm | Auto-Gain (loudness compensation) | DONE: slow (1.5 s) power match dry vs result, +-12 dB; test exact (-10.34 / -10.34 dB) |
| C9 | Calm | Harshness meter + suggestions | DONE: engine meters (harshness 2-8 kHz, energy-weighted avg cut, max-cut frequency, low cuts, voicedness), rule-based tip in the graph; test |
| C7 | Calm | Band listen (delta of one band) | DONE: band-pass of the delta at the band's freq/Q; Alt-click node or context menu; test (band part identical to delta, other region -19.6 dB) |
| C2 | Calm | Learn (automatic depth curve) | DONE: 10 s mean excess per bin -> peak picking -> bell nodes in bands 3-8; test finds 400 Hz + 3.2 kHz exactly |
| C3 | Calm | Freeze static resonances into fixed notches | DONE: 5 s average reduction -> up to 6 static notches (params fz1..6), included in the filter, dynamic target = rest; test: dynamic cut 6.3 -> 2.5 dB at equal total |
| E1 | Ess | Auto-Threshold | DONE: threshold relative to the running (1 s) vocal level; test: loud/quiet (-20 dB) both -12.0 dB (fixed: -12.0 / -3.2) |
| E2 | Ess | Spectral de-essing mode | DONE: STFT 512 @48k (75 % overlap), reduction weighted by 1/3-oct-smoothed bin energy; test: sibilants -7.0 dB, 14 kHz air -0.35 dB (split: -12 dB), exact reconstruction |
| E3 | Ess | Learn (HP/LP/threshold) | DONE: mean spectrum of frames with sibilance likelihood > 0.6 -> 10 % / 97 % energy limits; threshold = median sibilant level - 6 dB; test: bursts 5-9 kHz -> HP 4.85 k, LP 9.77 k, thr -24 dB |
| E4 | Ess | S / SH separate amounts | DONE: spectral centroid 2-16 kHz classifies S vs SH, two amount knobs; test: S only S -12 / SH -0.06 dB, SH only S -0.18 / SH -10.1 dB |
| E6 | Ess | Sibilant statistics in the display (switchable) | DONE: event = reduction > 1 dB until < 0.5 dB; per-event marker with peak reduction + summary (count/avg/max over 4 s); Stats toggle; test: 6 bursts -> 6 events |
