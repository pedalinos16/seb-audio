# Behaviour targets for Bands (automated tests)

| ID | Target | Test |
|---|---|---|
| B1 | Dynamic Phase, no gain change: output = input, null ≤ −120 dB, latency 0 (no lookahead, 1×). | `[null]` |
| B2 | Static curves (compress, limit, expand, gate, upward) for steady sines inside a band match theory ±0.2 dB, incl. ratio, knee, range. | `[static]` |
| B3 | Band isolation: band 2–4 kHz (24 dB/oct) at −10 dB changes a 200 Hz tone < 0.1 dB. | `[isolation]` |
| B4 | Separate trigger range: detect 100 Hz, process 5 kHz. | `[trigger]` |
| B5 | Lookahead: reduction starts before the onset; latency = max band lookahead (Dynamic/Minimum, 1×). | `[lookahead]` |
| B6 | Fast modulation of all parameters: finite, bounded, no clicks. | `[mod]` |
| B7 | Linear Phase at 0 dB: null vs delayed input ≤ −100 dB, exact latency. | `[linear]` (phase C) |
| B8 | Minimum Phase: magnitude-flat sum within 0.05 dB. | `[minimum]` (phase C) |
| B9 | Sidechain, M/S, stereo link, oversampling 1/2/4×, mix 0–200 %. | `[d]` (phase D) |
| B10 | CPU at 48 kHz with 6 bands per mode. | `bands_bench` |
