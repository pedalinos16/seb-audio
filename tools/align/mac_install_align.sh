#!/usr/bin/env bash
# Build, test, install and validate only Align on macOS (no other plug-ins):
#   bash tools/align/mac_install_align.sh
set -euo pipefail
cd "$(dirname "$0")/../.."
[[ "$(uname)" == "Darwin" ]] || { echo "macOS only" >&2; exit 1; }
command -v cmake >/dev/null || export PATH="/Applications/CMake.app/Contents/bin:$PATH"
B=build-release
[[ -f "$B/CMakeCache.txt" ]] || cmake -S . -B "$B" -DCMAKE_BUILD_TYPE=Release -DPEQ_BUILD_TESTS=ON
echo "==> Build"
cmake --build "$B" --config Release -j "$(sysctl -n hw.ncpu)" --target Align_AU Align_Standalone align_tests align_app_tests align-cli
echo "==> Tests"
"$B/Align/align_tests" | tail -2
"$B/Align/align_app_tests_artefacts/Release/align_app_tests" | tail -2
echo "==> Install"
DEST="$HOME/Library/Audio/Plug-Ins/Components"; mkdir -p "$DEST"
rm -rf "$DEST/SebAudio_Align.component"
cp -R "$B/Align/Align_artefacts/Release/AU/SebAudio_Align.component" "$DEST/"
codesign --force --deep -s - "$DEST/SebAudio_Align.component"
mkdir -p "$HOME/Applications"; rm -rf "$HOME/Applications/SebAudio_Align.app"
cp -R "$B/Align/Align_artefacts/Release/Standalone/SebAudio_Align.app" "$HOME/Applications/"
codesign --force --deep -s - "$HOME/Applications/SebAudio_Align.app"
killall -9 AudioComponentRegistrar 2>/dev/null || true
rm -f "$HOME/Library/Logs/SebAudio_Align.log"
echo "==> auval"
auval -v aufx Aln1 SbAu | tail -4
echo "==> Done. Restart Logic. ARA log: ~/Library/Logs/SebAudio_Align.log"
