# Mixing Assist (Equal, Press, Ceiling, Bands, Calm)

Rule-based EQ starting points for one track. No machine learning: the result depends only on the measured
spectrum, the chosen source type and the fixed rules below. Code: `Source/assist/MixAssist.{h,cpp}` (analysis,
plain C++), `Source/gui/AssistPanel.{h,cpp}` (panel), ghost bands in `Source/gui/EqCurveView.cpp`.
Tests: `tests/AssistTests.cpp` (`peq_assist_tests`, synthetic signals), `tools/assist/eval_real.py` (real recordings, see
"Validation"), `tools/assist/vocal_profiles.py` (vocal profile derivation, see "Profiles") and the GUI case in
`tests/StateTests.cpp` (`PEQ_ASSIST_SNAPSHOT=<png>` writes a screenshot).

## Use

1. **ASSIST** in the status bar opens the panel to the right of the graph (the editor widens to 1040 px if needed).
2. Choose the source type: Lead Vocal (male / female), Backing Vocals, Speech / Podcast, Acoustic Guitar,
   Electric Guitar, Bass, Kick, Snare, Drum Overheads, Piano, Synth Pad, Full Mix.
3. Start playback and click **LEARN**. Equal listens to ~12 s of the *input* (before the EQ). Silence is skipped,
   so it can run during normal playback. Click again (STOP) to finish early (from 6 s on).
4. Up to six proposals appear in the list and as dashed, numbered "ghost" bands in the graph. Hovering a row
   highlights its ghost; the full reason is also in the hover help.
5. **ADD** turns a proposal into a normal band (one undo step); **ADD ALL** adds the rest at once.
   Changing the source type re-evaluates the same recording instantly. **CLEAR** forgets the proposals.

The learned data lives in the editor: closing the plug-in window forgets it (the bands you added stay).
The panel state (open, source type) is saved with the plug-in (uiState `assistOpen`, `assistSource`).

## Analysis

- **Spectrum:** FFT 8192 (16384 above 64 kHz), Hann, 50 % overlap, mono sum of the input. Power per
  1/24-octave band, multiplied by the band centre so that pink noise reads flat (profiles are relative to pink).
- **Gate:** frames below -60 dBFS are not counted; for the average only frames within 30 dB of the loudest frame.
- **Pitch:** autocorrelation (inverse FFT of the power spectrum), 50 - 1000 Hz, voiced when r > 0.5, shortest lag
  within 90 % of the best (avoids octave-down errors). 10th percentile = "lowest note", median for harmonics.
- **Profile fit:** the profile (10 anchor values, 31.5 Hz - 16 kHz, log-interpolated) is shifted by the median
  difference to the 1-octave-smoothed spectrum on 100 Hz - 10 kHz. `D(f)` = smoothed spectrum - shifted profile.
  The median |D| is the *mismatch*; above 6 dB the panel asks whether the source type is right.

## Rules (in this order; at most six results, low cut first, then by severity)

| Rule | Condition | Proposal |
|---|---|---|
| Low cut | profile has a corner, energy below it > -45 dB of the total | Low Cut 12 dB/oct at 0.75 x lowest note (pitched) clamped to 30 Hz ... profile corner, else the profile corner |
| Resonance | peak >= 6 dB over the running median of the spectrum (+-1 octave; a narrow peak cannot lift a median), 120 Hz (or 1.5 x low cut) - 10 kHz, -3 dB width <= 1/2 octave, present in >= 75 % of ~2 s segments. Skipped: harmonics of a steady pitch (IQR < 3 %); for voices everything below 2.5 x the median pitch (fundamental); for tonal sources (guitars, bass, piano, pad, full mix) peaks within +-20 cent of an equal-tempered note (A = 440 Hz: those are the music); for kick / snare everything below 400 Hz (the drum's tone); for **singing** that stays on the semitone grid (the pitch track clusters on semitones, strength >= 0.35; measured: singing 0.25 - 0.79, speech 0.06 - 0.23), peaks within +-25 cent of a semitone (with the singer's overall tuning) and peaks within +-15 cent of the 7th ... 15th harmonic of a pitch class sung >= 15 % of the time: a melody in a key comes back to the same notes and chords, so their harmonics look persistent - they are the music | Bell, gain -0.65 x excess (max -6 dB, full mix -4 dB), Q from the -3 dB width (3 ... 10); max two, ranked x1.3 for 1 - 5 kHz, x0.8 below 250 Hz |
| Muddy | `D` >= +3 dB in 150 - 450 Hz | Bell Q 1.0, -0.5 x D (max -5 dB, full mix -4 dB; the same for Boxy, Harsh, Sibilance) |
| Boxy | `D` >= +3 dB in 450 - 1100 Hz | Bell Q 1.3 |
| Harsh | `D` >= +2.5 dB in 2 - 5 kHz | Bell Q 1.4 |
| Presence | `D` <= -4 dB in 2 - 5 kHz | Bell Q 0.9, +0.5 x \|D\| (max +3 dB) |
| Sibilance / Fizzy | `D` >= +3 dB in 5 - 10 kHz | Bell Q 2.0; for vocals the text points to a de-esser (Ess) |
| Air / Too bright | mean `D` over 10 - 16 kHz <= -6 dB (profiles that want air) or >= +5 dB | High Shelf 10 kHz, +0.4 x \|D\| (max +3 dB) / -0.5 x D (max -4 dB) |

