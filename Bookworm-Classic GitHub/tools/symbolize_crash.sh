#!/bin/sh
# Names the crash in a Vita core dump (needs Docker and python3; run in the folder of the build that crashed):
#   sh tools/symbolize_crash.sh path/to/xxxx.psp2dmp
python3 tools/crash_report.py "$1" --elf vita/build/BookwormVita
