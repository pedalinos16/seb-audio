# Press — behaviour targets
| # | target | test |
|---|---|---|
| P1 | static transfer (threshold, ratio, knee, range, upward) within 0.2 dB of theory for steady sines, every static style | press_tests [static] |
| P2 | step responses (+10 / -10 dB) per style: attack / release times and curve shapes measured and checked against targets | [ballistics] |
| P3 | hold delays the release; lookahead starts reduction before the transient; auto release faster on percussive, slower on sustained material | [hold] [lookahead] [autorelease] |
| P4 | stereo link, M/S, Mid-only, Side-only, M>S, S>M; side-chain EQ shapes the detector; external side chain | [stereo] [sceq] [sidechain] |
| P5 | THD vs level per style and character mode, with/without oversampling (report) | [thd] |
| P6 | no clicks / instability under fast automation; latency per setting exact; CPU at 48 kHz | [mod] [latency] tools/press_bench |
| P7 | null: below threshold with no character the compressor is transparent | [transparent] |
