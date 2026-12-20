#!/bin/sh
# Compile-check the PLATFORM files too (the ones compile_check.sh skips) and list every XNA/Android API they need.
# The result is the work list for the Vita layer: which types and members the C++ shim must provide.
#   sh tools/compile_check_platform.sh out_all
# Writes: platform_errors.txt (unique errors, platform files only), platform_summary.txt (counts by message), xna_api_needed.txt (counts per missing type/member).
OUT=${1:-out_all}
ROOT=$(pwd)
rm -rf "$ROOT/cp"; mkdir -p "$ROOT/cp"
cd "$OUT" || exit 1
ls *.cpp | grep -x -F -f "$ROOT/platform_stems.txt" > "$ROOT/cp/_list.txt"
echo "compiling $(wc -l < "$ROOT/cp/_list.txt") platform files"
xargs -P 4 -n 1 sh -c 'clang++ -std=c++17 -fsyntax-only -ferror-limit=0 -Wno-trigraphs -I ../runtime -I ../platform -I . "$0" > "../cp/$0.txt" 2>&1' < "$ROOT/cp/_list.txt"
cd "$ROOT"
cat cp/*.txt | grep "error:" | sort -u > platform_errors_all.txt
# Android-only files (replaced wholesale by the Vita layer, listed in platform_android_only.txt) are reported separately
sed 's|.*|^(\./)?&\.|' platform_android_only.txt > cp/_and.txt
grep -E -f cp/_and.txt platform_errors_all.txt > platform_errors_android.txt
grep -v -E -f cp/_and.txt platform_errors_all.txt > platform_errors.txt
echo "android-only file errors (ignored for now): $(wc -l < platform_errors_android.txt)"
{
  sed -n "s/.*error: no member named '\([^']*\)' in '\([^']*\)'.*/\2.\1/p" platform_errors.txt
  sed -n "s/.*error: no member named '\([^']*\)' in namespace '\([^']*\)'.*/\2::\1/p" platform_errors.txt
  sed -n "s/.*error: unknown type name '\([^']*\)'.*/type \1/p" platform_errors.txt
  sed -n "s/.*error: \(member access into\|allocation of\) incomplete type '\([^']*\)'.*/type \2 (needs a definition)/p" platform_errors.txt
  sed -n "s/.*error: use of undeclared identifier '\([^']*\)'.*/identifier \1/p" platform_errors.txt
} | sort | uniq -c | sort -rn > xna_api_needed.txt
sed 's/^[^ ]* //' platform_errors.txt | sort | uniq -c | sort -rn > platform_summary.txt
echo "platform errors: $(wc -l < platform_errors.txt)   distinct missing API items: $(wc -l < xna_api_needed.txt)"
echo "see xna_api_needed.txt"
