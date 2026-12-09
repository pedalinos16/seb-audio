#!/usr/bin/env bash
# Seb Audio v2 (design 2). Configure, build (Release), install all AUs (PEQ, Ess, Calm, Bands, Ceiling, Press, Rider, Compare + CompareSend), ad-hoc sign and validate with auval.
# macOS only for the AU part. Fails loudly on any error, including auval failure.
set -euo pipefail
cd "$(dirname "$0")"

BUILD_DIR=build-release
JOBS=$(sysctl -n hw.ncpu 2>/dev/null || nproc)

if [[ "$(uname)" != "Darwin" ]]; then
  echo "ERROR: AU build/auval requires macOS. On Linux use: cmake -S . -B build && cmake --build build" >&2
  exit 1
fi

echo "==> Configure"
cmake -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release -DPEQ_BUILD_TESTS=ON

echo "==> Build"
cmake --build "$BUILD_DIR" --config Release -j "$JOBS"

echo "==> Unit tests"
"$BUILD_DIR/peq_tests"
"$BUILD_DIR/peq_state_tests_artefacts/Release/peq_state_tests" || "$BUILD_DIR/peq_state_tests_artefacts/peq_state_tests"
"$BUILD_DIR/Ess/ess_tests"
"$BUILD_DIR/Ess/ess_state_tests_artefacts/Release/ess_state_tests" || "$BUILD_DIR/Ess/ess_state_tests_artefacts/ess_state_tests"
"$BUILD_DIR/Calm/calm_tests"
"$BUILD_DIR/Calm/calm_state_tests_artefacts/Release/calm_state_tests" || "$BUILD_DIR/Calm/calm_state_tests_artefacts/calm_state_tests"
"$BUILD_DIR/Bands/bands_tests"
"$BUILD_DIR/Bands/bands_state_tests_artefacts/Release/bands_state_tests" || "$BUILD_DIR/Bands/bands_state_tests_artefacts/bands_state_tests"
"$BUILD_DIR/Ceiling/ceiling_tests"
"$BUILD_DIR/Ceiling/ceiling_state_tests_artefacts/Release/ceiling_state_tests" || "$BUILD_DIR/Ceiling/ceiling_state_tests_artefacts/ceiling_state_tests"
"$BUILD_DIR/Press/press_tests"
"$BUILD_DIR/Press/press_state_tests_artefacts/Release/press_state_tests" || "$BUILD_DIR/Press/press_state_tests_artefacts/press_state_tests"
"$BUILD_DIR/Rider/rider_tests"
"$BUILD_DIR/Rider/rider_state_tests_artefacts/Release/rider_state_tests" || "$BUILD_DIR/Rider/rider_state_tests_artefacts/rider_state_tests"
"$BUILD_DIR/Compare/compare_tests"
"$BUILD_DIR/Compare/compare_state_tests_artefacts/Release/compare_state_tests" || "$BUILD_DIR/Compare/compare_state_tests_artefacts/compare_state_tests"
"$BUILD_DIR/Hours/hours_tests"
"$BUILD_DIR/Hours/hours_state_tests_artefacts/Release/hours_state_tests" || "$BUILD_DIR/Hours/hours_state_tests_artefacts/hours_state_tests"
"$BUILD_DIR/Fix/Hum/fixhum_tests"
"$BUILD_DIR/Fix/Hum/fixhum_state_tests_artefacts/Release/fixhum_state_tests" || "$BUILD_DIR/Fix/Hum/fixhum_state_tests_artefacts/fixhum_state_tests"
"$BUILD_DIR/Fix/Plosive/fixplosive_tests"
"$BUILD_DIR/Fix/Plosive/fixplosive_state_tests_artefacts/Release/fixplosive_state_tests" || "$BUILD_DIR/Fix/Plosive/fixplosive_state_tests_artefacts/fixplosive_state_tests"
"$BUILD_DIR/Fix/Breath/fixbreath_tests"
"$BUILD_DIR/Fix/Breath/fixbreath_state_tests_artefacts/Release/fixbreath_state_tests" || "$BUILD_DIR/Fix/Breath/fixbreath_state_tests_artefacts/fixbreath_state_tests"
"$BUILD_DIR/Fix/Click/fixclick_tests"
"$BUILD_DIR/Fix/Click/fixclick_state_tests_artefacts/Release/fixclick_state_tests" || "$BUILD_DIR/Fix/Click/fixclick_state_tests_artefacts/fixclick_state_tests"
"$BUILD_DIR/Fix/Crackle/fixcrackle_tests"
"$BUILD_DIR/Fix/Crackle/fixcrackle_state_tests_artefacts/Release/fixcrackle_state_tests" || "$BUILD_DIR/Fix/Crackle/fixcrackle_state_tests_artefacts/fixcrackle_state_tests"
"$BUILD_DIR/Fix/Clip/fixclip_tests"
"$BUILD_DIR/Fix/Clip/fixclip_state_tests_artefacts/Release/fixclip_state_tests" || "$BUILD_DIR/Fix/Clip/fixclip_state_tests_artefacts/fixclip_state_tests"
"$BUILD_DIR/Fix/Noise/fixnoise_tests"
"$BUILD_DIR/Fix/Noise/fixnoise_state_tests_artefacts/Release/fixnoise_state_tests" || "$BUILD_DIR/Fix/Noise/fixnoise_state_tests_artefacts/fixnoise_state_tests"
"$BUILD_DIR/Fix/Suite/fixsuite_state_tests_artefacts/Release/fixsuite_state_tests" || "$BUILD_DIR/Fix/Suite/fixsuite_state_tests_artefacts/fixsuite_state_tests"
if [[ -d Align ]]; then
  "$BUILD_DIR/Align/align_tests"
  "$BUILD_DIR/Align/align_app_tests_artefacts/Release/align_app_tests" || "$BUILD_DIR/Align/align_app_tests_artefacts/align_app_tests"
