# Reveal — multi-instance communication and the Logic test protocol

## How instances find each other
- Every Reveal instance opens the shared region of its **group** (status bar, default "Default"; use one group per
  song if several projects are open). Backend: POSIX shared memory (`/rvb1_<hash of group>`); if the host's sandbox
  does not allow it, a memory-mapped file in `$TMPDIR` (`reveal_bus_rvb1_<hash>.map`). The status shows which one is
  in use ("shared memory" / "shared file" / "unavailable").
- Each instance claims one of 64 slots (compare-and-swap on an owner token), refreshes a heartbeat (system-wide
  monotonic clock) at least every 100 ms, and publishes its analysis every 2.5 ms: excitation pattern and tonality per
  ERB channel, level, host time line position and play state. **No audio** is shared.
- A slot counts as dead 2 s after its last heartbeat or as soon as its process is gone; the next registration (or any
  Analyzer) reclaims it. Instances that close normally release their slot immediately.
- Each instance publishes its priority (Lead / Normal / Background, from its name or set by the user) with its name
  and role (bus version 5).
- Each frame also carries the instance's side-chain level and whether a side chain is connected (bus version 4+);
  the Analyzer uses it to identify which track feeds each instance's side chain (envelope correlation, see
  psychoacoustic_model.md 8b).
- Frames are written by one thread per instance into a ring of 128 entries with a sequence lock per entry: readers
  never block the writer and never see torn frames (tested with 32 writers).
- Roles: **Track** (broadcast only: one mono analysis of its own input, minimal UI) and **Analyzer** (full view: also
  reads all other instances). Any instance can switch role in the header.
- The listening settings (model, level mode, profile, calibration per profile) are one setting for the whole group:
  changing them in any instance changes them in all instances. In Auto level an Analyzer publishes the calibration
  it found; Track instances use it. A loaded project state is sent to the group; settings left in the region by
  instances that are no longer alive are ignored.

## Time alignment
- Every frame carries the host play-head position of its centre (`timeInSamples` of the block + offset in the block),
  minus the instance's **Offset** (status bar, ms). The Analyzer pairs the frames of all instances by this position
  (nearest frame within half a hop), waiting 50 ms for slower instances (the "one block" lag the spec allows).
- **Delay compensation:** if plug-ins with latency sit before Reveal on a track and the host reports the play-head
  without compensating them, enter that latency as Offset on that track (protocol step 6 checks whether Logic needs
  it).
- **Transport jumps / cycle:** a jump of the host position (more than ¾ hop off) starts a new time line: older frames of
  that instance are no longer paired, so nothing from before the jump is mixed in (forward masking state is reset with
  the history).
- **Stopped transport:** frames are paired by the system clock (live input monitoring keeps working).

## Automated tests (Linux / macOS, `build/Reveal/reveal_tests "[bus]"`)
| Test | What it checks |
|---|---|
| region naming, both backends | shm and file backend, 31-character name limit (macOS), registration, name / role / colour updates, release |
| 32 instances in one process (threads) | 32 writers at 2.5-ms frames, all listed, > 5000 frames read, 0 torn frames, all slots released at the end |
| separate processes | 4 forked writer processes, frames aligned exactly on the host time line (216/216), 0 torn frames; one process is killed with SIGKILL: reported dead, slot reclaimed; the others release their slots on exit |
| transport | cycle loop of 0.5 s played 3 times = 2 discontinuities, frames of the last pass found by host time; stopped transport aligned by wall clock; PDC offset pairs the same musical moment |
| bus + worker | an Analyzer worker sees two Track workers aligned (one with a 480-sample PDC offset), identical excitation in all 193 snapshots; CPU Track role about 3 %, Analyzer role about 10 % of one core of the (slow) build container |
| plug-in (`reveal_state_tests "[bus]"`) | two plug-in instances in one group: calibration follows, the Analyzer lists the Track instance by name and role, Track-role editor renders |

## Manual test protocol in Logic Pro (Apple Silicon) — needs the user's Mac
Preparation: `./build.sh` (installs `Reveal.component`, runs auval). Logic: rescan in the Plug-in Manager.

1. **Two instances, in-process.** New project, two audio tracks (vocal, guitar), Reveal on both (Audio FX).
   Vocal instance: role ANALYZER, guitar instance: role TRACK. Play.
   Expect: the vocal instance's SESSION list shows "Gtr …, track, aligned"; no "(other process)" (Logic hosts AUs
   in-process by default). Note the "behind/ahead" lag (should be below ~50 ms).
2. **Names and colours.** Rename the guitar track in Logic → the name in the SESSION list follows (host track name),
   unless a name is typed in Reveal's Track field.
3. **Out-of-process.** Open the same project with Reveal hosted out of process (Logic: open the plug-in in the
   "AU hosting service", e.g. via Rosetta for one instance, or any Logic option that runs Audio Units out of process;
   check Activity Monitor for "AUHostingService" processes). Expect: "(other process)" in the SESSION list, frames still
   aligned. If the status says "shared file" the sandbox blocked POSIX shared memory and the file fallback is used; if
   it says "unavailable" please report it (screenshot of the status bar).
4. **8 / 16 / 32 instances.** Duplicate tracks with Reveal (TRACK role) up to 32; one ANALYZER. Expect all listed,
   aligned, CPU per TRACK instance small (Logic CPU meter, compare TRACK vs ANALYZER role on one track).
5. **Dead-instance clean-up.** Remove a plug-in / delete a track while playing → it disappears from the list
   immediately. Force-quit Logic with instances running, restart → old slots are reclaimed (list shows only live ones).
6. **Delay compensation.** On the guitar track insert a high-latency plug-in *before* Reveal (e.g. Reveal itself in
   Linear Phase, 43 ms, or any linear-phase EQ). Play a click on both tracks (same audio region on vocal and guitar).
   Expect: in the ANALYZER view both excitation patterns peak at the same time. If they are offset by the latency,
   enter that latency (ms) in the guitar instance's **Offset** field and confirm they line up — report which case
   applies, then the default can be automated.
7. **Cycle / jumps / stop.** Cycle a 2-bar region, jump with the play-head, stop and start; record-enable a track with
   live input while stopped. Expect: no stale frames after jumps (lag stays small), live input still shows while
   stopped.
8. **Sample rates.** Repeat 1 at 44.1 and 96 kHz.
