# Align listening examples

Material: VCTK (speakers p225 / p228, CC BY 4.0, CSTR University of Edinburgh) and LibriSpeech (CC BY 4.0); see
`tools/align/SOURCES.md`. The FLAC files are **not committed** (no audio in the repository): render them locally with
`python3 tools/align/fetch_align_corpus.py` (once) and `python3 tools/align/make_listening.py` (after building `align-cli`). `mix_*` files are stereo: guide left, dub right.

## Two speakers, same sentence (VCTK 008)

| file | content |
|---|---|
| takes_vctk008__guide_p225 | guide |
| takes_vctk008__dub_p228_before | dub, unaligned |
| takes_vctk008__mix_before | guide L / dub R, unaligned |
| takes_vctk008__aligned_flex20 | dub aligned, Flexibility 20 %, Max shift 1000 ms |
| takes_vctk008__mix_after_flex20 | guide L / aligned dub R |
| takes_vctk008__aligned_flex50 | dub aligned, Flexibility 50 %, Max shift 1000 ms |
| takes_vctk008__mix_after_flex50 | guide L / aligned dub R |
| takes_vctk008__aligned_flex100 | dub aligned, Flexibility 100 %, Max shift 1000 ms |
| takes_vctk008__mix_after_flex100 | guide L / aligned dub R |
| takes_vctk008__aligned_pitch_level | aligned + pitch alignment (Contour, 100 %) + level match 100 % |
| takes_vctk008__mix_after_pitch_level | guide L / that result R |

## Known random warp (LibriSpeech 3436-172162-0000)

Dub = guide with a random time warp of up to ±80 ms, -13 cents and −6 dB.

| file | content |
|---|---|
| knownwarp_libri_m1__guide | guide |
| knownwarp_libri_m1__dub_before | dub, unaligned |
| knownwarp_libri_m1__aligned_flex70 | aligned, Flexibility 70 % |
| knownwarp_libri_m1__mix_before / _after | guide L / dub R |

## Pitch shifting: old phase vocoder vs. new PSOLA (VCTK 008, p225)

The same time-varying shift (3 Hz, ±60 cents) applied with the old phase-vocoder peak shifting and with the new
PSOLA (pitch-synchronous overlap-add, used since 2026-12-02).

| file | content |
|---|---|
| pitchshift_vctk008__original | unprocessed |
| pitchshift_vctk008__phase_vocoder_old | old method (sounded phasey / robotic) |
| pitchshift_vctk008__psola_new | new method |
