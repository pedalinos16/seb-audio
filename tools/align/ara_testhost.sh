#!/usr/bin/env bash
# Build the ARA SDK's ARATestHost (Apache 2.0; needs the VST3 SDK, used here only as a test tool and never shipped) and run
# Align's ARA plug-in through it on Linux:
#   - the host's generic test cases (model updates, cloning, archiving, playback rendering)
#   - tools/align/ara_test/AlignARATest.cpp: guide track + dub track, render, move the dub region, render again
# Evaluation: timing of the rendered dub against the guide (align-cli), before / after.
# Usage: tools/align/ara_testhost.sh   (after building Align_VST3 and align-cli in build/, and fetching the corpus)
set -euo pipefail
cd "$(dirname "$0")/../.."
ROOT=$PWD
W=$ROOT/build/ara_testhost
mkdir -p "$W"
if [[ ! -d "$W/ARA_SDK/ARA_Examples/TestHost" ]]; then
  git clone -q --depth 1 --branch releases/2.2.0 --recurse-submodules --shallow-submodules https://github.com/Celemony/ARA_SDK "$W/ARA_SDK"
fi
if [[ ! -d "$W/vst3sdk/public.sdk" ]]; then
  git clone -q --depth=1 --shallow-submodules --single-branch --branch v3.7.1_build_50 https://github.com/steinbergmedia/vst3sdk.git "$W/vst3sdk"
  git -C "$W/vst3sdk" submodule update --init --depth=1 -- base cmake pluginterfaces public.sdk
fi
TH=$W/ARA_SDK/ARA_Examples/TestHost
# test-host bug fix: the WAV loader's chunk search loops forever at the end of a file without an iXML chunk
python3 - "$W/ARA_SDK/ARA_Examples/3rdParty/ICST_AudioFile/AudioFile.cpp" <<'PY'
import sys; p = sys.argv[1]; s = open(p).read()
old = "\t\tif (fseek (file,chunksize,SEEK_CUR) != 0) {return false;} \n\t\tfread (&data, sizeof(int), 1, file);"
new = "\t\tif (fseek (file,chunksize,SEEK_CUR) != 0) {return false;} \n\t\tif (fread (&data, sizeof(int), 1, file) != 1) {return false;}"
if old in s: open(p, "w").write(s.replace(old, new))
PY
cp "$ROOT/tools/align/ara_test/AlignARATest.cpp" "$TH/AlignARATest.cpp"
grep -q testAlignGuideDub "$TH/main.cpp" || {
  sed -i 's|^#include "TestCases.h"|#include "TestCases.h"\nvoid testAlignGuideDub (PlugInEntry* plugInEntry, const AudioFileList\& audioFiles);|' "$TH/main.cpp"
  sed -i 's|    if (shouldTest ("PropertyUpdates"))|    if (ARA::contains (testCases, std::string ("AlignGuideDub")))\n        testAlignGuideDub (plugInEntry.get (), audioFiles);\n    if (shouldTest ("PropertyUpdates"))|' "$TH/main.cpp"
}
grep -q AlignARATest.cpp "$W/ARA_SDK/ARA_Examples/CMakeLists.txt" || \
  echo 'target_sources(ARATestHost PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/TestHost/AlignARATest.cpp")' >> "$W/ARA_SDK/ARA_Examples/CMakeLists.txt"
# CMAKE_POLICY_VERSION_MINIMUM: the SDKs' older cmake_minimum_required is refused by CMake >= 4 without it (no effect before)
cmake -S "$W/ARA_SDK/ARA_Examples" -B "$W/build" -DCMAKE_BUILD_TYPE=Release -DARA_VST3_SDK_DIR="$W/vst3sdk" -DARA_SETUP_DEBUGGING=OFF \
      -DCMAKE_POLICY_VERSION_MINIMUM=3.5 "-DCMAKE_CXX_FLAGS=-include limits -include cstdint -include cstring" > "$W/configure.log" 2>&1 \
  || { echo "test host: cmake configure failed" >&2; tail -40 "$W/configure.log" >&2; exit 1; }
cmake --build "$W/build" --target ARATestHost -j"$(nproc)" > "$W/build.log" 2>&1 || { echo "test host: build failed" >&2; tail -40 "$W/build.log" >&2; exit 1; }
HOST=$W/build/bin/Release/ARATestHost
SO=$(find "$ROOT/build/Align/Align_artefacts" -path '*VST3*' -name '*.so' | head -1)
[[ -n "$SO" ]] || { echo "Align VST3 not built (cmake --build build --target Align_VST3)" >&2; exit 1; }
OUT=$W/run; mkdir -p "$OUT"
python3 "$ROOT/tools/align/ara_eval.py" prepare "$OUT"
echo "==> generic ARA host test cases"
xvfb-run -a "$HOST" -vst3 "$SO" -test PropertyUpdates ContentUpdates ContentReading ModificationCloning Archiving PlaybackRendering \
  -file "$OUT/guide.wav" "$OUT/dub.wav" > "$OUT/generic.log" 2>&1 && echo "generic: OK" || { echo "generic: FAILED (see $OUT/generic.log)"; exit 1; }
echo "==> Align guide / dub scenario"
ALIGN_ARA_OUT=$OUT xvfb-run -a "$HOST" -vst3 "$SO" -test AlignGuideDub -file "$OUT/guide.wav" "$OUT/dub.wav" > "$OUT/align.log" 2>&1 \
  || { echo "scenario: FAILED (see $OUT/align.log)"; exit 1; }
python3 "$ROOT/tools/align/ara_eval.py" evaluate "$OUT"