fi
if [[ -d Reveal ]]; then
  "$BUILD_DIR/Reveal/reveal_tests"
  "$BUILD_DIR/Reveal/reveal_state_tests_artefacts/Release/reveal_state_tests" || "$BUILD_DIR/Reveal/reveal_state_tests_artefacts/reveal_state_tests"
fi

DEST="$HOME/Library/Audio/Plug-Ins/Components"
mkdir -p "$DEST"
# remove the earlier "Seb Filter" test builds (renamed to Seb Audio)
for old in SFPEQ SFEss SFCalm SFBands SFCeiling SFPress SFRider SFCompare SFCompareSend; do rm -rf "$DEST/$old.component"; done

# bundle name  subtype  (manufacturer SbAu for all; v1 "Pedalino" plugins use Pdln and other bundle names, so both can be installed)
PLUGINS=("SebAudio_PEQ Peq1" "SebAudio_Ess Ess1")
if [[ -d Calm ]]; then PLUGINS+=("SebAudio_Calm Clm1"); fi
if [[ -d Bands ]]; then PLUGINS+=("SebAudio_Bands Bnd1"); fi
if [[ -d Ceiling ]]; then PLUGINS+=("SebAudio_Ceiling Cei1"); fi
if [[ -d Press ]]; then PLUGINS+=("SebAudio_Press Prs1"); fi
if [[ -d Rider ]]; then PLUGINS+=("SebAudio_Rider Rdr1"); fi
if [[ -d Compare ]]; then PLUGINS+=("SebAudio_Compare Cmp1" "SebAudio_CompareSend CmpS"); fi
if [[ -d Hours ]]; then PLUGINS+=("SebAudio_Hours Hrs1"); fi
if [[ -d Fix/Hum ]]; then PLUGINS+=("SebAudio_FixHum FxHm"); fi
if [[ -d Fix/Plosive ]]; then PLUGINS+=("SebAudio_FixPlosive FxPl"); fi
if [[ -d Fix/Breath ]]; then PLUGINS+=("SebAudio_FixBreath FxBr"); fi
if [[ -d Fix/Click ]]; then PLUGINS+=("SebAudio_FixClick FxCk"); fi
if [[ -d Fix/Crackle ]]; then PLUGINS+=("SebAudio_FixCrackle FxCr"); fi
if [[ -d Fix/Clip ]]; then PLUGINS+=("SebAudio_FixClip FxCl"); fi
if [[ -d Fix/Noise ]]; then PLUGINS+=("SebAudio_FixNoise FxNs"); fi
if [[ -d Fix/Suite ]]; then PLUGINS+=("SebAudio_Fix FxSu"); fi
if [[ -d Align ]]; then PLUGINS+=("SebAudio_Align Aln1"); fi   # ARA 2 AU (Logic: insert on guide and dub tracks)
if [[ -d Reveal ]]; then PLUGINS+=("SebAudio_Reveal Rvl1"); fi

for entry in "${PLUGINS[@]}"; do
  read -r NAME CODE <<< "$entry"
  COMPONENT=$(find "$BUILD_DIR" -name "$NAME.component" -type d -path "*AU*" | head -n 1)
  if [[ -z "$COMPONENT" ]]; then echo "ERROR: $NAME.component not found" >&2; exit 1; fi
  echo "==> Install $COMPONENT -> $DEST"
  rm -rf "$DEST/$NAME.component"
  cp -R "$COMPONENT" "$DEST/"
  echo "==> Codesign (ad-hoc) $NAME"
  codesign --force --deep -s - "$DEST/$NAME.component"
done

echo "==> Refresh AU cache"
killall -9 AudioComponentRegistrar 2>/dev/null || true

for entry in "${PLUGINS[@]}"; do
  read -r NAME CODE MANU <<< "$entry"
  MANU=${MANU:-SbAu}
  echo "==> auval $NAME ($CODE $MANU)"
  if ! auval -v aufx "$CODE" "$MANU"; then
    echo "ERROR: auval FAILED for $NAME" >&2
    exit 1
  fi
done
if [[ -d Align ]]; then   # Align standalone app (batch alignment of files)
  APP=$(find "$BUILD_DIR" -name "SebAudio_Align.app" -type d -path "*Standalone*" | head -n 1)
  if [[ -n "$APP" ]]; then rm -rf "$HOME/Applications/SebAudio_Align.app"; mkdir -p "$HOME/Applications"; cp -R "$APP" "$HOME/Applications/"
    codesign --force --deep -s - "$HOME/Applications/SebAudio_Align.app"; echo "==> Installed $HOME/Applications/SebAudio_Align.app"; fi
fi
echo "==> OK: all plugins installed and validated: ${PLUGINS[*]}"
