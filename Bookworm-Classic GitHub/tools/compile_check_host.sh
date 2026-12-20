#!/bin/sh
# Syntax-check the hand-written Vita platform files (platform/*.cpp) on the host against the translated game (out_all), non-Vita branch.
#   sh tools/compile_check_host.sh [out_all]       run from the project root
# Writes platform_report/errors.txt (every error, de-duplicated) and prints a count. Upload errors.txt.
OUT=${1:-out_all}
ROOT=$(pwd)
rm -rf "$ROOT/platform_report"; mkdir -p "$ROOT/platform_report"
for f in bookworm_main bookworm_platform bookworm_native bookworm_texpack bookworm_music xna_shim vita_gfx vita_audio vita_input vita_memtrack; do
  clang++ -std=c++17 -fsyntax-only -ferror-limit=0 -Wno-trigraphs -I "$ROOT/platform" -I "$ROOT/runtime" -I "$ROOT/$OUT" "$ROOT/platform/$f.cpp" > "$ROOT/platform_report/$f.txt" 2>&1
  echo "$f: $(grep -c 'error:' "$ROOT/platform_report/$f.txt") errors"
done
cat "$ROOT"/platform_report/*.txt | grep -A2 'error:' | awk '!seen[$0]++' > "$ROOT/platform_report/errors.txt"
echo "total error lines: $(grep -c 'error:' "$ROOT/platform_report/errors.txt")  -> platform_report/errors.txt"
