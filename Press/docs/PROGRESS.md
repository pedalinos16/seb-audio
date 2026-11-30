# Press — progress
Order: A core + clean style + static/ballistics tests + auval · B GUI (knee display, meters) · C side-chain EQ, stereo/M-S,
lookahead, hold · D remaining styles, character, oversampling, calibration tools.

## Phase A — DONE
- Engine: detector (peak/RMS blend per style), side-chain EQ (6 bands, PEQ shapes + brickwall + all-pass, Stereo/Mid/Side),
  feed-forward / feedback gain computer (threshold, ratio to inf, knee up to 72 dB, range, upward), ballistics in dB (attack,
  hold, program-dependent and opto release, auto release from the crest factor, linear "pumping" release), stereo link and the
  six stereo modes, lookahead with a maximum that defines the latency, makeup / auto gain, dry/wet, output, soft bypass,
  side-chain listen, oversampling 1-32x for the VCA and character stage, gain-path saturation, character modes (tube / diode /
  bright + drift), meters and history ring. All style parameters in `PressTuning.h` (14 styles).
- Tests: static curves of the 13 static styles within 0.105 dB (6 cases each incl. 72 dB knee, range, inf:1, upward);
  feedback styles share the hard-knee curve exactly; step responses (+10/-10 dB) per style measured
  (e.g. Clean attack 12 ms / release 278 ms to 63 %, Punch 4 / 115, Opto 29 / 580, Pumping 8 / 50); transparent below the
  threshold (-600 dB null) with exact latency for lookahead max 0 / 5 / 20 ms.
- Plugin target Prs1 with side-chain bus, all parameters (incl. 6 SC-EQ bands), state + latency tests; build.sh updated.
- CPU @ 48 kHz stereo: ~1.1-1.4 % per style; Tube + 32x oversampling 21 %.

## Phase B — DONE (GUI)
- Knee display: transfer curve (staticGain incl. knee / range / upward / feedback equilibrium, + makeup) with threshold
  marker and the live detector dot. Scrolling display: input (filled), output (line), gain change from the top.
- Meters: input / output peak, gain change with peak hold, momentary loudness (EBU R128 / BS.1770, shared meter);
  circular side-chain input meter.
- Side-chain EQ view (PEQ interaction model: double-click add, drag freq/gain, wheel Q, double-click node = off, right-click
  type / slope / placement Stereo-Mid-Side / delete, Shift = fine), toggled with "SC EQ".
- 14 knobs (double-click = type a value, Alt-click = default), style (with description), character + Post, oversampling,
  stereo mode, external SC, SC listen, auto release, auto gain, undo/redo (+ Cmd-Z), A/B/A>B, resizable. Snapshot tests.

## Phase C — DONE (side-chain EQ, stereo / M-S, external SC, lookahead, hold, auto release)
- Side-chain EQ verified: a 100 Hz tone that pumps a quiet 2 kHz tone by 21.9 dB is removed from the detector by a 48 dB/oct
  low cut or the brickwall (0.00 dB), a +24 dB bell at 2 kHz makes the quiet tone trigger (-18 dB), the all-pass leaves the
  detection unchanged (0.01 dB), a side-only cut leaves a mono signal's detection unchanged.
- Stereo modes: link 0 / 1 (quiet channel 0.00 / -21.6 dB), Mid/Side unlinked, Mid only, Side only, Mid>Side (loud mid ducks
  the side by 21.6 dB, mid untouched), Side>Mid — all exact. External side chain: loud key -21.6 dB, silent key 0.000 dB.
- Hold 100 ms freezes the release (0.00 dB recovered after 60 ms vs 4.3 dB without). Lookahead 5 ms: -19.6 dB in the 2 ms
  before a burst (0.00 dB without), latency = lookahead max.
- Auto release now learns the *program* crest factor while compressing (50 ms RMS vs 250 ms peak hold, 200 ms smoothing) and
  holds it during the release: 63 % recovery after sustained material 521 ms vs. 109 ms after percussive (release 200 ms).

## Phase D — DONE
- TTM as a real three-band (LR4, flat-sum) downward + upward compressor; all 14 styles active.
- Character: tube now an asymmetric exponential curve (H2 > H3 at every drive, verified), diode odd-dominant, bright with HF
  emphasis; DC blocker; drift. Oversampling 1-32x verified (aliasing -19 -> -101 dB at 4x; latency exact for all factors).
- THD+N report per style (1 kHz at -20/-10/0 dBFS) and per character pre/post at 1x / 4x; automation stress test.
- Calibration kit: `tools/press_render`, `tools/make_comp_testset.py`, `tools/compare_comp.py` (alignment incl. --ref-lag,
  gain change, 1 ms attack/release times, measured static curve, spectra), `docs/calibration_guide.md`. README.
