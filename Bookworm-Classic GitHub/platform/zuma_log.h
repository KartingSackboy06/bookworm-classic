#pragma once
// Debug logging switch (same idea as LOADER_DEBUG in the Insaniquarium loader).
//   Release build (default):  sh vita/build.sh            -> ZUMA_RELEASE is defined, ZLOG(...) compiles to nothing, no allocation tracking
//   Debug build:              BOOKWORM_DEBUG=ON sh vita/build.sh -> every ZLOG line, the 5-second watchdog, the 300-frame stats and the heap profiler are back
// Errors (out of memory, exceptions, missing files, GL errors) are NOT behind ZLOG: they are always written to log.txt.
// Host builds (tests, compile checks) define neither macro and behave like a debug build.
#include <cstdio>
#ifdef ZUMA_RELEASE
#define ZLOG(...) do {} while (0)
#else
#define ZLOG(...) std::fprintf(stderr, __VA_ARGS__)
#endif
