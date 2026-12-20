#!/bin/sh
# Turns the [alloc] sites in ux0:data/bookworm-classic/log.txt into function names, summed over the whole run (needs Docker; run in the folder of the build that produced the log).
#   sh tools/symbolize_log.sh log.txt > alloc_sites.txt
LOG="${1:-log.txt}"
ELF=vita/build/BookwormVita
[ -f "$LOG" ] || { echo "no such log file: $LOG" >&2; exit 1; }
[ -f "$ELF" ] || { echo "no $ELF - run this in the folder of the build that produced the log" >&2; exit 1; }
docker run --rm -v "$PWD:/w" -w /w vitasdk/vitasdk:latest sh /w/tools/symbolize_inner.sh "$LOG" "$ELF"
