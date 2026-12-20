# zuma-translator-v0.7
See HANDOFF.md and changelog/CHANGES-v0.7.md. Quick start (needs the .NET SDK and internet for the first NuGet restore):

    dotnet build Cs2Cpp 2>&1 | tail -30
    dotnet run --project Cs2Cpp -- out_smoke samples
    clang++ -std=c++17 -fsyntax-only -I runtime -I out_smoke out_smoke/Mini.cpp out_smoke/Patterns.cpp out_smoke/Features04.cpp

Mini.cpp should fail only at the lambda. Patterns.cpp and Features04.cpp should compile with no errors
(Features04 calls int.TryParse; if the runtime lacks cs::Int32::TryParse that is the one expected error).
Quote or avoid a bare `*` in the shell: zsh expands it into file names.
