# Calm progress
- Research + targets: done (docs/).
- Phase A: DONE. STFT engine; tests C1-C14 green: null -306..-310 dB (latency = FFT size), pink noise worst 1/3-oct
  -0.09 dB, 3 kHz resonance -6.9 dB with far bands <= 0.14 dB, depth monotonic, max cut, detail (broad bump 3.2 -> 0.0 dB,
  narrow peak 7.5 -> 6.2 dB), delta null -324 dB, weighting cut/boost, attack faster at HF, link/M-S, sidechain,
  soft level-independent / hard level-dependent, automation stable, ring decay -11 dB.
- Phase B: DONE (plugin target Clm1, parameters, state tests, build.sh picks up Calm).
- Phase C: DONE (graph with spectrum, live reduction, sensitivity nodes; knobs; undo/redo; A/B).
- Phase D: DONE. Zero Latency (minimum-phase FIR, crossfaded per hop), tests, CPU table.
- Remaining: auval on the Mac via ./build.sh.
