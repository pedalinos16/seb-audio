# Compare — behaviour targets
| # | target | test |
|---|---|---|
| C1 | files load (WAV/AIFF/FLAC; mp3/m4a via the system decoder on macOS), resampled to the session rate (−100 dB passband error on a 1 kHz tone 44.1 → 48 kHz) | [load] |
| C2 | Original / Reference switching crossfades (no clicks); reference plays only while the host plays | [ab] |
| C3 | Mirror follows the host position (+ align offset) sample-exactly; Free plays from the clicked position; loops wrap exactly | [transport] |
| C4 | Level match within ±0.1 LU in all three modes (single / all tracks) | [levelmatch] |
| C5 | automatic track align finds a known offset (±1 sample) between two versions of the same material | [align] |
| C6 | meters: peak / true peak / short-term / integrated for original and reference (shared BS.1770 meter) | [meters] |
| C7 | Level Line: a +6 dB high-shelf difference shows as ≈ +6 dB in the highs and ≈ 0 dB in the lows; Width: mono = 0, uncorrelated = wide; Punch: a compressed band reads lower crest | [analysis] |
| C8 | frequency solo band filters the output (both sources) | [solo] |
| C9 | state recalls references (paths), names, loops, level-match settings and gains, display settings | [state] |
