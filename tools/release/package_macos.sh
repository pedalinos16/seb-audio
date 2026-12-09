#!/usr/bin/env bash
# Seb Audio release packaging (macOS): universal AU + VST3 (Align: AU only), installer .pkg, manual, zip.
#
#   tools/release/package_macos.sh            # ad-hoc signed (works on your own Mac; others must allow it once)
#   PREBUILT_DIR=dir tools/release/package_macos.sh   # package bundles built elsewhere (the release workflow builds the
#                                                     # plug-ins in parallel jobs); no build, no tests
#
# Optional, for public distribution without Gatekeeper warnings (Apple Developer Program needed):
#   SIGN_APP="Developer ID Application: Your Name (TEAMID)"
#   SIGN_PKG="Developer ID Installer: Your Name (TEAMID)"
#   NOTARY_PROFILE=<keychain profile created with: xcrun notarytool store-credentials>
#   (CI alternative: APPLE_ID, APPLE_TEAM_ID, APPLE_APP_PASSWORD instead of NOTARY_PROFILE)
set -euo pipefail
cd "$(dirname "$0")/../.."
ROOT=$PWD
VERSION=$(grep -m1 -A3 'PRODUCT_NAME "SebAudio_PEQ"' CMakeLists.txt | sed -n 's/.*VERSION \([0-9.]*\).*/\1/p')
VERSION=${VERSION:-2.2.0}
BUILD=${BUILD_DIR:-build-dist}
OUT=$ROOT/dist
NAME="SebAudio-$VERSION-macOS"
PLUGINS=(SebAudio_PEQ SebAudio_Ess SebAudio_Calm SebAudio_Bands SebAudio_Ceiling SebAudio_Press SebAudio_Rider SebAudio_Compare SebAudio_CompareSend SebAudio_Hours SebAudio_FixHum SebAudio_FixPlosive SebAudio_FixBreath SebAudio_FixClick SebAudio_FixCrackle SebAudio_FixClip SebAudio_FixNoise SebAudio_Fix SebAudio_Reveal SebAudio_Align)
AU_ONLY=" SebAudio_Align "   # ARA 2 on macOS: Audio Unit only
JOBS=$(sysctl -n hw.ncpu 2>/dev/null || echo 4)

[[ "$(uname)" == "Darwin" ]] || { echo "macOS only" >&2; exit 1; }

if [[ -n "${PREBUILT_DIR:-}" ]]; then
  echo "==> Package prebuilt bundles from $PREBUILT_DIR"
  SEARCH=$PREBUILT_DIR; ONLY="*"
else
  echo "==> Build $VERSION (universal arm64 + x86_64, AU + VST3)"
  cmake -S . -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DPEQ_BUILD_VST3=ON -DPEQ_BUILD_STANDALONE=OFF -DPEQ_BUILD_TESTS=${RUN_TESTS:-OFF} \
        -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
  cmake --build "$BUILD" --config Release -j "$JOBS"
  if [[ "${RUN_TESTS:-OFF}" == "ON" ]]; then (cd "$BUILD" && ctest --output-on-failure); fi
  SEARCH=$BUILD; ONLY="*Release*"
fi

