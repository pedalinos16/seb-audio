#!/usr/bin/env bash
# Seb Audio: build all Audio Units and install them for the current user - WITHOUT running the test suites
# (build.sh runs ~35 test programs first; any failure there stops it before anything is installed).
# Then tells you, per plug-in, which copies exist on this Mac and whether the installed one is the new build.
#
#   tools/install_mac.sh            build + install + diagnose + auval (failures reported at the end, not fatal)
#   tools/install_mac.sh --no-auval skip auval
#   tools/install_mac.sh --check    only diagnose what is installed (no build, no install)
#   tools/install_mac.sh --reset-cache   also empty the macOS Audio Unit cache (hosts then rescan and show the current names)
#
# Not a release. Needs macOS, Xcode command line tools and cmake (e.g. ~/cmake-env/bin in PATH).
set -uo pipefail
cd "$(dirname "$0")/.."
BUILD_DIR=build-release
DEST="$HOME/Library/Audio/Plug-Ins/Components"
SYSDEST="/Library/Audio/Plug-Ins/Components"
MARKER="showHelp"      # string that only builds with the shared hover-help code contain
DO_BUILD=1; DO_AUVAL=1; DO_RESET=0
for a in "$@"; do
  case "$a" in
    --no-auval) DO_AUVAL=0 ;;
    --check) DO_BUILD=0; DO_AUVAL=0 ;;
    --reset-cache) DO_RESET=1 ;;
    *) echo "unknown option: $a" >&2; exit 2 ;;
  esac
done
if [[ "$(uname)" != "Darwin" ]]; then echo "ERROR: macOS only (Audio Units)." >&2; exit 1; fi

# cmake target | bundle name | AU subtype   (manufacturer SbAu for all)
PLUGINS=("PEQ SebAudio_PEQ Peq1" "Ess SebAudio_Ess Ess1")
[[ -d Calm ]]        && PLUGINS+=("Calm SebAudio_Calm Clm1")
[[ -d Bands ]]       && PLUGINS+=("Bands SebAudio_Bands Bnd1")
[[ -d Ceiling ]]     && PLUGINS+=("Ceiling SebAudio_Ceiling Cei1")
[[ -d Press ]]       && PLUGINS+=("Press SebAudio_Press Prs1")
[[ -d Rider ]]       && PLUGINS+=("Rider SebAudio_Rider Rdr1")
[[ -d Compare ]]     && PLUGINS+=("Compare SebAudio_Compare Cmp1" "CompareSend SebAudio_CompareSend CmpS")
[[ -d Hours ]]       && PLUGINS+=("Hours SebAudio_Hours Hrs1")
[[ -d Fix/Hum ]]     && PLUGINS+=("FixHum SebAudio_FixHum FxHm")
[[ -d Fix/Plosive ]] && PLUGINS+=("FixPlosive SebAudio_FixPlosive FxPl")
[[ -d Fix/Breath ]]  && PLUGINS+=("FixBreath SebAudio_FixBreath FxBr")
[[ -d Fix/Click ]]   && PLUGINS+=("FixClick SebAudio_FixClick FxCk")
[[ -d Fix/Crackle ]] && PLUGINS+=("FixCrackle SebAudio_FixCrackle FxCr")
[[ -d Fix/Clip ]]    && PLUGINS+=("FixClip SebAudio_FixClip FxCl")
[[ -d Fix/Noise ]]   && PLUGINS+=("FixNoise SebAudio_FixNoise FxNs")
[[ -d Fix/Suite ]]   && PLUGINS+=("FixSuite SebAudio_Fix FxSu")
[[ -d Reveal ]]      && PLUGINS+=("Reveal SebAudio_Reveal Rvl1")
[[ -d Align ]]       && PLUGINS+=("Align SebAudio_Align Aln1")

echo "Branch: $(git rev-parse --abbrev-ref HEAD 2>/dev/null || echo '(no git: ZIP download)')  Commit: $(git rev-parse --short HEAD 2>/dev/null || echo '-')"
echo "Plug-ins in this source tree: ${#PLUGINS[@]}"

