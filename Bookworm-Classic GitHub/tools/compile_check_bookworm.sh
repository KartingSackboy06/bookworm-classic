#!/bin/sh
# Syntax-check every translated .cpp with clang (no linking). Run from the Bookworm-Translator folder:
#   sh tools/compile_check_bookworm.sh            (uses out_all)
# Writes (all in compile_report/): summary.txt (top error kinds), by_file.txt (error count per file),
# first_errors.txt (first 3 errors of every failing file), all_errors.txt (unique errors).
# The Zuma platform layer is not used: errors about XNA/MonoGame types (Color, Texture2D, ...) are expected until the Vita shim exists
# and are counted separately in xna_pending.txt.
OUT=${1:-out_all}
ROOT=$(pwd)
RPT="$ROOT/compile_report"
rm -rf "$RPT"; mkdir -p "$RPT/raw"
cd "$OUT" || exit 1
ls *.cpp > "$RPT/_list.txt"
echo "compiling $(wc -l < "$RPT/_list.txt") files (4 at a time) ..."
xargs -P 4 -n 1 sh -c 'clang++ -std=c++17 -fsyntax-only -ferror-limit=0 -Wno-everything -I ../runtime -I . -I ../platform "$0" > "../compile_report/raw/$0.txt" 2>&1' < "$RPT/_list.txt"
cd "$ROOT"
cat "$RPT"/raw/*.txt | grep "error:" | sort -u > "$RPT/all_errors.txt"
TOTAL=$(wc -l < "$RPT/all_errors.txt")
sed -n 's/^struct \([A-Za-z0-9_]*\);$/\1/p' "$OUT/xna_fwd.h" 2>/dev/null > "$RPT/_xna_names.txt"
cat "$OUT/xna_value_names.txt" >> "$RPT/_xna_names.txt" 2>/dev/null
if [ -s "$RPT/_xna_names.txt" ]; then grep -w -F -f "$RPT/_xna_names.txt" "$RPT/all_errors.txt" > "$RPT/xna_pending.txt"; else : > "$RPT/xna_pending.txt"; fi
grep -v -x -F -f "$RPT/xna_pending.txt" "$RPT/all_errors.txt" > "$RPT/real_errors.txt"
sed 's/^[^ ]* error: //' "$RPT/real_errors.txt" | sed "s/'[^']*'/'X'/g" | sort | uniq -c | sort -rn | head -60 > "$RPT/summary.txt"
for f in "$RPT"/raw/*.txt; do n=$(grep -c "error:" "$f"); [ "$n" -gt 0 ] && echo "$n $(basename "$f" .txt)"; done | sort -rn > "$RPT/by_file.txt"
for f in "$RPT"/raw/*.txt; do if grep -q "error:" "$f"; then echo "== $(basename "$f" .txt)"; grep "error:" "$f" | head -3; fi; done > "$RPT/first_errors.txt"
# context.txt: every error that is not an obvious knock-on, with the C++ source line it points at
grep -v -E "incomplete type|has incomplete type|unknown type name '(Color|Point|Keys|Buttons)'" "$RPT/real_errors.txt" | awk '!seen[$0]++' | head -700 | while IFS= read -r l; do
  f=${l%%:*}; rest=${l#*:}; n=${rest%%:*}
  echo "$l"
  case "$n" in ''|*[!0-9]*) ;; *) sed -n "${n}p" "$OUT/$f" 2>/dev/null | cut -c1-300 | sed 's/^/      > /';; esac
done > "$RPT/context.txt"
echo
echo "==== C++ SYNTAX CHECK: $(wc -l < "$RPT/real_errors.txt") real errors (+ $(wc -l < "$RPT/xna_pending.txt") waiting on the Vita XNA shim), $(wc -l < "$RPT/by_file.txt") of $(wc -l < "$RPT/_list.txt") files have errors ===="
head -15 "$RPT/summary.txt"
echo "$(date '+%Y-%m-%d %H:%M')  real=$(wc -l < "$RPT/real_errors.txt") xna=$(wc -l < "$RPT/xna_pending.txt")" >> "$ROOT/compile_history.txt"
echo
echo "Upload compile_report/summary.txt, by_file.txt, first_errors.txt, context.txt (and compile_history.txt)."
