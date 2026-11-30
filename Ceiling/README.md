# Ceiling — mastering limiter (AU / VST3)

Part of **Seb Audio** (manufacturer "Seb Audio", code `SbAu`), plugin code `Cei1`. Built, tested and auval-validated with the
other plug-ins by the top-level `./build.sh`; release packages (AU + VST3) by `tools/release/package_macos.sh`.

![screenshot](docs/screenshot.png)

## How it works
Gain → (DC filter) → oversampling 1–32× (linear-phase half-band cascade) → per style: transient shaper / transient soft
clipper → **two-stage gain computer**: a slow stage (Attack, Release, program-dependent release; Release Link) and a fast
transient stage (Transient Link) that recovers quickly → **lookahead brickwall smoother** (sliding minimum + two moving
averages: never above what any sample needs) → back to the host rate → output level → **final brickwall** at the host rate
(sample peak, or true peak: 4× interpolation, 48 taps/phase, behind a 20 kHz linear-phase low-pass) → unity gain / audition
→ TPDF dither (16/24 bit; optimized, moderate (3-tap E-weighted), strong (9-tap F-weighted) noise shaping).
The core limits at 0 dBFS; Output Level scales afterwards (GR does not change with it; Unity Gain = −Gain).

## Styles (central tuning: `Source/dsp/CeilingTuning.h`)
Transparent · Punchy · Dynamic · Allround · Aggressive · Modern (default) · Bus · Safe — each a documented parameter set
(attack/release scaling, release adaptivity, slow/fast share, transient recovery, transient clipper, transient shaper,
minimum lookahead). Calibration against the reference: `docs/calibration_guide.md`, `tools/compare_limiter.py`.

## Metering
Output peak meters, gain-reduction meter with hold, scrolling input/output/GR display with peak-GR labels (fast / slow /
very slow / off), loudness per ITU-R BS.1770-4 / EBU R128 / ATSC A/85: momentary, short-term, integrated, loudness range,
true peak, max momentary; scales LUFS, EBU +9, EBU +18, K-12, K-14, K-20. Compact layout, undo/redo, A/B.

## Verified (ceiling_tests, ceiling_state_tests)
- Brickwall: 8 styles × noise bursts / drums / full mix × 1×/4×: output peak exactly −1.000000 dBFS at ceiling −1.
- True peak on: ≤ −1.017 dBTP (independent ideal 4× FFT interpolation) for all tested styles, materials, 1×/2×/4×.
- Transparent below the ceiling (null −600 dB; −121 dB in true-peak mode on 19 kHz-limited material).
- Latency exact for 1–32×, lookahead 0/1/5 ms, true peak on/off (72 samples at 1 ms / 1×; 238 at 32× + true peak).
- Loudness: EBU Tech 3341 cases 1–5, 9 within 0.03 LU (44.1/48/96 kHz); Tech 3342 LRA cases exact; true-peak test sine
  −5.93 dBTP (expected −6.02, tolerance −0.4/+0.2).
- Dither: on the 16-bit grid, TPDF error variance 0.250 LSB²; shaped spectra follow |NTF|² within 0.4 dB.
- Unity gain and audition exact; two stages, linking, fast automation.
- THD+N report per style (1 kHz clean in every style, < −108 dB; 50 Hz from −61 dB (Safe) to −33 dB (Aggressive) at 1 dB GR).
- CPU at 48 kHz stereo (one x86 cloud core): 2.5 % (1×) … 22 % (32×).
