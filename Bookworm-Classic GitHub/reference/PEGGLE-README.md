# Peggle-Translator (started 2026-11-20 from the Zuma translator, engine unchanged)
What is different from the Zuma project:
- `Cs2Cpp/Program.cs`: Zuma SourcePatches and ZumaMem BodyOverrides removed (the patch mechanism is intact). Peggle patches live in
  `tools/prep_peggle_src.py` instead (python, testable without .NET); it copies the ILSpy output to `work_src/` and patches the copy.
- Not translated: NVorbis_src (replaced later by a native stb_vorbis MusicPlayer), PeggleClassic_src (Android host -> Vita main.cpp),
  VorbisMusicPlayer.cs. UpdateChecker.cs is replaced by an offline stub (no network on the Vita).
- `zuma_reference/`: the Zuma-only platform file lists and Zuma shims, kept for reference. They do NOT apply to Peggle
  (Peggle's SexyFramework is a different, slimmer framework that calls MonoGame directly).
- `platform/` and `vita/` are still the Zuma versions (renamed/edited in later rounds, once the translation result shows what is needed).

## First run (translation only; no C++ build yet)
    cd <folder where Peggle-Translator was unzipped>
    sh Peggle-Translator/tools/run_translate.sh "/Users/bridgerwinward/Downloads/Peggle Nights Android Testing/Claude Assets/src"
Expected: "applied ..." lines for 8 patches, 0 "NOT APPLIED", then "parsed N files", and out_all/ with .h/.cpp files plus report.txt.
This round is a DISCOVERY run: CS_TODO_* entries and "unresolved types" in report.txt are the work list.
