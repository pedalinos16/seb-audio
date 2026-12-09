#!/usr/bin/env bash
# Seb Audio release packaging (Windows, x64): VST3 (Align: VST3 with ARA 2), Inno Setup installer, manual, zip.
# Runs in Git Bash on Windows (GitHub runner windows-latest); needs Inno Setup 6 (iscc) and 7-Zip.
#
#   tools/release/package_windows.sh                       # configure + build all VST3s, then package
#   PREBUILT_DIR=dir tools/release/package_windows.sh      # package VST3 bundles built elsewhere (release workflow)
#
# Optional code signing (Authenticode; without it Windows SmartScreen warns once):
#   WIN_CERT_PFX=path to a .pfx, WIN_CERT_PASSWORD   (signs every plug-in binary and the installer with signtool)
set -euo pipefail
cd "$(dirname "$0")/../.."
ROOT=$PWD
VERSION=$(grep -m1 -A3 'PRODUCT_NAME "SebAudio_PEQ"' CMakeLists.txt | sed -n 's/.*VERSION \([0-9.]*\).*/\1/p')
VERSION=${VERSION:-2.2.0}
BUILD=${BUILD_DIR:-build-dist}
OUT=$ROOT/dist
NAME="SebAudio-$VERSION-Windows"
PLUGINS=(SebAudio_PEQ SebAudio_Ess SebAudio_Calm SebAudio_Bands SebAudio_Ceiling SebAudio_Press SebAudio_Rider SebAudio_Compare SebAudio_CompareSend SebAudio_Hours SebAudio_FixHum SebAudio_FixPlosive SebAudio_FixBreath SebAudio_FixClick SebAudio_FixCrackle SebAudio_FixClip SebAudio_FixNoise SebAudio_Fix SebAudio_Reveal SebAudio_Align)

case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) ;; *) echo "Windows (Git Bash) only" >&2; exit 1 ;; esac

if [[ -n "${PREBUILT_DIR:-}" ]]; then
  echo "==> Package prebuilt bundles from $PREBUILT_DIR"
  SEARCH=$PREBUILT_DIR; ONLY="*"
else
  echo "==> Build $VERSION (x64, VST3)"
  cmake -S . -B "$BUILD" -DPEQ_BUILD_VST3=ON -DPEQ_BUILD_STANDALONE=OFF -DPEQ_BUILD_TESTS=OFF
  T=(); for t in PEQ Ess Calm Bands Ceiling Press Rider Compare CompareSend Hours FixHum FixPlosive FixBreath FixClick FixCrackle FixClip FixNoise FixSuite Reveal Align; do T+=(--target "${t}_VST3"); done
  cmake --build "$BUILD" --config Release --parallel "${T[@]}"
  SEARCH=$BUILD; ONLY="*Release*"
fi

desc() {
  case "$1" in
    SebAudio_PEQ) echo "Equal: 24-band dynamic parametric EQ" ;; SebAudio_Ess) echo "Ess: de-esser" ;; SebAudio_Calm) echo "Calm: dynamic resonance suppressor" ;;
    SebAudio_Bands) echo "Bands: multiband dynamics" ;; SebAudio_Ceiling) echo "Ceiling: true-peak mastering limiter" ;; SebAudio_Press) echo "Press: compressor" ;;
    SebAudio_Rider) echo "Ride: automatic vocal leveler" ;; SebAudio_Compare) echo "Compare: reference-track comparison" ;;
    SebAudio_CompareSend) echo "Compare Send: send companion for Compare" ;; SebAudio_Hours) echo "Hours: project time tracking" ;;
    SebAudio_FixHum) echo "Fix Hum: tracked 50/60 Hz hum removal" ;; SebAudio_FixPlosive) echo "Fix Plosive: plosive pop removal" ;;
    SebAudio_FixBreath) echo "Fix Breath: breath control" ;; SebAudio_FixClick) echo "Fix Click: click and mouth-click removal" ;;
    SebAudio_FixCrackle) echo "Fix Crackle: crackle removal" ;; SebAudio_FixClip) echo "Fix Clip: declipping" ;;
    SebAudio_FixNoise) echo "Fix Noise: broadband and tonal noise reduction" ;; SebAudio_Fix) echo "Fix: the repair suite, all seven modules as one chain" ;;
    SebAudio_Reveal) echo "Reveal: masking analyzer and unmasking processor" ;; SebAudio_Align) echo "Align: vocal alignment (VST3 with ARA 2)" ;;
    *) echo "$1" ;;
  esac
}

SIGNTOOL=""
if [[ -n "${WIN_CERT_PFX:-}" ]]; then
  SIGNTOOL=$(ls "/c/Program Files (x86)/Windows Kits/10/bin/"*/x64/signtool.exe 2>/dev/null | sort -V | tail -1)
  [[ -n "$SIGNTOOL" ]] || { echo "signtool.exe not found" >&2; exit 1; }
