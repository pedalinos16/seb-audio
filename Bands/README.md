# Bands — multiband dynamics (AU / VST3)

Part of **Seb Audio** (manufacturer "Seb Audio", code `SbAu`), plugin code `Bnd1`. Built, tested and auval-validated with the
other plug-ins by the top-level `./build.sh`; release packages (AU + VST3) by `tools/release/package_macos.sh`.

![screenshot](docs/screenshot.png)

## Bands
Up to 6 bands placed **anywhere** (gaps stay untouched, overlaps multiply). A band edge at ≤ 20 Hz / ≥ 20 kHz is "open".
Per band: mode **Compress / Limit / Expand / Gate / Upward**, threshold (dBFS, sine peak), ratio, range, knee,
attack, release (frequency dependent: faster in the highs, slower in the lows; program dependent: slower after sustained
gain change), lookahead 0–20 ms, output gain, stereo link, Stereo / Mid / Side, edge slope 6–48 dB/oct,
**separate trigger range** (detect in one range, process another), external **side chain**, solo / mute / bypass.

## Processing modes
| mode | how | latency |
|---|---|---|
| **Dynamic Phase** (default) | each band = high shelf (+G) at the low edge × high shelf (−G) at the high edge (analog-matched, order = slope/6); identity at 0 dB, only regions with gain change get phase shift | 0 |
| **Linear Phase** | complementary linear-phase low-pass per edge (−6 dB at the edge, LP + HP = 1), partitioned FFT convolution; regions telescope back to the input → perfect reconstruction | 2560 @ 44.1/48 kHz |
| **Minimum Phase** | Linkwitz-Riley 3-way split per band (LR2 / LR4 / LR8 by slope) with allpass compensation → magnitude-flat sum | 0 |

Plus lookahead, plus oversampling 2× / 4× (linear-phase half-band, 69 / 76 samples at 48 kHz). Latency is always reported
exactly to the host. Mix 0–200 %, output gain, soft bypass, 64-bit processing.

## Display
Drag a band sideways = move, drag its edges = resize (snaps to neighbouring edges), up/down = threshold (Alt: only
threshold, Shift: fine). Wheel = range, Cmd/Ctrl+wheel = ratio. Double-click empty space = new band, double-click a band =
bypass, right-click = menu, Delete/Backspace = remove the selected band. Coloured fills show the **live** gain change of
each band (the real response of the active mode), the white line the total; the short bar is the band's detection level
against its threshold. Hovering a band shows a floating card next to its threshold handle (band, mode, range, threshold,
ratio, range, live gain change; S / M / BYP buttons). Analyzer pre (filled) / post (line) / off, Freeze. Double-click any knob to type a value,
Alt-click resets, Shift+drag = fine; rest the mouse on a control for its help text. Undo/redo (Cmd-Z / Shift-Cmd-Z), A/B.

## Verified (bands_tests, bands_state_tests)
- Dynamic Phase null without gain change: −290 dB (44.1/48/96 kHz); Linear Phase null −317 dB with exact latency.
- Minimum Phase sum flat to 0.0000 dB (slopes 6–48); oversampling flat to 0.0002 dB, impulse peak exactly at the
  reported latency.
- Static curves (all 5 modes, knee, range) within 0.06 dB of theory; also in Linear/Minimum Phase and at 2×/4×.
- Band isolation: 2–4 kHz band at 10 dB GR, 24 dB/oct → 200 Hz tone changes < 0.001 dB (all modes).
- Separate trigger: 100 Hz kick reduces a 5 kHz band by 8.4 dB; 100 Hz itself unchanged.
- Lookahead 10 ms: −20 dB already in the 3 ms before the onset; latency 480 samples.
- Side chain, Mid/Side, stereo link, mix 0/100/200 % (exact), display curve vs. processed signal ≤ 0.05 dB.
- Fast parameter modulation, processing-mode and oversampling switching: finite, bounded.

CPU (6 bands, stereo, 48 kHz, one x86 cloud core; Apple Silicon is faster): Dynamic 5.6 %, Linear 7 %, Minimum 5.7 %
at 1×; roughly ×2.2 per oversampling step.