Region cuts need either a **local bump** (D >= threshold and Dl >= 2 dB, where Dl = D minus a straight line fitted to
D 0.75 - 2 octaves to either side, so an overall tilt of the recording cancels and the bump does not lift its own
reference) or a **clear excess** (D >= threshold + 1.5 dB). Presence boosts need a local dip (Dl <= -2 dB) as well.
Regions above the recording's bandwidth are skipped; the Air / Too bright rule only runs when the recording reaches
15 kHz (16 kHz speech has no top octave). Region proposals are centred on the local extreme of the 1/3-octave curve
and skipped when a resonance lies within 1/3 octave. All gains are deliberately conservative: a starting point.

**Checked on real singing (2.2 -> now).** On four a cappella recordings the 2.2 rules proposed up to three narrow cuts of
-6 ... -8 dB at Q 8 - 12 on the sung notes themselves (e.g. 277 / 329 / 440 Hz = C#4 / E4 / A4 of a song in A major); now
none - only broad cuts (at most -5 dB). On the librosa corpus check (`tools/assist/eval_real.py --only librosa`) the
detection of added problems is unchanged (23 / 37); one speech case ("mud" added at 300 Hz, already proposed at the wrong
place, 160 Hz) moves below the 1 dB "right direction" margin because the cut is smaller. In a melody a narrow room
resonance cannot be told from note harmonics on the semitone grid (a voice has energy only on its harmonics); the lifted
range still gets a broad cut (unit test). Narrow resonances are still found in speech and in gliding or unpitched material.

## Profiles

Expected level per 1/24-octave band (dB, pink noise = 0 slope) at 31.5 / 63 / 125 / 250 / 500 / 1k / 2k / 4k /
8k / 16k Hz, plus low-cut corner. Only the shape matters (the overall offset is fitted).

**Vocal profiles** (Lead Vocal male / female, Backing Vocals): measured, the median of real a cappella tracks from
ccMixter (CC BY / CC0, fetched by `tools/assist/fetch_ccmixter.py`, never committed): **10 male, 10 female and 5 backing
a cappellas ("derive" half), median**. *Source note:* ccMixter's robots.txt asks automated clients to stay off `/api/` (found
later by the Reveal session); the 49 tracks were fetched through that API before this was known. Only the derived numbers are in
the repository (no audio). The fetch script is not part of the public repository. Method (`tools/assist/vocal_profiles.py`): the gated LTAS of each track
(`peq_assist_cli --ltas`, exactly the plug-in's analysis), 1-octave smoothed as in the analysis, is fitted with the
profile model (10 anchors, linear in log frequency) by least squares and referred to its own median over
100 Hz - 10 kHz; per anchor the median over the tracks, 0 dB at the highest anchor. Tracks whose mp3 low-pass ends
below 17 kHz do not vote for the 16 kHz anchor (male 6, female 7, backing 3 votes). The tracks are split *by artist*
into a derive half and a check half (no artist in both); the check half is used only for validation.

Spread between the tracks (interquartile range per anchor, dB) - what is "normal" for finished vocals:

| Source | 31.5 | 63 | 125 | 250 | 500 | 1k | 2k | 4k | 8k | 16k |
|---|---|---|---|---|---|---|---|---|---|---|
| Lead Vocal (male), median | -27 | -19 | -4 | 0 | -2 | -5 | -10 | -11 | -13 | -20 |
| IQR | 17 | 22 | 12 | 7 | 4 | 4 | 4 | 5 | 8 | 9 |
| Lead Vocal (female), median | -37 | -39 | -26 | -3 | 0 | -1 | -9 | -15 | -19 | -27 |
| IQR | 25 | 11 | 20 | 6 | 7 | 6 | 4 | 7 | 3 | 7 |
| Backing Vocals, median | -30 | -27 | -23 | -3 | 0 | -2 | -8 | -13 | -21 | -22 |
| IQR (5 tracks only) | 4 | 4 | 7 | 11 | 2 | 12 | 6 | 2 | 3 | 0 |

- The measured vocals are clearly **darker above 1 kHz** than the old hand-written profiles (male 1 k -> 4 kHz: -6 dB
  instead of -5; 250 Hz -> 2 kHz: -10 instead of -4), consistently in both halves. ccMixter a cappellas are what the
  artists uploaded: partly dry, partly with their effects, few with a full mix treatment; a vocal after a mix
  engineer's EQ may well be brighter. The profiles now describe real recorded vocals, not an ideal.
- Below 125 Hz the spread is huge (12 - 25 dB): many uploads are already high-passed. Those anchors only shape `D`
  below 100 Hz (flank reference of "Muddy"); the low cut follows the measured lowest note (median 10th-percentile
  pitch: male 126 Hz, female 244 Hz, backing 217 Hz, so the corners 90 / 140 / 150 Hz stay).
- Backing vocals: only 12 usable CC BY tracks on ccMixter (5 derive / 7 check); that profile is the least certain.

Before (hand-written): male -30 -14 -3 0 0 -2 -4 -7 -12 -22; female -34 -24 -10 -2 0 -1 -3 -6 -11 -20;
backing -36 -24 -10 -3 0 -2 -4 -7 -12 -22.

**Thresholds** (checked on the derive half only, `vocal_profiles.py --sweep`; a linear EQ problem is added to the
measured LTAS as its exact magnitude response): the interquartile ranges of 3 - 7 dB between 250 Hz and 4 kHz are
larger than the region thresholds (2.5 - 3 dB), which is why even finished vocals get about 1.6 broad proposals each.
But every variant that lowers that (cutAt +0.5 ... +1.5 dB, kLocalBumpDb 1.5 ... 2.5, kClearExcessDb 1 ... 3) loses hits
on +6 dB mud / harsh problems at the same rate (current: 1.64 broad cuts per clean track, 74 % hits; +1 dB: 1.36, 62 %);
none is clearly better, so **cutAt / boostAt, kLocalBumpDb, kClearExcessDb are unchanged**. Air (-5 dB) fires on 20 %
of the clean tracks; -7 dB would save 2 of 25 and lose 3 of 25 hits: unchanged. kResonanceDb: on the clean tracks 1.6
"resonances" per track (median excess 9 dB, mostly far above 6 dB), so a higher threshold would hardly change them:
unchanged. Many of these peaks sit on note pitches (a song stays in one key), but 23 of 39 is not significantly more
than the 50 % that the 1/24-octave band grid gives by chance (band centres lie alternately 1 and 49 cents from a note).

The other profiles are engineering starting values written for this feature (typical tonal balance of each source
after a usual mix treatment), **not** measured from any particular recording.

| Source | Shape (dB) | Low cut |
|---|---|---|
| Lead Vocal (male) | -27 -19 -4 0 -2 -5 -10 -11 -13 -20 (measured) | 90 Hz, follows pitch |
| Lead Vocal (female) | -37 -39 -26 -3 0 -1 -9 -15 -19 -27 (measured) | 140 Hz, follows pitch |
| Backing Vocals | -30 -27 -23 -3 0 -2 -8 -13 -21 -22 (measured) | 150 Hz, follows pitch |
| Speech / Podcast | -30 -14 -2 0 -1 -4 -7 -10 -15 -26 | 80 Hz, follows pitch |
| Acoustic Guitar | -30 -12 -2 0 -2 -4 -5 -7 -11 -20 | 80 Hz |
| Electric Guitar | -30 -10 -2 0 0 -1 -3 -9 -20 -35 | 80 Hz |
| Bass | -6 0 0 -4 -9 -13 -16 -20 -26 -36 | 30 Hz, follows pitch |
| Kick | -6 0 -2 -8 -12 -14 -13 -13 -18 -28 | 25 Hz |
| Snare | -28 -14 -2 0 -2 -5 -7 -9 -12 -20 | 70 Hz |
| Drum Overheads | -22 -12 -6 -4 -3 -3 -3 -3 -4 -8 | 60 Hz |
| Piano | -14 -4 0 0 -2 -5 -8 -12 -17 -26 | 30 Hz |
| Synth Pad | -14 -6 -2 0 -1 -3 -6 -10 -15 -24 | 40 Hz |
| Full Mix | -4 0 0 -1 -3 -5 -7 -10 -14 -22 | none |

## Tests (Linux, `build/peq_assist_tests`, < 1 s)

Silence is not counted; pink noise reads flat (< 3 dB spread 200 Hz - 15 kHz); a +12 dB / Q 12 peak at 3.15 kHz
in pink noise is found as Resonance within 1/12 octave with Q >= 4; a +8 dB / Q 1 bump at 280 Hz is "Muddy"
(cut between -2 and -6 dB); plain pink noise with a near-flat profile gives no broad cuts; a sung tone gliding
110 - 220 Hz gives a low cut at 70 - 90 Hz and no harmonic "resonances"; a +10 dB / Q 10 resonance at 1.1 kHz in
that sung tone is found; the same kind of peak during only the first 3 s of 14 s is not; every profile returns
at most six finite proposals within -8 ... +4 dB. GUI test: panel visible, proposals listed, ADD creates a band.

## Validation on real recordings

`tools/assist/eval_real.py` (needs `build/peq_assist_cli`, numpy, scipy, soundfile, ffmpeg; audio is fetched by script into
`~/.cache/sebaudio-assist`, never into the repository) analyses two corpora, each clean and with one controlled problem
added (+6 dB mud at 300 Hz, +9 dB / Q 8 resonance at 2.56 kHz, +6 dB harsh at 3.5 kHz, 40 Hz rumble, -9 dB high shelf):

1. librosa example data (CC BY): three read-speech recordings (two male, one female), a song with a female singer, two
   full mixes and a snare.
2. ccMixter a cappellas (CC BY / CC0, `tools/assist/fetch_ccmixter.py`), **check half only** (the derive half set the
   vocal profiles): 10 male, 7 female, 7 backing tracks, up to 60 s from the first note, scored with the matching vocal
   profile.

Report with every run and the attribution of all tracks: [assist_validation.md](assist_validation.md).

| state | corpus | detected at the right place | moved in the right direction | broad proposals on clean | median mismatch (clean) |
|---|---|---|---|---|---|
| first version | librosa | 28 / 50 (56 %) | - | 2.2 per run | - |
| hand-written vocal profiles | librosa | 23 / 37 (62 %) | 27 / 37 (73 %) | 1.60 per run | 2.8 dB |
| hand-written vocal profiles | ccMixter check | 84 / 120 (70 %) | 84 / 120 (70 %) | 2.08 per run | 4.0 dB |
| **measured vocal profiles (current)** | librosa | 23 / 37 (62 %) | 27 / 37 (73 %) | 1.50 per run | 2.1 dB |
| **measured vocal profiles (current)** | ccMixter check | 87 / 120 (72 %) | 79 / 120 (66 %) | 2.17 per run | 3.3 dB |

Per group on the ccMixter check half (before -> after): male: detected 38 -> 38 / 50, direction 39 -> 32, broad 1.7 -> 1.9,
mismatch 2.9 -> 2.7 dB; female: detected 26 -> 29 / 35, direction 23 -> 28, broad 2.3 -> 2.3, mismatch 4.0 -> 3.1 dB;
backing: detected 20 -> 20 / 35, direction 22 -> 19, broad 2.4 -> 2.4, mismatch 4.5 -> 3.7 dB.
(37 instead of 50 librosa cases: "dull" is not tested on 16 kHz speech, "rumble" not on full mixes, where 40 Hz is music.)

What this shows, honestly:
- The measured profiles describe real vocals better: the mismatch drops for every group on tracks (and artists) that
  were not used to derive them, and on the librosa speech, where they are also applied as Lead Vocal profiles.
- Detection improves slightly (84 -> 87 of 120), but "right direction" drops (84 -> 79): with the darker male profile
  the *Air* shelf is proposed on 6 of 10 clean male tracks (before 4) and often already at its +4 dB cap, so a further
  "dull" problem cannot raise it; and mud on an already warm voice is reported less often. Both are the price of judging
  against what real vocals look like instead of an idealised bright mix.
- Clear problems are found: strong narrow resonances, clear low-mid build-up, rumble, a missing top end.
- Subtle +-6 dB balance changes are often not reported, because the assist judges the *absolute* balance of one
  recording against a typical profile, and real vocals spread by 3 - 7 dB (IQR) in the mid range: a naturally dark voice
  with +6 dB "harshness" is simply normal. Single-recording analysis cannot know what the recording sounded like before.
- About two broad proposals per clean, finished vocal remain. Raising the thresholds would remove them only at the
  same rate as real detections (see "Profiles", thresholds).
- A +9 dB resonance that falls into a natural valley of a voice's spectrum (between formants) stands out only 4 - 5 dB
  and is missed.

## Dynamics assists (Press, Ceiling, Bands)

The same idea for the dynamics plug-ins: **ASSIST** in the status bar opens a panel right of the displays (the editor widens if
needed), choose the source (Ceiling: where the master is going), play the track, **LEARN** (about 15 s of the input, silence
skipped; click again to stop from 4 s on) and get up to four proposals as *parameter changes* with a plain-language reason.
**ADD** applies one proposal (one undo step), **ADD ALL** the rest. Nothing runs in the audio thread unless a learn pass is
active (one flag per block; then the input is copied as interleaved L / R into a FIFO before the processing); the analysis
runs in the GUI thread. Code: `Source/assist/DynAssist.{h,cpp}` (plain C++), panel `Source/gui/DynAssistPanel.{h,cpp}` (shared
by the three plug-ins; CMake hook in `Source/assist/Assist.cmake`), input tap `Source/assist/DynAssistTap.h`. State saved with
the plug-in: `assistOpen`, `assistSource` (uiState). Tests: `tests/AssistTests.cpp` (synthetic signals), the `[assist]` cases in
`Press/tests/PressStateTests.cpp`, `Ceiling/tests/CeilingStateTests.cpp`, `Bands/tests/BandsStateTests.cpp` (input tap, applying,
undo, snapshots with `PRESS_ASSIST_SNAPSHOT` etc.), real material: `tools/assist/eval_dyn.py`.

What is measured (`DynLearner`): the 50 ms RMS level of the active material (percentiles 10 / 50 / 90 / 99), sample peak and true
peak (4x), crest factor, transients per second (10 ms steps that rise >= 6 dB over the last 50 ms), BS.1770 integrated loudness
and loudness range (`peq::LoudnessMeter`, stereo), and for Bands the level of eight frequency regions
(20 / 80 / 200 / 500 / 1.2k / 3k / 6k / 12k / 20k Hz) per 4096-point frame, also relative to the whole signal.

| Plug-in | Source list | Proposals |
|---|---|---|
| **Press** | Lead Vocal, Backing Vocals, Speech, Acoustic / Electric Guitar, Bass, Drums (bus), Piano / Keys, Synth / Pad, Full Mix / Bus | **Style** (per source), **Threshold and ratio** (threshold from the loud level P90 so that the loud passages lose the profile's amount, 2 - 5 dB, never more than the material varies; ratio from the profile, x1.3 for very dynamic, x0.8 for already even material; knee), **Attack and release** (slower attack and shorter release for percussive material, the reverse for sustained; auto release for the full mix), **Level** (auto gain) |
| **Ceiling** | Streaming (-14 LUFS), Loud master (-10), Club / EDM (-8), CD / 16 bit (-11), Broadcast (-23), Keep dynamics (-16) | **Gain and output level** (gain = target - integrated loudness, ceiling -1 / -0.5 / -0.3 / -2 dBTP; capped so that the limiter takes at most 9 dB (12 for the loud destinations) off the peaks, the reason then says which loudness is reached), **Style** (from the limiting needed: Transparent <= 3 dB, Modern <= 6, Allround <= 9, Aggressive above; Dynamic for peak-to-loudness >= 18 dB; Safe for broadcast), **True peak** (on, 4x / 8x), **Dither** (16 bit file) |
| **Bands** | Full mix, Drum bus, Vocal, Bass, Guitar, Keys / Synth | Per range of a source-specific split (e.g. full mix 20 - 200 - 1.2k - 6k - 20k Hz) that *jumps out of the balance* now and then: its level relative to the whole, smoothed over ~0.4 s on the active material, has loud moments (95th percentile) at least 6 dB (full mix 5 dB) above its usual level (median). The two that jump out most: band on, edges, compress, gentle ratio (full mix 1.8:1, otherwise 2:1, 3:1 for very large excursions, low end at most 2:1), threshold so that about 1-2.5 dB (full mix) / 1.5-3 dB come off those moments only (never below the usual level + 2 dB, low end + 4 dB), attack and release by frequency. Bands 1 - 5 are set; other bands stay as they are |

**Press and Ceiling checked with the real plug-ins** (`tools/assist/eval_press_ceiling.py`, real recordings rendered by the
real processors, mono): Press took 1.6 - 2.3 x the intended amount off the loud passages (vocals -9.5 ... -11.6 dB for 5 dB
intended) and 2 - 5 dB off quiet passages, because the styles' detectors read short peaks above the 50 ms RMS the threshold was
set from. The threshold now includes a detector offset per style (Vocal 7.5 dB, Clean 2.6, Opto 2.7, Punch 3.0, Bus 4.4, others
3.5): loud passages -2.0 ... -6.4 dB for -1.9 ... -5.1 dB intended (within 0.5 dB on seven of eight recordings), quiet passages
-0.3 ... -2.6 dB. Ceiling met the ceiling exactly but missed the loudness target by 1.2 - 1.6 dB, because the limiting itself
costs loudness (about 0.22 dB per dB of peak reduction); the gain now adds that back (within the same limit on the peak
reduction): streaming target -14 LUFS reached at -14.3 ... -14.5 LUFS on five mixes (before -15.2 ... -15.6).

Why *balance* for Bands: overall level swings of a song (verse / chorus) are the job of a broadband compressor; a multiband
compressor should even out how strong one range is compared with the rest (boomy notes, sibilance bursts). Ranges that carry
almost nothing (more than 30 dB below the whole, e.g. above the bandwidth of a recording) are skipped. Single hits do not count (the
~0.4 s smoothing: a drum bus alternates between kick and cymbals every beat), and dips do not count either (a compressor does
not lift them) - only the upward excursions.

**Bands checked with the real plug-in** (`tools/assist/eval_bands_render.py`): learn on a real recording, apply the proposals with
the actual Bands processor, measure the gain change per proposed band over time. 12 recordings (drum+bass, a song, jazz,
orchestra, strings, waltz, ragtime piano, four a cappella singers, speech):

| | before (2.2) | now |
|---|---|---|
| proposals | 1-3 per track, also on the orchestra and every vocal | 0-2 per track; none for the string orchestra and one singer |
| ratio | 2:1 - 4:1 (full mixes 3-4:1) | full mix 1.8:1, others 2:1 / 3:1, low end at most 2:1 |
| gain change, median over time | -0.9 ... -4.8 dB (low bands -2 ... -5 dB) | 0 ... -1.1 dB |
| on the loudest 20 % | -2.4 ... -8.1 dB | -0.9 ... -3.2 dB |
| strongest moments (5th percentile) | -3.3 ... -12.3 dB | -1.9 ... -4.3 dB |
| time below -1 dB | 28 - 100 % (low bands 95 - 100 %: a constant cut) | 11 - 51 % |

Before, the low band worked like a constant cut of the low end and the full mixes got 3-4:1 in several ranges at once.

These are starting points computed from simple level statistics, no machine learning. The gain reduction a proposal aims at is
the formula for a hard knee, `GR = (L - T) (1 - 1/R)` at the loud level `L`; the plug-ins' styles differ in the detector, so the
real gain reduction deviates by a dB or two. Listen and adjust.

Check on real material (`tools/assist/eval_dyn.py`, ccMixter check half, 24 vocal tracks): every proposed value lies inside the
plug-in's parameter range; Press aims at 2.7 - 5.2 dB gain reduction (median 4.9 dB) on the loud passages of unprocessed
vocals (all 24 tracks have enough dynamics to be compressed); Ceiling proposes 3.9 - 10.5 dB gain to bring the three full mixes (-18, -21, -25 LUFS) to the -14 LUFS / -1 dBTP streaming target and
picks Modern for a song that needs about 4 dB of limiting and Dynamic for two very dynamic mixes (peak-to-loudness 18 dB); Bands (2.2 rules) proposed 0 - 3
bands per track (on the 17 vocal tracks mostly the presence and the sibilance range, 2.3 bands per track; on the three full mixes two bands each);
the current rules are checked with the real plug-in (table above).
Not validated by listening yet (see Open points).

## Calm

**ASSIST** in Calm opens the same panel as the dynamics assists (source list, LEARN ~15 s, proposals with reasons, ADD / ADD ALL,
one undo step each). The analysis is the EQ assist's (`Learner`, fed with the mono sum during the learn pass): narrow resonances
(rules above, including the sung-notes rule) and the broad ranges it would cut (Muddy, Boxy, Harsh, Sibilance / Fizzy). Each
finding becomes a node of Calm's depth curve - a bell at that frequency, Q from the finding (0.5 ... 8), depth 1.2 x the cut the
EQ assist would make (2 ... 8 dB) - so Calm reduces it while it sticks out instead of a static cut. At most four, the most
severe first. Nodes go onto **free** depth bands 3 - 8 when added (the panel resolves the placeholder ids `cw?_...`); the
user's own nodes stay. Calm sources: Lead Vocal (male / female), Backing Vocals, Speech / Podcast, Acoustic / Electric
Guitar, Piano / Keys, Synth / Pad, Drum Overheads, Full Mix / Bus.

Why it replaced Calm's former LEARN: that one averaged each bin's excess over a dB-mean envelope. Between the harmonics of
any tonal sound the spectrum has deep holes that pull a dB mean down, so every harmonic "stood out" by 20 - 50 dB; it put six
nodes at up to +12 dB depth on practically any material (measured on 9 real recordings: always 6 nodes, almost all at the
maximum; on a gliding tone without any resonance as well). Only on noise did it find a real resonance. The assist on the same
recordings: 0 - 4 proposals (mostly 0 - 2), at most +6.5 dB; none for the string orchestra and one singer; a +9 dB, Q 8
resonance added at 2.56 kHz is found in 7 of 9 (missed on one sung recording - a peak on a note harmonic - and on the
piano, which has two stronger narrow peaks of its own). Tests: `Calm assist: ...` in `tests/AssistTests.cpp`, and in
`Calm/tests/CalmStateTests.cpp` (node on a free band, the user's band untouched, one undo step; `CALM_ASSIST_SNAPSHOT`,
`CALM_ASSIST_AUDIO` for the screenshot).

## Open points

- Listening tests on the Mac: are the ~2 broad proposals per finished vocal useful or noise? Measure the other profiles
  (guitars, drums, piano) the same way once CC BY / CC0 multitracks are reachable; more backing vocal material.
- Resonance test for tonal sources: the +-20 cent note window is checked at the 1/24-octave band centre, which lies
  alternately 1 and 49 cents from a note, so every second band is skipped; an interpolated peak frequency would fix that.
- Learn on the side chain or on the output (after the EQ) as an option; re-learn per song section.
- Dynamics assists: listening tests on the Mac (do the proposals sound right? is the Press style choice useful?); apply the Press
  proposal to the real engine offline and measure the gain reduction it actually gives per style; Bands: also a de-esser /
  upward proposal; Ceiling: a loudness-range check (LRA) for the "keep dynamics" destination.
- Psychoacoustic weighting of "harsh" (e.g. via Reveal's loudness model) instead of the fixed 1.2 / 1.3 factors.
