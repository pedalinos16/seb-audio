# Rider — progress
Order: A engine + tests + plugin target · B GUI (fader, scrolling display) · C automation write/read + touch · D README.

## Phase A — DONE
- Engine: K-weighted vocal detector (Slow 300 ms / Fast 80 ms), fast 20 ms detector as a decay guard, vocal detection
  (target - 18 dB - sensitivity, hang time), ride = target - level within Range Min/Max, rate-limited (30 / 90 dB/s) and
  smoothed (400 / 100 ms), hold outside detection; music side chain: target + amount x (400 ms level - 30 s song average),
  amount = (music sens + 12) / 24, capped +-12 dB; Read / touch modes; optional lookahead (latency reported); output, bypass.
- Tests: target hit within 0.05 dB for -30 ... -12 LUFS input, range clamp (+12 dB at -40 with raised sensitivity), noise floor
  after a phrase not ridden up (6.1 -> 6.5 dB over 5 s), Slow 63 % in 640 ms vs Fast 170 ms, music +6 dB -> vocal +2.1 /
  +4.3 dB at sens 0 / +12 (song average slowly follows), Read exact, ride speed <= limit, latency exact.
- Found: phrase tails were ridden up while the RMS decayed (fixed with the decay guard); the song-average warm-up biased the
  music target (fixed with a running-mean warm-up).
- Plugin Rdr1 with a "Music" side-chain bus; Write mode records the ride as host automation (one gesture, values every
  33 ms) — verified with a host spy; Read plays it back.

## Phase B — DONE (GUI)
- Big rider fader: shows the ride, Range Min/Max shaded, drag = touch (manual override, riding resumes on release; in Write
  mode the touch is what gets recorded), double-click = 0 dB.
- Scrolling display: vocal level (filled), music level, effective target (dashed, follows the music), ride curve (right scale),
  vocal-detection shading; vocal / music LEDs; in/out meters.
- Off / Write / Read, Slow / Fast, Music SC, knobs (target, sensitivities, range, lookahead, output), undo/redo, A/B.

## Phase C/D — DONE
Automation write/read and touch were built and tested in phase A (host-spy test); README written.
