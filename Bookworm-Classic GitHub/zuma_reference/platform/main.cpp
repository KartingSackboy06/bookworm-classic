// main.cpp - Vita entry point. Replaces MainActivity.OnCreate: set up the platform, run the static constructors, create the game, run it.
#include <exception>
#include "zuma_log.h"
#include <new>
#include "zuma_memtrack.h"
#include "xna_shim.h"
#include "static_init.h"
#include "GameMain.h"
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <cstring>
#include "intro_video.h"

#ifdef __vita__
#include <psp2/io/stat.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>
#include <psp2/kernel/threadmgr.h>
// Needs ATTRIBUTE2=12 (365 MiB app memory) in the VPK's param.sfo - set in vita/CMakeLists.txt.
int _newlib_heap_size_user = 216 * 1024 * 1024;
#endif

#define DATA_DIR "ux0:data/zuma"



extern "C" void zuma_log_flush();

// An uncaught C++ exception ends in std::terminate -> abort (the 0xdeadbeef crash dumps). Say which one it was before dying.
static void on_terminate()
{
    std::fprintf(stderr, "[terminate] ");
    try {
        std::exception_ptr ep = std::current_exception();
        if (ep) std::rethrow_exception(ep);
        std::fprintf(stderr, "no active exception\n");
    } catch (std::bad_alloc&) {
        std::fprintf(stderr, "std::bad_alloc (out of memory)\n");
    } catch (cs::Exception& e) {
        std::fprintf(stderr, "cs::Exception: %s\n", e.Message_.IsNull() ? "(none)" : e.Message_.c_str());
    } catch (std::exception& e) {
        std::fprintf(stderr, "std::exception: %s\n", e.what());
    } catch (...) {
        std::fprintf(stderr, "unknown exception\n");
    }
    zuma_mem_report("terminate");
    std::fflush(stderr);
    zuma_log_flush();
    std::abort();
}

#ifdef __vita__
// stdio hands us a line in several pieces. One thread at a time owns the line buffer from its first piece until the newline, and each
// complete line goes out in a single write, so the watchdog thread's lines can no longer land in the middle of the main thread's
// (seen in the v2.18 log).
#include <atomic>
#include <sched.h>
#include <pthread.h>
static std::atomic_flag g_logBusy = ATOMIC_FLAG_INIT;
static char g_logLine[1024];
static int g_logLen = 0;
static pthread_t g_logOwner;

// The log used to open/append/close log.txt on the memory card for EVERY line. That costs tens of ms per line and grows with the file, so the
// ~50-line report every 300 frames froze the game for 0.6-1.7 s (v2.27 log: 300 frames took 5.6-6.8 s while Update+Draw+Present only added up to
// 5.0 s). Now complete lines go into a RAM ring buffer and a low-priority thread writes it out every 250 ms in one open/write/close.
static const int kRing = 256 * 1024;
static char g_ring[kRing];
static int g_ringHead = 0, g_ringTail = 0;              // write position / read position (indices, modulo kRing)
static std::atomic_flag g_ringLock = ATOMIC_FLAG_INIT;
static volatile int g_ringDropped = 0;
static volatile int g_logThreadUp = 0;
static inline void ring_lock() { while (g_ringLock.test_and_set(std::memory_order_acquire)) sched_yield(); }
static inline void ring_unlock() { g_ringLock.clear(std::memory_order_release); }