rm -rf "$OUT" && mkdir -p "$OUT/stage" "$OUT/pkgs"
desc() {   # (bash 3.2 compatible: no associative arrays on stock macOS)
  case "$1" in
    SebAudio_PEQ) echo "24-band dynamic parametric EQ" ;; SebAudio_Ess) echo "De-esser" ;; SebAudio_Calm) echo "Dynamic resonance suppressor" ;;
    SebAudio_Bands) echo "Multiband dynamics" ;; SebAudio_Ceiling) echo "True-peak mastering limiter" ;; SebAudio_Press) echo "Compressor" ;;
    SebAudio_Rider) echo "Automatic vocal leveler" ;; SebAudio_Compare) echo "Reference-track comparison" ;;
    SebAudio_CompareSend) echo "Send companion for Compare (before/after comparison)" ;; SebAudio_Hours) echo "Project time tracking" ;; SebAudio_FixHum) echo "Fix Hum: tracked 50/60 Hz hum removal" ;; SebAudio_FixPlosive) echo "Fix Plosive: plosive pop removal" ;; SebAudio_FixBreath) echo "Fix Breath: breath control" ;; SebAudio_FixClick) echo "Fix Click: click and mouth-click removal" ;; SebAudio_FixCrackle) echo "Fix Crackle: crackle removal" ;; SebAudio_FixClip) echo "Fix Clip: declipping" ;; SebAudio_FixNoise) echo "Fix Noise: broadband and tonal noise reduction" ;; SebAudio_Fix) echo "Fix: the repair suite - all seven modules as one chain" ;; SebAudio_Reveal) echo "Reveal: masking analyzer and unmasking processor" ;; SebAudio_Align) echo "Align: vocal alignment (ARA 2, Audio Unit only)" ;; *) echo "$1" ;;
  esac
}
SIGN_ID=${SIGN_APP:--}
OPTS=(--force --deep --sign "$SIGN_ID")
[[ "$SIGN_ID" != "-" ]] && OPTS+=(--options runtime --timestamp)
AU_LINES=""; VST_LINES=""; CHOICES=""; REFS=""
for p in "${PLUGINS[@]}"; do
  au=$(find "$SEARCH" -type d -name "$p.component" -path "$ONLY" | head -1)
  vst=$(find "$SEARCH" -type d -name "$p.vst3" -path "$ONLY" | head -1)
  FORMATS="au vst3"; [[ "$AU_ONLY" == *" $p "* ]] && FORMATS="au"
  [[ -n "$au" && ( -n "$vst" || "$FORMATS" == "au" ) ]] || { echo "missing build output for $p" >&2; exit 1; }
  short=${p#SebAudio_}; lower=$(echo "$short" | tr 'A-Z' 'a-z')
  for fmt in $FORMATS; do
    if [[ $fmt == au ]]; then src=$au; dest=Library/Audio/Plug-Ins/Components; else src=$vst; dest=Library/Audio/Plug-Ins/VST3; fi
    root="$OUT/stage/$fmt-$lower"; mkdir -p "$root/$dest"; cp -R "$src" "$root/$dest/"
    codesign "${OPTS[@]}" "$root/$dest/$(basename "$src")"
    id="com.sebaudio.$fmt.$lower"
    pkgbuild --root "$root" --identifier "$id" --version "$VERSION" --install-location / "$OUT/pkgs/$fmt-$lower.pkg" > /dev/null
    title="$short"; [[ $fmt == vst3 ]] && title="$short (VST3)"; [[ $fmt == au ]] && title="$short (AU)"
    CHOICES+="    <choice id=\"$fmt-$lower\" title=\"$title\" description=\"$(desc "$p")\"><pkg-ref id=\"$id\"/></choice>"$'\n'
    REFS+="    <pkg-ref id=\"$id\" version=\"$VERSION\">$fmt-$lower.pkg</pkg-ref>"$'\n'
    if [[ $fmt == au ]]; then AU_LINES+="            <line choice=\"$fmt-$lower\"/>"$'\n'; else VST_LINES+="            <line choice=\"$fmt-$lower\"/>"$'\n'; fi
  done
done

echo "==> Installer (choose formats and plug-ins under 'Customize')"
cat > "$OUT/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Seb Audio $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <license file="license.txt" mime-type="text/plain"/>
    <options customize="always" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <domains enable_localSystem="true"/>
    <choices-outline>
        <line choice="au">
$AU_LINES        </line>
        <line choice="vst3">
$VST_LINES        </line>
    </choices-outline>
    <choice id="au" title="Audio Unit" description="For Logic Pro, GarageBand, MainStage and other AU hosts. Installs to /Library/Audio/Plug-Ins/Components."/>
    <choice id="vst3" title="VST3" description="For Ableton Live, Cubase, Studio One, Reaper, Bitwig and other VST3 hosts. Installs to /Library/Audio/Plug-Ins/VST3."/>
$CHOICES$REFS</installer-gui-script>
XML
mkdir -p "$OUT/resources" && cp tools/release/installer_welcome.html "$OUT/resources/welcome.html" && cp tools/release/LICENSE.txt "$OUT/resources/license.txt"
PKG="$OUT/$NAME.pkg"
productbuild --distribution "$OUT/distribution.xml" --resources "$OUT/resources" --package-path "$OUT/pkgs" "$OUT/unsigned.pkg"
if [[ -n "${SIGN_PKG:-}" ]]; then productsign --sign "$SIGN_PKG" "$OUT/unsigned.pkg" "$PKG"; else mv "$OUT/unsigned.pkg" "$PKG"; fi

if [[ -n "${SIGN_PKG:-}" && ( -n "${NOTARY_PROFILE:-}" || -n "${APPLE_ID:-}" ) ]]; then
  echo "==> Notarize"
  if [[ -n "${NOTARY_PROFILE:-}" ]]; then xcrun notarytool submit "$PKG" --keychain-profile "$NOTARY_PROFILE" --wait
  else xcrun notarytool submit "$PKG" --apple-id "$APPLE_ID" --team-id "$APPLE_TEAM_ID" --password "$APPLE_APP_PASSWORD" --wait; fi
  xcrun stapler staple "$PKG"
fi

echo "==> Zip"
mkdir -p "$OUT/$NAME/Plug-ins (manual install)/AU" "$OUT/$NAME/Plug-ins (manual install)/VST3"
cp "$PKG" "$OUT/$NAME/"
cp -R "$OUT"/stage/au-*/Library/Audio/Plug-Ins/Components/*.component "$OUT/$NAME/Plug-ins (manual install)/AU/"
cp -R "$OUT"/stage/vst3-*/Library/Audio/Plug-Ins/VST3/*.vst3 "$OUT/$NAME/Plug-ins (manual install)/VST3/"
[[ -f docs/release/SebAudio-Manual.pdf ]] && cp docs/release/SebAudio-Manual.pdf "$OUT/$NAME/"
cp docs/release/INSTALL.txt tools/release/LICENSE.txt docs/release/THIRD_PARTY_NOTICES.txt "$OUT/$NAME/"
(cd "$OUT" && ditto -c -k --keepParent "$NAME" "$NAME.zip")
rm -rf "$OUT/stage" "$OUT/pkgs" "$OUT/resources" "$OUT/distribution.xml"
echo "==> Done: $OUT/$NAME.zip"
