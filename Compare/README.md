# Compare — reference-track comparison (AU / VST3)

Part of **Seb Audio** (manufacturer "Seb Audio", code `SbAu`), plugin code `Cmp1` (Compare) and `CmpS` (CompareSend`. Built, tested and auval-validated with the
other plug-ins by the top-level `./build.sh`; release packages (AU + VST3) by `tools/release/package_macos.sh`.

![screenshot](docs/screenshot.png)

## Use
1. Put **Compare** on the master bus after your metering, before any speaker / headphone correction.
2. Drop up to **12** reference files onto the waveform (or click "+ Add reference tracks"). WAV / AIFF / FLAC; MP3 / M4A
   through the macOS decoder. Files are resampled to the session rate; changing the session rate reloads them.
3. **ORIGINAL / REFERENCE** (or the left-arrow key) switches with a 20 ms crossfade. The reference plays while the host plays.
4. **FREE**: click the waveform to jump, drag to create loops (snapped to the host's tempo grid), click inside a loop to (de)activate
   it, drag its edges, x deletes. **MIRROR**: the reference follows the host's play position (for other versions of the same song).
5. **LEVEL MATCH** (on by default): Match to Original / Match to Quietest / All to −14 LUFS, single or all tracks. Gains show on
   the slider; moving the slider by hand turns matching off (double-click = 0 dB). Turn it off before bouncing with the last
   two modes — they change the original's level.
6. **TRACK ALIGN**: automatic (selected / all) finds where your original sits inside a reference that is another version of
   the same song (play the original for a few seconds first), or set it by hand with the sample slider (+ MIX to hear both).
7. **analysis display**: the white **level line** shows how to EQ your original to get the reference's tonal balance (boost where
   it is above 0 dB; or "EQ difference" in settings), the blue shape the **stereo width** of what you hear, the **punch dots** how
   compressed each octave is compared to the reference (closer to 0 dB = your original is more compressed there). Hover for
   values, Ctrl/Cmd-click to freeze a snapshot of the line, click to **solo** a frequency band (click inside = on/off, drag edges,
   x deletes). Refresh: 3 s / 10 s / integrated (RESET clears).
8. **CompareSend**: put it *before* a plugin chain and Compare *after* it — the "REFERENCE SEND" tab then A/Bs before vs. after,
   with level match, align, meters and the analysis display. (Alternatively route any bus to Compare's side-chain input.)

## Verified (compare_tests, compare_state_tests)
Resampling −104 dB error / −113 dB alias rejection, track loudness, Mirror and loops sample-exact, A/B click-free, silent while
stopped, level match within 0.01 LU in all modes, track align exact (score 0.994 vs 0.009 for an unrelated track), solo band,
Analysis (flat line for identical spectra, +6 dB shelf read as 5.96 dB, width mono 0 / uncorrelated 0.49, punch sign in every
band), live analysis in the plugin, send ring hand-over bit-exact, state recall (paths, names, gains, align, loops), GUI snapshot.