if [[ $DO_BUILD -eq 1 ]]; then
  echo "==> Configure"
  cmake -S . -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release -DPEQ_BUILD_STANDALONE=OFF -DPEQ_BUILD_TESTS=OFF || { echo "ERROR: configure failed" >&2; exit 1; }
  TARGETS=""
  for entry in "${PLUGINS[@]}"; do read -r T N C <<< "$entry"; TARGETS="$TARGETS ${T}_AU"; done
  echo "==> Build (Release; this takes a while)"
  # shellcheck disable=SC2086
  cmake --build "$BUILD_DIR" --config Release --target $TARGETS -j "$(sysctl -n hw.ncpu 2>/dev/null || echo 4)" || { echo "ERROR: build failed" >&2; exit 1; }
  mkdir -p "$DEST"
  echo "==> Install to $DEST"
  for entry in "${PLUGINS[@]}"; do
    read -r T NAME C <<< "$entry"
    SRC=$(find "$BUILD_DIR" -name "$NAME.component" -type d -path "*AU*" | head -n 1)
    if [[ -z "$SRC" ]]; then echo "   MISSING build output for $NAME" >&2; continue; fi
    rm -rf "$DEST/$NAME.component"; cp -R "$SRC" "$DEST/" && codesign --force --deep -s - "$DEST/$NAME.component" 2>/dev/null
    echo "   installed $NAME"
  done
  killall -9 AudioComponentRegistrar 2>/dev/null || true
fi

# ---- diagnosis: every copy of every bundle, and whether it is the new build ----
echo
echo "==> What is installed (NEW = contains the hover-help code of this source tree; name = what the host shows)"
SHADOWED=""
for entry in "${PLUGINS[@]}"; do
  read -r T NAME C <<< "$entry"
  for dir in "$DEST" "$SYSDEST"; do
    b="$dir/$NAME.component"; [[ -d "$b" ]] || continue
    exe=$(ls "$b/Contents/MacOS/"* 2>/dev/null | head -n 1)
    if [[ -n "$exe" ]] && grep -aq "$MARKER" "$exe"; then state="NEW"; else state="OLD"; fi
    plist="$b/Contents/Info.plist"
    shown=$(/usr/libexec/PlistBuddy -c "Print :AudioComponents:0:name" "$plist" 2>/dev/null || echo "?")
    ver=$(/usr/libexec/PlistBuddy -c "Print :CFBundleShortVersionString" "$plist" 2>/dev/null || echo "?")
    printf "   %-3s %-26s %-6s %-22s %s  (%s)\n" "$state" "$NAME" "$ver" "\"$shown\"" "$dir" "$(stat -f '%Sm' -t '%Y-%m-%d %H:%M' "$b")"
    if [[ "$dir" == "$SYSDEST" ]]; then SHADOWED="$SHADOWED $NAME"; fi
  done
done
if [[ -n "$SHADOWED" ]]; then
  echo
  echo "!! Copies in the system folder $SYSDEST exist for:$SHADOWED"
  echo "   These come from the release installer (.pkg). Logic may load them instead of the new ones in your user folder."
  echo "   Remove them (asks for your password), then restart Logic:"
  echo "     sudo rm -rf $(for n in $SHADOWED; do printf '%s ' "'$SYSDEST/$n.component'"; done)"
  echo "   Then run this script once more with --reset-cache, so the host forgets the old names (e.g. PEQ / Rider)."
fi

# ---- optional: empty the Audio Unit cache, so hosts rescan and show the names of the installed bundles ----
if [[ $DO_RESET -eq 1 ]]; then
  echo
  echo "==> Reset the Audio Unit cache (quit Logic / your host first)"
  rm -rf "$HOME/Library/Caches/AudioUnitCache" && echo "   removed ~/Library/Caches/AudioUnitCache"
  rm -f "$HOME/Library/Preferences/com.apple.audio.InfoHelper.plist" && echo "   removed com.apple.audio.InfoHelper.plist"
  killall -9 AudioComponentRegistrar 2>/dev/null || true
  echo "   In Logic Pro additionally: Settings > Plug-in Manager > select the Seb Audio plug-ins > Reset & Rescan Selection."
fi

FAILED=""
if [[ $DO_AUVAL -eq 1 ]]; then
  echo
  echo "==> auval"
  for entry in "${PLUGINS[@]}"; do
    read -r T NAME CODE <<< "$entry"
    if auval -v aufx "$CODE" SbAu >/tmp/auval_$CODE.log 2>&1; then echo "   OK    $NAME"; else echo "   FAIL  $NAME   (log: /tmp/auval_$CODE.log)"; FAILED="$FAILED $NAME"; fi
  done
fi
echo
if [[ -n "$FAILED" ]]; then echo "auval failed for:$FAILED"; exit 1; fi
echo "Done. Quit Logic completely and start it again; in Logic Pro: Settings > Plug-in Manager > Reset & Rescan Selection if a plug-in is missing."