static void log_put_line(const char* line, int len)
{
    if (!g_logThreadUp) {   // early boot / intro: write straight away
        SceUID fd = sceIoOpen(DATA_DIR "/log.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
        if (fd >= 0) { sceIoWrite(fd, line, len); sceIoClose(fd); }
        return;
    }
    ring_lock();
    int used = (g_ringHead - g_ringTail + kRing) % kRing;
    if (used + len >= kRing - 1) { g_ringDropped = g_ringDropped + 1; }
    else { for (int i = 0; i < len; i++) { g_ring[g_ringHead] = line[i]; g_ringHead = (g_ringHead + 1) % kRing; } }
    ring_unlock();
}

// writes everything queued so far (called by the writer thread, and synchronously before the app dies)
extern "C" void zuma_log_flush()
{
    static char tmp[32 * 1024];
    static std::atomic_flag busy = ATOMIC_FLAG_INIT;
    if (busy.test_and_set(std::memory_order_acquire)) return;
    for (;;) {
        ring_lock();
        int n = 0;
        while (g_ringTail != g_ringHead && n < (int)sizeof tmp) { tmp[n++] = g_ring[g_ringTail]; g_ringTail = (g_ringTail + 1) % kRing; }
        int dropped = g_ringDropped; g_ringDropped = 0;
        ring_unlock();
        if (dropped && n < (int)sizeof tmp - 64) n += std::snprintf(tmp + n, 64, "[log] %d lines dropped (buffer full)\n", dropped);
        if (n == 0) break;
        SceUID fd = sceIoOpen(DATA_DIR "/log.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0777);
        if (fd >= 0) { sceIoWrite(fd, tmp, n); sceIoClose(fd); }
    }
    busy.clear(std::memory_order_release);
}
static int log_thread_main(SceSize, void*)
{
    for (;;) { sceKernelDelayThread(250 * 1000); zuma_log_flush(); }
    return 0;
}
static void log_start_thread()
{
    SceUID th = sceKernelCreateThread("zuma_log", log_thread_main, 0xA0, 0x4000, 0, 0, nullptr);
    if (th >= 0) { g_logThreadUp = 1; sceKernelStartThread(th, 0, nullptr); }
}

static int log_write(void*, const char* buf, int n)
{
    // the thread that started a line keeps the buffer until that line's newline
    pthread_t me = pthread_self();
    if (!(g_logLen > 0 && pthread_equal(g_logOwner, me))) {
        while (g_logBusy.test_and_set(std::memory_order_acquire)) sched_yield();
        g_logOwner = me;
    }
    for (int i = 0; i < n; i++) {
        if (g_logLen < (int)sizeof(g_logLine)) g_logLine[g_logLen++] = buf[i];
        if (buf[i] == '\n' || g_logLen >= (int)sizeof(g_logLine)) {
            log_put_line(g_logLine, g_logLen);
            g_logLen = 0;
        }
    }
    if (g_logLen == 0) g_logBusy.clear(std::memory_order_release);   // line finished: let other threads in
    return n;
}
#else
extern "C" void zuma_log_flush() {}
#endif

// first failures of cs::Array/List indexing: index, size and the caller's address (translate with tools/symbolize_log.sh)
static void on_bounds(int i, int n, void* ra, const char* fn)
{
    static int logged = 0;
    if (logged++ < 40) std::fprintf(stderr, "[bounds] index %d size %d ra=0x%lx ref=0x%lx in %s\n", i, n, (unsigned long)(uintptr_t)ra, (unsigned long)(uintptr_t)&zuma_mem_report, fn ? fn : "?");
}

// One log line for the C code (intro_video.c): same stderr stream as everything else, one write per line.
extern "C" void game_log(const char* fmt, ...)
{
    char buf[512];
    va_list ap; va_start(ap, fmt);
    int n = std::vsnprintf(buf, sizeof buf - 1, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof buf - 2) n = (int)sizeof buf - 2;
    buf[n++] = '\n'; buf[n] = 0;
    std::fputs(buf, stderr);
}

// Settings read by intro_video.c (same names and defaults as the Insaniquarium loader).
extern "C" {
int g_intro_bgm = 0;
int g_intro_audio_buffer = 117;   // ms of audio queued ahead of the speaker, 100..700
int g_intro_volume = 100;         // percent
}
static int g_skip_intro = 0;
static int g_cpu_mhz = 444;

// Optional tuning file ux0:data/zuma/loader.cfg, lines like "skip_intro=1". Keys: skip_intro, intro_bgm, intro_audio_buffer, intro_volume, cpu_mhz.
static void read_cfg()
{
    FILE* f = std::fopen(DATA_DIR "/loader.cfg", "r");
    if (!f) return;
    char line[128];
    while (std::fgets(line, sizeof line, f)) {
        char key[40]; int v;
        if (std::sscanf(line, " %39[a-z_] = %d", key, &v) != 2) continue;
        if (!std::strcmp(key, "skip_intro")) g_skip_intro = v != 0;
        else if (!std::strcmp(key, "intro_bgm")) g_intro_bgm = v != 0;
        else if (!std::strcmp(key, "intro_audio_buffer") && v >= 100 && v <= 700) g_intro_audio_buffer = v;
        else if (!std::strcmp(key, "intro_volume") && v >= 0 && v <= 100) g_intro_volume = v;
        else if (!std::strcmp(key, "cpu_mhz") && v >= 111 && v <= 444) g_cpu_mhz = v;
        else continue;
        ZLOG("loader.cfg: %s=%d\n", key, v);
    }
    std::fclose(f);
}

void zuma_init_button_art();   // vita_buttonart.cpp
void zuma_init_user_name();   // vita_user.cpp

int main(int, char**)
{
#ifdef __vita__
    sceIoMkdir("ux0:data", 0777);
    sceIoMkdir(DATA_DIR, 0777);
    // Everything the shim and the runtime report goes to log.txt. Each write opens the file in append mode and closes it again:
    // the freopen'ed stream stopped reaching the file once the game had started (the lines only showed up in the crash dump's TTY section).
    sceIoRemove(DATA_DIR "/log_prev.txt");                           // keep the previous run's log: a crash dump is useless without the log of the run that crashed
    sceIoRename(DATA_DIR "/log.txt", DATA_DIR "/log_prev.txt");
    FILE* lf = funopen(nullptr, nullptr, log_write, nullptr, nullptr);
    if (lf) { std::setvbuf(lf, nullptr, _IONBF, 0); stderr = lf; }
#endif
    std::set_terminate(on_terminate);
    cs::detail::g_boundsHook = on_bounds;
    #ifdef ZUMA_RELEASE
    std::fprintf(stderr, "Zuma's Revenge! Vita %s\n", "v00.46.3");
#else
    std::fprintf(stderr, "Zuma's Revenge! Vita %s\n", "v00.46.3 DEBUG build");
#endif
    std::fflush(stderr);

    read_cfg();
#ifdef __vita__
    // same clocks as the Insaniquarium loader
    scePowerSetArmClockFrequency(g_cpu_mhz);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);

    // PopCap logo, then SOE logo (SceAvPlayer, no GXM/vitaGL), exactly as in the Insaniquarium loader. Only after the second one
    // has finished does the Zuma start-up below run. A missing or unplayable video is logged and skipped.
    if (g_skip_intro) ZLOG("intro videos skipped (loader.cfg skip_intro=1)\n");
    else {
        int ir = intro_video_play();
        ZLOG("intro videos finished, result %d\n", ir);
    }
    std::fflush(stderr);
#endif
#ifdef __vita__
    log_start_thread();      // from here on log lines are buffered and written by a background thread
#endif
    zuma_start_watchdog();   // after the intro, so its "no frame progress" lines do not fill the log while the videos play

    xna_platform_init(DATA_DIR);
    ZLOG("platform ready\n");
    cs_run_static_ctors();
    ZLOG("static constructors done\n");
    zuma_init_button_art();  // Controls-screen icon sheet -> GamePad::ButtonArt
    zuma_init_user_name();   // PSN online ID / system name -> GamePad::UserName (player profile name)

    try {
        GameMain* game = new GameMain();
        ZLOG("GameMain created\n");
        game->Run();
    } catch (cs::Exception& e) {
        std::fprintf(stderr, "uncaught exception: %s\n", e.Message_.IsNull() ? "(none)" : e.Message_.c_str());
    }
    ZLOG("exit\n");
#ifdef __vita__
    zuma_log_flush();
    sceKernelExitProcess(0);
#endif
    return 0;
}
