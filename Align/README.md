# Align

Vocal alignment: a dub recording (double, backing vocal, ADR) is time-aligned to a guide recording.
Status: DSP core `aligncore`, command line tool `align-cli`, the standalone app and the ARA 2 plug-in (time, pitch and
level alignment). The ARA plug-in is tested in the ARA SDK's test host on Linux; Logic Pro tests: `docs/logic_checklist.md`.

## App
![Align](docs/screenshot.png)

Load (or drop) a guide and any number of dubs (WAV, AIFF, FLAC) → **Process** aligns all new dubs in the background
(progress per dub, **Cancel** any time) → listen with **Monitor** (Guide · Dub · Aligned · Guide + Aligned; Bypass in the
header = hear the unaligned dub) → **Export** (selected) or **Export all** (`<dub>_aligned.wav`, 24-bit or 32-bit float,
guide length). The display overlays the guide (orange) and the dub (before / after), the lane below shows how far the dub
is shifted at every moment (ms); with pitch alignment on, a third lane shows the guide's and the dub's pitch (note scale). Changing a setting marks finished dubs "settings changed – press Process".
Undo / Redo and A / B in the header work on the settings.

## ARA plug-in (Logic Pro)
Insert Align on the guide track and set it to **GUIDE** (tracks with "guide" in the name start as guide), insert it on every
dub track (**DUB**) and optionally pick the guide track. Each dub region is aligned to the guide regions it overlaps in song
time, in the background, and plays back aligned; until then it plays unchanged. Moving regions, editing the guide, changing
the tempo or a setting re-aligns automatically. Settings are saved with the project.

## align-cli
```
align-cli --guide lead.wav [--out-dir DIR] [--flex 50] [--max-shift 250] [--transient 50] [--bits 24|32] double1.wav double2.wav
```
| option | range | default | meaning |
|---|---|---|---|
| `--flex` | 0–100 % | 50 % | Flexibility: low = only large timing errors are corrected, high = tight alignment |
| `--max-shift` | 10–1000 ms | 250 ms | no point of the dub moves further than this |
| `--transient` | 0–100 % | 50 % | Transient protection: consonant onsets keep their shape, the stretch goes into vowels and sustains |
| `--pitch` | off / contour / notes | off | Pitch alignment: Contour = note pitch and vibrato follow the guide; Notes = note pitch follows, the dub keeps its own vibrato |
| `--pitch-amount` | 0–100 % | 100 % | how far the pitch is moved towards the guide (formants are kept) |
| `--level` | 0–100 % | 0 % | Level match: follow the guide's loudness contour |

Output: `<dub>_aligned.wav`, same length and sample rate as the guide (dubs at other rates are resampled), all channels of
the dub rendered with the same warp. A JSON summary per dub goes to stdout. Both files are expected to start at the same
time; offsets larger than Max shift are not searched.

## How it works
Features every 5 ms (MFCC c1–c12 and deltas, spectral flux, onset strength; level independent) → voice activity
detection → dynamic time warping in a band of ±Max shift (coarse-to-fine for long files) → warp map (pauses follow the
guide linearly, smoothing and tolerance window from Flexibility, transient protection) → time-domain rendering that keeps
the voice untouched: the dub runs on as recorded while it stays within 12 ms of the map, and its offset changes only by
phase-matched splices, preferably in pauses, breaths and just before onsets (no stretching of the sound itself; with pitch
alignment on, the phase vocoder and pitch-synchronous shifting are used). Details: `core/AlignCore.h`; all tuning
constants: `core/AlignTuning.h`; calibration: `docs/calibration_guide.md`.

Behaviour targets: `docs/behavior_targets.md`; measured results: `docs/results.md`; listening examples:
`tools/listening/align/` (rendered locally by `tools/align/make_listening.py`, not committed).

## Manual sync points

The shift lane shows the shift actually played as a solid line (flat = the untouched original, a step = a short splice) and the computed target dashed. In the shift lane: double-click adds or removes a sync point, dragging a point up or down sets the shift of the dub at that moment (limited by Max shift). The alignment passes exactly through every point and fades out 400 ms beyond the first and last one.

## Transfer (without ARA)

In hosts without ARA (or hosts that run plug-ins outside their own process, where ARA is not available), insert Align on the guide track and on each dub track. The first Align instance becomes the GUIDE, every further one a DUB; you can switch with GUIDE / DUB. Then just play the song: every instance records what the host plays through it, at its position in the song, in any order and in as many passes as you like. Passages not played yet are hatched in the display. When you stop, the guide track shows its recording and every dub track aligns itself to it; from then on the dub track plays aligned. If you edit a region later, play that passage once: only that passage is aligned again, and the rest keeps playing aligned meanwhile. The guide window lists the dub tracks and their state; its knobs are greyed out, because every dub track aligns with its own settings; with several guide tracks, a dub chooses its guide under ALIGN TO GUIDE TRACK. EXPORT / DRAG ALIGNED saves the aligned dub as a WAV file (click) or drops it into the arrangement (drag); it starts at the project start. If a dub ends up shifted by an even, constant amount, Align points at a plug-in with latency before it; Align belongs in the first insert slot. CLEAR RECORDING makes a track start over. Recordings cover the first 10 minutes from the project start; memory is only used for the passages that were played. They are written as 24-bit WAV files to the application-data folder (`SebAudio/Align/transfer`, removed after 30 days) and restored when the project is opened. Sync points work here too.