fi
sign() { [[ -z "$SIGNTOOL" ]] && return 0
  "$SIGNTOOL" sign //fd sha256 //tr http://timestamp.digicert.com //td sha256 //f "$(cygpath -w "$WIN_CERT_PFX")" //p "$WIN_CERT_PASSWORD" "$(cygpath -w "$1")"; }

rm -rf "$OUT" && mkdir -p "$OUT/stage/VST3"
# The Inno Setup script is written line by line with printf (LF line endings are fine for Inno Setup). No ANSI-C quoted
# strings or command substitutions inside quotes here: Git Bash on the Windows runner failed to parse those.
COMP="$OUT/components.part"; FILESP="$OUT/files.part"; : > "$COMP"; : > "$FILESP"
for p in "${PLUGINS[@]}"; do
  vst=$(find "$SEARCH" -type d -name "$p.vst3" -path "$ONLY" -prune | head -1)
  [[ -n "$vst" ]] || { echo "missing build output for $p" >&2; exit 1; }
  cp -R "$vst" "$OUT/stage/VST3/"
  bin=$(find "$OUT/stage/VST3/$p.vst3" -type f -name "$p.vst3" | head -1)
  [[ -n "$bin" ]] || { echo "no binary in $p.vst3" >&2; exit 1; }
  sign "$bin"
  short=${p#SebAudio_}; lower=$(echo "$short" | tr 'A-Z' 'a-z')
  d=$(desc "$p")
  printf 'Name: "%s"; Description: "%s"; Types: full custom\n' "$lower" "$d" >> "$COMP"
  printf 'Source: "stage\\VST3\\%s.vst3\\*"; DestDir: "{commoncf64}\\VST3\\%s.vst3"; Components: %s; Flags: ignoreversion recursesubdirs createallsubdirs\n' "$p" "$p" "$lower" >> "$FILESP"
done

echo "==> Installer (choose the plug-ins under 'Select Components')"
cp tools/release/LICENSE.txt "$OUT/license.txt"
cp docs/release/INSTALL.txt docs/release/THIRD_PARTY_NOTICES.txt "$OUT/"
HAS_PDF=0
if [[ -f docs/release/SebAudio-Manual.pdf ]]; then cp docs/release/SebAudio-Manual.pdf "$OUT/"; HAS_PDF=1; fi
ISS="$OUT/SebAudio.iss"
cat > "$ISS" <<ISS
; generated by tools/release/package_windows.sh
[Setup]
AppId={{6E1B7C52-3F0A-4F44-9A39-5EB0A0D1C2A1}
AppName=Seb Audio
AppVersion=$VERSION
AppVerName=Seb Audio $VERSION
AppPublisher=Seb Audio
DefaultDirName={autopf}\\Seb Audio
DefaultGroupName=Seb Audio
DisableProgramGroupPage=yes
LicenseFile=license.txt
OutputDir=.
OutputBaseFilename=$NAME-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
UninstallDisplayName=Seb Audio $VERSION

[Types]
Name: "full"; Description: "All plug-ins"
Name: "custom"; Description: "Choose plug-ins"; Flags: iscustom

[Components]
ISS
cat "$COMP" >> "$ISS"
printf '\n[Files]\n' >> "$ISS"
cat "$FILESP" >> "$ISS"
for f in INSTALL.txt THIRD_PARTY_NOTICES.txt license.txt; do
  printf 'Source: "%s"; DestDir: "{app}"; Flags: ignoreversion\n' "$f" >> "$ISS"
done
if [[ $HAS_PDF == 1 ]]; then printf 'Source: "SebAudio-Manual.pdf"; DestDir: "{app}"; Flags: ignoreversion\n' >> "$ISS"; fi
printf '\n[Icons]\n' >> "$ISS"
printf 'Name: "{group}\\Uninstall Seb Audio"; Filename: "{uninstallexe}"\n' >> "$ISS"
if [[ $HAS_PDF == 1 ]]; then printf 'Name: "{group}\\Seb Audio Manual"; Filename: "{app}\\SebAudio-Manual.pdf"\n' >> "$ISS"; fi
rm -f "$COMP" "$FILESP"
ISCC=$(command -v iscc || command -v ISCC || ls "/c/Program Files (x86)/Inno Setup 6/ISCC.exe" 2>/dev/null || true)
[[ -n "$ISCC" ]] || { echo "Inno Setup (ISCC.exe) not found" >&2; exit 1; }
(cd "$OUT" && "$ISCC" //Q SebAudio.iss)
SETUP="$OUT/$NAME-Setup.exe"
[[ -f "$SETUP" ]] || { echo "installer was not created" >&2; exit 1; }
sign "$SETUP"

echo "==> Zip"
mkdir -p "$OUT/$NAME/Plug-ins (manual install)/VST3"
cp "$SETUP" "$OUT/$NAME/"
cp -R "$OUT"/stage/VST3/*.vst3 "$OUT/$NAME/Plug-ins (manual install)/VST3/"
cp "$OUT"/INSTALL.txt "$OUT"/THIRD_PARTY_NOTICES.txt "$OUT/$NAME/"
cp "$OUT/license.txt" "$OUT/$NAME/LICENSE.txt"
[[ -f "$OUT/SebAudio-Manual.pdf" ]] && cp "$OUT/SebAudio-Manual.pdf" "$OUT/$NAME/"
(cd "$OUT" && 7z a -tzip -bd -mx=7 "$NAME.zip" "$NAME" > /dev/null)
rm -rf "$OUT/stage" "$OUT/$NAME" "$OUT"/*.txt "$OUT"/*.pdf "$OUT/SebAudio.iss"
echo "==> Done: $OUT/$NAME.zip"
