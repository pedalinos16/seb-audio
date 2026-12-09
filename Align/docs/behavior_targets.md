# Behaviour targets for Align

[R] from research on the reference, [S] from the user's spec, [A] assumption. "Test" names the automated check:
`[tag]` = Catch2 test in `Align/tests`, `verify:<case>` = `tools/align/verify_align.py` on the downloaded corpus.

## Phase A – time alignment (aligncore, align-cli)
| ID | Target | Origin | Test |
|---|---|---|---|
| A1 | Identity: dub = guide → map is the identity (median \|offset\| < 1 ms) and the render nulls against the input (≤ −60 dB). | [S] | `[identity]` |
| A2 | Stretcher transparency: rate 1 everywhere → output = input (≤ −80 dB, PV with phase locking is exact at rate 1). | [A] | `[stretch]` |
| A3 | Stretcher follows any monotonic map: a click train rendered through a known map lands within 1 ms of the predicted times. | [S] | `[stretch]` |
| A4 | Known warp (±80 ms random warp, slight pitch offset, level −6 dB): residual timing error vs. ground truth < 10 ms median, < 25 ms 95th percentile (voiced guide frames). | [S] | `[knownwarp]` (synthetic), `verify:knownwarp` (speech) |
| A5 | Different takes (two speakers, same text): onsets aligned within 20 ms median (onsets matched within 60 ms; also reported before alignment). | [S] | `verify:takes` |
| A6 | Level robustness: the map for a dub at −20 dB equals the map at 0 dB within 2 ms median. | [S] | `[level]` |
| A7 | Max shift is a hard limit: \|dub time − guide time\| ≤ Max shift everywhere. | [S][R] 10–150 ms in the reference | `[maxshift]` |
| A8 | Flexibility: lower Flexibility → smaller corrections of small errors (mean \|correction\| monotonic in Flexibility); at 0 % offsets < tolerance are left (nearly) untouched. | [S][R] tolerance window 200→0 ms | `[flex]` |
| A9 | Silence: in guide pauses the map is linear (constant rate) – no noise-to-noise alignment; pause lengths follow the guide. | [S][R] gaps are left alone | `[silence]` |
| A10 | Transient protection: local stretch rate within 30 ms after a guide onset is closer to 1 with protection 100 % than 0 %, and onsets stay aligned (A4 still met). | [S] | `[transient]` |
| A11 | Multiscale DTW agrees with full-band DTW within 5 ms median. | [S] | `[multiscale]` |
| A12 | Artifacts: spectral distortion between stretched and original segments (log-spectral distance of 40 mel bands, frames at corresponding positions) reported; target < 2 dB median for rates 0.8–1.25 [A]; full-resolution LSD reported with its floor (original shifted 2.5 ms). | [S] | `verify:distortion` |
| A13 | Performance: 3-minute mono vocal processed in < 10 s on Apple Silicon [A] (Linux CI figure reported). | [S] | `verify:perf` |
| A14 | Multichannel: stereo dub → both channels rendered with the same map (inter-channel timing identical). | [A] | `[stereo]` |

## Phase B – app (GUI)
| ID | Target | Origin | Test |
|---|---|---|---|
| B1 | Every parameter formatted with unit, no raw floats / scientific notation, near-zero → 0; tested at min, max, default, near-zero. | [S] | `[format]` |
| B2 | Inactive controls greyed out (Process without guide/dubs or with nothing to do, Export without results, Cancel when idle, After / Aligned monitor without results; pitch controls when pitch alignment off). | [S] | `[gui]` (align_app_tests) |
| B3 | Analysis/render on a background thread with progress and cancel (cancel < 1.5 s); audio callback allocation- and lock-free (immutable PlaySet behind a hazard pointer). | [S] | `[job]`, `[player]` (align_app_tests) |
| B4 | Batch: one guide, N dubs → N aligned files, guide analysed once; unchanged settings are not re-processed, changed settings mark results stale. | [S][R] process groups | `[batch]` (align_app_tests) |
| B5 | Session state (parameters, guide and dub files, UI state) survives save / restore. | [A] | `[state]` (align_app_tests) |

## Phase C – pitch and level
| ID | Target | Origin | Test |
|---|---|---|---|
| C1 | Pitch amount 100 %: dub contour within 10 cents median of the guide in voiced regions. | [S] | `[pitch]` (synthetic singing), `verify:pitch` (speech, reported) |
| C2 | Keep vibrato on: dub vibrato depth preserved within 20 % while the note pitch follows the guide. | [S][R] details matching | `[vibrato]` |
| C3 | Pitch amount 0 %: pitch untouched (contour change < 1 cent median). | [A] | `[pitch]` |
| C4 | Formants preserved: average LPC envelope (300 Hz–4 kHz) of singing shifted ±3 semitones within 2 dB of the original [A]. | [S] | `[formant]` |
| C6 | Pitch tracker: median error < 5 cents, voiced recall > 90 % on synthetic singing with vibrato. | [A] | `[pitchtrack]` |
| C5 | Level match 100 %: short-term loudness contour of the dub within 1 dB of the guide in voiced regions; 0 % → unchanged. | [S] | `[levelmatch]`, `verify:level` |

## Phase D – ARA plug-in (needs the user's Mac)
| ID | Target | Origin | Test |
|---|---|---|---|
| D0 | Loads in an ARA 2 host (SDK test host, Linux VST3): generic model-update, cloning, archiving and rendering cases pass; guide/dub scenario: rendered dub aligned to the guide in song time (residual < 10 ms), re-aligned after moving the region. | [A] | `tools/align/ara_testhost.sh` |
| D1 | Loads as ARA 2 plug-in in Logic Pro (Apple Silicon), passes auval. | [S] | `build.sh` + `Align/docs/logic_checklist.md` |
| D2 | Survives project save/reload, region moves, tempo changes, undo; result stays in sync. | [S] | `Align/docs/logic_checklist.md` (on the Mac) |
