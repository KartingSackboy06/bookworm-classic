#!/bin/sh
# Same check as compile_check.sh, but with the real Vita compiler (arm-vita-eabi-g++, GCC) inside the VitaSDK Docker image.
# Finds GCC-only problems early (clang is more lenient in a few places). Needs Docker.
#   sh tools/compile_check_vita.sh out_all
# Writes compile_errors_gcc.txt (unique errors; platform files skipped as in compile_check.sh) and compile_summary_gcc.txt.
OUT=${1:-out_all}
ROOT=$(pwd)
rm -rf "$ROOT/cg"; mkdir -p "$ROOT/cg"
( cd "$OUT" && ls *.cpp | grep -v -x -F -f "$ROOT/platform_stems.txt" ) > "$ROOT/cg/_list.txt"
echo "compiling $(wc -l < "$ROOT/cg/_list.txt") files with arm-vita-eabi-g++ (platform files skipped)"
docker run --rm -v "$ROOT:/w" -w /w/$OUT vitasdk/vitasdk:latest sh -c '
  while read f; do
    arm-vita-eabi-g++ -std=gnu++17 -fsyntax-only -w -fmax-errors=0 -I ../runtime -I ../platform -I . "$f" > "../cg/$f.txt" 2>&1
  done < ../cg/_list.txt'
# the hand-written platform sources must compile with GCC too
docker run --rm -v "$ROOT:/w" -w /w/$OUT vitasdk/vitasdk:latest sh -c '
  for f in xna_shim xna_content main vita_StorageFile vita_WebBrowserTask vita_GamerServicesComponent vita_memtrack vita_gamestate vita_gfx vita_input vita_audio; do
    arm-vita-eabi-g++ -std=gnu++17 -fsyntax-only -w -fmax-errors=0 -I ../runtime -I ../platform -I . ../platform/$f.cpp > ../cg/platform_$f.txt 2>&1
  done'
# the C file copied from the Insaniquarium loader (intro videos)
docker run --rm -v "$ROOT:/w" -w /w/$OUT vitasdk/vitasdk:latest sh -c '
  arm-vita-eabi-gcc -std=gnu11 -mfpu=neon -fsyntax-only -Wall -Wno-unused-function -I ../platform ../platform/intro_video.c > ../cg/platform_intro_video.txt 2>&1'
cat cg/*.txt | grep "error:" | grep -v -E -f platform_regex.txt | sort -u > compile_errors_gcc_all.txt
# errors already known as pending-on-Vita-layer are not repeated here
grep -v -w -F -f ce/_xna_names.txt compile_errors_gcc_all.txt 2>/dev/null > compile_errors_gcc.txt || cp compile_errors_gcc_all.txt compile_errors_gcc.txt
sed 's/^[^ ]* //' compile_errors_gcc.txt | sort | uniq -c | sort -rn > compile_summary_gcc.txt
echo "gcc errors: $(wc -l < compile_errors_gcc.txt)   (see compile_summary_gcc.txt)"
