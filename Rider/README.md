# Rider — automatic vocal leveler (AU / VST3)

Part of **Seb Audio** (manufacturer "Seb Audio", code `SbAu`), plugin code `Rdr1`. Built, tested and auval-validated with the
other plug-ins by the top-level `./build.sh`; release packages (AU + VST3) by `tools/release/package_macos.sh`.

![screenshot](docs/screenshot.png)

## Use
1. Insert on the vocal track. Optional: route the instrumental bus to the plugin's **side-chain** ("Music") input.
2. **Vocal Sensitivity** first (vocal LED lights only on words, not on breaths / spill), then **Target**, then **Music
   Sensitivity**. **Range Min / Max** limit the fader. **Slow / Fast** sets detection and riding speed.
3. **Write**: arm the track for automation write in Logic and play — the ride is recorded on the "Rider Fader" lane.
   **Read**: the fader follows that automation (edit it in Logic). **Off**: rides live without writing.
4. Grab the big fader to override by hand; riding resumes on release (in Write mode your move is recorded).

## How it works (`Source/dsp/RiderTuning.h`)
K-weighted detector (Slow 300 ms / Fast 80 ms); the vocal counts as present above target − 18 dB − Vocal Sensitivity (with a
hang time) and while a fast 20 ms detector is within 6 dB of it (so phrase tails are not ridden up); ride = target − level
within the range, rate-limited (30 / 90 dB/s) and smoothed (400 / 100 ms), held in pauses. Music: target + amount × (400 ms
music level − 30 s song average), amount = (Music Sensitivity + 12) / 24. Zero latency, optional lookahead (0–50 ms).

## Verified (rider_tests, rider_state_tests)
Target hit within 0.05 dB (−30 … −12 LUFS input), range respected, noise floor after a phrase not ridden up, Slow 640 ms vs
Fast 170 ms (63 %), music +6 dB → vocal +2.1 / +4.3 dB (sens 0 / +12), Read exact, ride speed limited, latency exact,
Write mode records exactly one gesture with the ride values (host spy), state round trip, GUI snapshot.
