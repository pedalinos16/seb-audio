# Ess progress

- Phase A (Allround, wide band, threshold/range, lookahead): DONE (tests T1–T5, T15 green; Linux build).
  auval: run `./build.sh` on the Mac (builds/validates PEQ + Ess).
- Phase B: DONE. Split null -320 dB; split only reduces in band (400 Hz 0.000 dB, 8 kHz -12 dB);
  OS 2x/4x latency integer + null -93 dB; link 100/0 %, Mid/Side, delta+wet null -322 dB.
  Latency @48k (lookahead 2 ms): wide 96 / split 192 / 2x wide 165 / 2x split 261 / 4x wide 172 / 4x split 268 samples.
- Phase C: DONE. Synthetic: sibilants -12 dB, voiced <= 0.034 dB; bright voiced 0.03 dB (Allround 12 dB).
  Real speech (LibriSpeech CC BY): vocal thr -30: sibilants median 7.1 dB, vowels median 0.00 / 95th 0.10 dB. See docs/results.md.
- Phase D: DONE. GUI (scrolling display, band controller, threshold ring meter, undo/redo, A/B, value entry), state tests.
- Remaining: auval on the Mac via ./build.sh. Next plugin: Calm (see Calm/docs).
