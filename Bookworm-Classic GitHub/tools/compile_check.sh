#!/bin/sh
# Syntax-check every translated .cpp with clang, except the platform files listed in platform_files.txt.
# Run from the translator folder:   sh tools/compile_check.sh out_all
# Writes compile_errors.txt (unique errors), compile_summary.txt (counts), compile_errors_vita_pending.txt
# (errors that only mention XNA/Android types from xna_fwd.h: they disappear once the Vita layer defines them).
OUT=${1:-out_all}
ROOT=$(pwd)
rm -rf "$ROOT/ce"; mkdir -p "$ROOT/ce"
cd "$OUT" || exit 1
ls *.cpp | grep -v -x -F -f "$ROOT/platform_stems.txt" > "$ROOT/ce/_list.txt"
echo "compiling $(wc -l < "$ROOT/ce/_list.txt") files ($(wc -l < "$ROOT/platform_stems.txt") platform files skipped)"
xargs -P 4 -n 1 sh -c 'clang++ -std=c++17 -fsyntax-only -ferror-limit=0 -Wno-trigraphs -I ../runtime -I ../platform -I . "$0" > "../ce/$0.txt" 2>&1' < "$ROOT/ce/_list.txt"
cd "$ROOT"
# the hand-written shim must compile too (platform/xna_shim.cpp includes platform/xna_shim.h and the translated leaf headers)
for f in xna_shim xna_content main vita_StorageFile vita_WebBrowserTask vita_GamerServicesComponent vita_memtrack vita_gamestate vita_gfx vita_input vita_audio; do ( cd "$OUT" && clang++ -std=c++17 -fsyntax-only -ferror-limit=0 -Wno-trigraphs -I ../runtime -I ../platform -I . ../platform/$f.cpp > ../ce/$f.cpp.txt 2>&1 ); done
cat ce/*.txt | grep "error:" | grep -v -E -f platform_regex.txt | sort -u > compile_errors_all.txt
# names of XNA/Android types that are only forward-declared
sed -n 's/^struct \([A-Za-z0-9_]*\);$/\1/p' "$OUT/xna_fwd.h" > ce/_xna_names.txt
cat "$OUT/xna_value_names.txt" >> ce/_xna_names.txt 2>/dev/null   # by-value XNA structs/enums (SurfaceFormat, ...)
# types the hand-written shim now defines are no longer "pending": errors that mention them are real
sed -n 's/^struct \([A-Za-z0-9_]*\).*/\1/p' platform/xna_shim.h | sort -u > ce/_shim_names.txt
grep -v -x -F -f ce/_shim_names.txt ce/_xna_names.txt > ce/_xna_names2.txt; mv ce/_xna_names2.txt ce/_xna_names.txt
# pending_regex.txt: known knock-on errors whose root cause is inside a platform header (see the project notes)
grep -w -F -f ce/_xna_names.txt compile_errors_all.txt > ce/_p1.txt
grep -E -f pending_regex.txt compile_errors_all.txt > ce/_p2.txt
sort -u ce/_p1.txt ce/_p2.txt > compile_errors_vita_pending.txt
grep -v -x -F -f compile_errors_vita_pending.txt compile_errors_all.txt > compile_errors.txt
sed 's/^[^ ]* //' compile_errors.txt | sort | uniq -c | sort -rn > compile_summary.txt
echo "real errors: $(wc -l < compile_errors.txt)   pending-on-Vita-layer errors: $(wc -l < compile_errors_vita_pending.txt)"
