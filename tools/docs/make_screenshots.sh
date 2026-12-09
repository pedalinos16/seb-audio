#!/usr/bin/env bash
# Render every screenshot of the manual and the READMEs from the plug-ins' state tests (their *_SNAPSHOT hooks) and copy them
# into docs/v2 and into each plug-in's docs/screenshot.png. Run after a GUI change, then regenerate the manual PDF
# (tools/docs/make_manual_pdf.sh).
#   tools/docs/make_screenshots.sh [build-dir]
# Needs: a build with all *_state_tests and align_app_tests, xvfb-run, python3 with numpy + soundfile.
# Real audio for the displays (never committed): Ess uses LibriSpeech speech (tools/align/fetch_align_corpus.py); the Fix
# modules use damaged excerpts of the Fix test corpus (tools/test_corpus/fetch_corpus.py, then make_corrupted.py) - without
# them the tests' synthetic signals are shown.
set -uo pipefail
cd "$(dirname "$0")/../.."
REPO=$PWD
B=${1:-build}
OUT=$(mktemp -d)
A=$OUT/audio
mkdir -p "$A" "$OUT/full"
python3 - "$REPO" "$A" <<'PY'
import sys, os, glob, soundfile as sf
repo, a = sys.argv[1], sys.argv[2]
corr = os.path.join(repo, "tools", "test_corpus", "corrupted")
want = {"hum": "music_trumpet", "plosive": "speech_f1", "breath": "speech_f1", "click": "music_orchestra",
        "crackle": "music_orchestra", "clip": "speech_f2", "noise": "speech_m1"}
for mod, case in want.items():
    hits = sorted(glob.glob(os.path.join(corr, mod, case + "*", "input.wav")))
    if hits:
        x, fs = sf.read(hits[0])
        sf.write(os.path.join(a, mod + ".wav"), x[: int(8 * fs)], fs, subtype="PCM_24")
PY
exe() { find "$B" -type f -perm -u+x -name "$1" | head -1; }
run() {   # name test-binary env...
  local n=$1 e
  e=$(exe "$2"); shift 2
  if [[ -z "$e" ]]; then echo "MISSING $n (build the test target)"; return; fi
  if env "$@" xvfb-run -a "$e" > "$OUT/$n.log" 2>&1; then echo "ok   $n"; else echo "FAIL $n (log $OUT/$n.log)"; fi
}
audio() { [[ -f "$A/$1.wav" ]] && echo "$2=$A/$1.wav"; }
SPEECH=tools/align/corpus/libri_m1.wav
ESS_AUDIO=""; [[ -f $SPEECH ]] && ESS_AUDIO="ESS_SPEECH=$REPO/$SPEECH"
run peq        peq_state_tests        PEQ_SNAPSHOT="$OUT/peq.png" PEQ_ASSIST_SNAPSHOT="$OUT/peq_assist.png"
run ess        ess_state_tests        ESS_SNAPSHOT="$OUT/ess.png" $ESS_AUDIO
SINGING=tools/align/corpus/ccm_singing_a.wav
CALM_AUDIO=""; [[ -f $SINGING ]] && CALM_AUDIO="CALM_ASSIST_AUDIO=$REPO/$SINGING"
run calm       calm_state_tests       CALM_SNAPSHOT="$OUT/calm.png" CALM_ASSIST_SNAPSHOT="$OUT/calm_assist.png" $CALM_AUDIO
run bands      bands_state_tests      BANDS_SNAPSHOT="$OUT/bands.png" BANDS_ASSIST_SNAPSHOT="$OUT/full/bands_assist.png"
run ceiling    ceiling_state_tests    CEILING_SNAPSHOT="$OUT/ceiling.png" CEILING_ASSIST_SNAPSHOT="$OUT/full/ceiling_assist.png"
run press      press_state_tests      PRESS_SNAPSHOT="$OUT/press.png" PRESS_ASSIST_SNAPSHOT="$OUT/full/press_assist.png"
run rider      rider_state_tests      RIDER_SNAPSHOT="$OUT/rider.png"
run compare    compare_state_tests    COMPARE_SNAPSHOT="$OUT/compare.png"
run hours      hours_state_tests      HOURS_SNAPSHOT="$OUT/hours.png"
run fixhum     fixhum_state_tests     FIXHUM_SNAPSHOT="$OUT/fixhum.png" $(audio hum FIXHUM_AUDIO)
run fixplosive fixplosive_state_tests FIXPLOSIVE_SNAPSHOT="$OUT/fixplosive.png" $(audio plosive FIXPLOSIVE_AUDIO)
run fixbreath  fixbreath_state_tests  FIXBREATH_SNAPSHOT="$OUT/fixbreath.png" $(audio breath FIXBREATH_AUDIO)
run fixclick   fixclick_state_tests   FIXCLICK_SNAPSHOT="$OUT/fixclick.png" $(audio click FIXCLICK_AUDIO)
run fixcrackle fixcrackle_state_tests FIXCRACKLE_SNAPSHOT="$OUT/fixcrackle.png" $(audio crackle FIXCRACKLE_AUDIO)
run fixclip    fixclip_state_tests    FIXCLIP_SNAPSHOT="$OUT/fixclip.png" $(audio clip FIXCLIP_AUDIO)
run fixnoise   fixnoise_state_tests   FIXNOISE_SNAPSHOT="$OUT/fixnoise.png" $(audio noise FIXNOISE_AUDIO)
run fixsuite   fixsuite_state_tests   FIXSUITE_SNAPSHOT="$OUT/fixsuite.png"
run reveal     reveal_state_tests     REVEAL_SNAPSHOT="$OUT/reveal.png" REVEAL_SESSION_SNAPSHOT="$OUT/reveal_session.png"
run align      align_app_tests        ALIGN_SNAPSHOT="$OUT/align.png"
# the assist screenshots of the dynamics plug-ins are the panel alone (the tests write it next to the full editor)
for p in bands ceiling press; do
  [[ -f "$OUT/full/${p}_assist_panel.png" ]] && cp "$OUT/full/${p}_assist_panel.png" "$OUT/${p}_assist.png"
done
cp "$OUT"/*.png docs/v2/
for p in Bands:bands Calm:calm Ceiling:ceiling Compare:compare Ess:ess Press:press Rider:rider; do
  d=${p%%:*}; f=${p##*:}
  [[ -f "$OUT/$f.png" ]] && cp "$OUT/$f.png" "$d/docs/screenshot.png"
done
[[ -f "$OUT/align.png" ]] && cp "$OUT/align.png" Align/docs/screenshot.png
[[ -f "$OUT/reveal.png" ]] && cp "$OUT/reveal.png" Reveal/docs/screenshot.png
[[ -f "$OUT/reveal_session.png" ]] && cp "$OUT/reveal_session.png" Reveal/docs/screenshot_session.png
echo "Screenshots updated (docs/v2 and the plug-ins' docs). Logs: $OUT"
