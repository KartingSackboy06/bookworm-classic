#!/bin/sh
# Bookworm translation run. Usage (from anywhere):
#   sh tools/run_translate.sh "<folder of the bookworm-enhanced git clone (the one that holds Bookworm/ and SexyFramework/)>"
set -e
cd "$(dirname "$0")/.."
SRC="$1"
if [ -z "$SRC" ]; then echo 'usage: sh tools/run_translate.sh "<bookworm-enhanced clone folder>"'; exit 1; fi
python3 tools/prep_bookworm_src.py "$SRC" work_src
dotnet build Cs2Cpp -nologo -v q 2>&1 | tail -15
dotnet run --project Cs2Cpp --no-build -- out_all work_src/BookwormGame_src work_src/SexyFramework_src shims_cs 2>&1 | tee translate_log.txt | tail -40
if [ ! -f out_all/report.txt ]; then
  echo
  echo "TRANSLATION FAILED: out_all/report.txt was not written. Do not run the compile check. Please upload translate_log.txt."
  exit 1
fi
echo
echo "--- progress history (translate_history.txt) ---"
cat translate_history.txt 2>/dev/null || true
echo
echo "Done. Please upload out_all/report.txt (and translate_log.txt if the run failed or looked wrong)."
