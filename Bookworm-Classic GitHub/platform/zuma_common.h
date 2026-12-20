#pragma once
// Stand-in for the Insaniquarium loader's common.h, so intro_video.c (copied unchanged except for this include) builds here.
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#define DATA_DIR "ux0:data/bookworm-classic"
#ifdef __cplusplus
extern "C" {
#endif
void game_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));   // defined in main.cpp: one line of log.txt
#ifdef __cplusplus
}
#endif
#define LOG(...) game_log(__VA_ARGS__)
// Per-second playback status etc. The intro is short, so it stays on while the graphics layer is being brought up.
#ifdef ZUMA_RELEASE
#define DLOG(...) ((void)0)   // release build: no per-second playback lines (BOOKWORM_DEBUG=ON sh vita/build.sh brings them back)
#else
#define DLOG(...) game_log(__VA_ARGS__)
#endif
