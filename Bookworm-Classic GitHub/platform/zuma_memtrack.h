#pragma once
#include <vector>
#include <cstdint>
// see vita_memtrack.cpp / vita_gamestate.cpp
const char* bookworm_last_load();                       // bookworm_native.cpp: path of the image being decoded (for the out-of-memory line)
unsigned zuma_ms();                                   // milliseconds since the app started
unsigned long long zuma_us();                         // microseconds, monotonic
extern "C" void zuma_mem_report(const char* tag);     // heap use + the top allocation sites since the last report -> log.txt
void zuma_start_watchdog();                           // background thread: a [watch] line every 5 s (stall detection)
void zuma_set_phase(const char* phase);               // what the main thread is doing, shown in [watch] lines
void zuma_set_frame(int frame);                       // frame counter, shown in [watch] lines
void zuma_log_game_state();                           // loading-state flags of the game (vita_gamestate.cpp)
extern unsigned long g_zumaPcmBytes, g_zumaTexBytes;  // decoded sound / texture bytes so far (xna_content.cpp)

bool zuma_read_file(const char* path, std::vector<uint8_t>& out);   // whole file via sceIoRead (1 MB chunks) on the Vita; logs [io] for files >= 1 MB
