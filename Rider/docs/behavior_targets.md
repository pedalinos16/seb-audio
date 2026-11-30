# Rider — behaviour targets
| # | target | test |
|---|---|---|
| R1 | steady vocal-like signal is ridden to the target (output K-weighted level within 0.5 dB) | [target] |
| R2 | rider gain stays within Range Min / Max | [range] |
| R3 | below the vocal detector (pauses, noise floor, breaths) the fader holds — it never rides noise up | [detect] |
| R4 | Fast reacts clearly faster than Slow (63 % times measured) | [speed] |
| R5 | music side chain: music +6 dB over its long-term level raises the vocal by sens-scaled amount | [music] |
| R6 | Read mode follows the rider-fader parameter exactly; Write mode publishes the ride for the host | [automation] |
| R7 | no clicks: gain slope limited; transparent at 0 dB; latency = lookahead, exact | [smooth] [latency] |
