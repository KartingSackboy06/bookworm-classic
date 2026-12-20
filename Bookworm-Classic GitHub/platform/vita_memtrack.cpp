// Allocation tracking for the Vita build.
//  * every 'new' returns zero-filled memory (C# semantics; same idea as zero_memory=1 in the Insaniquarium loader)
//  * every 'new' is counted per call site, and zuma_mem_report() prints the heap use and the top sites to log.txt.
//    The classes the translator emits are never freed, so this shows what grows frame after frame.
// Release builds (ZUMA_RELEASE, the default of vita/build.sh) switch the counting off AND drop the 8-byte block header: zero-fill stays, nothing else is
// added to the allocations. That saves 8 bytes per live object (millions of small objects) and the lock + hashing on every new. The out-of-memory
// message is always logged. ZUMA_DEBUG=ON sh vita/build.sh brings the profiler back.
#ifdef ZUMA_RELEASE
#ifndef ZUMA_NO_MEMTRACK
#define ZUMA_NO_MEMTRACK
#endif
#endif
#include <new>
#include "zuma_log.h"
#include <cstdlib>
#include <cstdio>
#include <cstdint>
#include <cstring>
#ifdef __vita__
#include <malloc.h>
#endif
struct mallinfo_stub { int uordblks = 0, arena = 0; };   // result holder (real mallinfo is used only on the Vita, outside gameplay)
#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/io/fcntl.h>
#include <pthread.h>
#else
#include <chrono>
#endif
#include "zuma_memtrack.h"

size_t bookworm_image_cache_release();   // bookworm_native.cpp

namespace {
struct Site { uintptr_t addr; uint32_t count; uint64_t bytes; };
struct LiveSite { uintptr_t addr; int32_t count; int64_t bytes; };   // still allocated (allocations minus frees) per call site, never reset
const int kSites = 8192;
Site g_sites[kSites];
LiveSite g_live[kSites];
#ifdef ZUMA_NO_MEMTRACK
const size_t kHdr = 0;   // release: no header, new == calloc
#else
const size_t kHdr = 8;   // every block starts with {site index + 1 (0 = untracked), size}, so free() can take it off the live count
#endif
volatile int g_lock = 0;
int64_t g_liveBytes = 0;   // user bytes currently allocated through operator new (cheap stand-in for mallinfo, which walks the whole heap)
uint64_t g_allocs = 0, g_allocBytes = 0, g_frees = 0, g_totalAllocs = 0, g_totalBytes = 0;
bool g_inReport = false;

inline void lock() { while (__atomic_test_and_set(&g_lock, __ATOMIC_ACQUIRE)) {} }
inline void unlock() { __atomic_clear(&g_lock, __ATOMIC_RELEASE); }

// returns the live-table index + 1 of this call site (0 if the table is full or tracking is off)
inline uint32_t track(uintptr_t ra, size_t n)
{
    uint32_t idx = 0;
#ifndef ZUMA_NO_MEMTRACK
    ra &= ~(uintptr_t)1;
    lock();
    g_liveBytes += (int64_t)n;
    g_allocs++; g_allocBytes += n; g_totalAllocs++; g_totalBytes += n;
    uint32_t h = (uint32_t)((ra >> 1) * 2654435761u) % kSites;
    for (int k = 0; k < 64; k++) {
        Site& s = g_sites[(h + k) % kSites];
        if (s.addr == ra || s.addr == 0) { s.addr = ra; s.count++; s.bytes += n; break; }
    }
    for (int k = 0; k < 64; k++) {
        uint32_t i = (h + k) % kSites;
        LiveSite& s = g_live[i];
        if (s.addr == ra || s.addr == 0) { s.addr = ra; s.count++; s.bytes += (int64_t)n; idx = i + 1; break; }
    }
    unlock();
#endif
    return idx;
}

void* alloc_zero(size_t n, uintptr_t ra)
{
    uint8_t* p = (uint8_t*)std::calloc(1, (n ? n : 1) + kHdr);
    if (!p && bookworm_image_cache_release()) p = (uint8_t*)std::calloc(1, (n ? n : 1) + kHdr);
    if (!p) {
        std::fprintf(stderr, "[mem] OUT OF MEMORY allocating %lu bytes (last image loaded: %s)\n", (unsigned long)n, bookworm_last_load());
        zuma_mem_report("OOM");
        return nullptr;
    }
    if (kHdr == 0) return p;
    uint32_t idx = track(ra, n);
    ((uint32_t*)p)[0] = idx;
    ((uint32_t*)p)[1] = (uint32_t)n;
    return p + kHdr;
}
}  // namespace

static volatile int g_wdFrame = 0;
static const char* volatile g_wdPhase = "boot";
void zuma_set_phase(const char* p) { g_wdPhase = p; }
void zuma_set_frame(int f) { g_wdFrame = f; }

unsigned long long zuma_us()
{
#ifdef __vita__
    return (unsigned long long)sceKernelGetProcessTimeWide();
#else
    return (unsigned long long)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

#ifdef __vita__
static void* watchdog_main(void*)
{
    int lastFrame = -1; uint64_t lastAllocs = 0;
    for (;;) {
        sceKernelDelayThread(5 * 1000 * 1000);
        int f = g_wdFrame; uint64_t a = g_totalAllocs;
        std::fprintf(stderr, "[watch] t=%ums phase=%s frame=%d heap=%luKB allocs+%lu%s\n", zuma_ms(), g_wdPhase, f,
                     (unsigned long)(g_liveBytes / 1024), (unsigned long)(a - lastAllocs), (f == lastFrame) ? "  NO FRAME PROGRESS in 5 s" : "");
        lastFrame = f; lastAllocs = a;
    }
    return nullptr;
}
#endif
void zuma_start_watchdog()
{
#if defined(__vita__) && !defined(ZUMA_RELEASE)
    pthread_t t; pthread_attr_t at;
    pthread_attr_init(&at); pthread_attr_setstacksize(&at, 64 * 1024);
    if (pthread_create(&t, &at, watchdog_main, nullptr) == 0) pthread_detach(t);
    else std::fprintf(stderr, "[watch] could not start the watchdog thread\n");
#endif
}

unsigned zuma_ms()
{
#ifdef __vita__
    return (unsigned)(sceKernelGetProcessTimeWide() / 1000);
#else
    return 0;
#endif
}

extern "C" void zuma_mem_report(const char* tag)
{
    if (g_inReport) return;
    g_inReport = true;
#ifdef ZUMA_NO_MEMTRACK
    // release build: no allocation sites are tracked; only the always-wanted out-of-memory / terminate lines report the allocator's totals
    if (!std::strcmp(tag, "OOM") || !std::strcmp(tag, "terminate")) {
#ifdef __vita__
        struct mallinfo m = mallinfo();
        std::fprintf(stderr, "[mem] %s t=%ums heap in use=%lu KB (arena %lu KB)\n", tag, zuma_ms(), (unsigned long)(m.uordblks / 1024), (unsigned long)(m.arena / 1024));
#else
        std::fprintf(stderr, "[mem] %s\n", tag);
#endif
    }
    g_inReport = false;
    return;
#endif
    // mallinfo() walks every block of the heap with the malloc lock held (tens of ms with ~1M small blocks), so the 300-frame report uses the
    // tracked live-byte count instead; the load-time reports (not during gameplay) still ask the allocator.
    mallinfo_stub mi;
#ifdef __vita__
    if (std::strcmp(tag, "frame") != 0) { struct mallinfo m2 = mallinfo(); mi.uordblks = m2.uordblks; mi.arena = m2.arena; }
    else { mi.uordblks = (int)g_liveBytes; mi.arena = 0; }
#endif
    lock();
    uint64_t allocs = g_allocs, bytes = g_allocBytes, frees = g_frees;
    // top 20 sites of this interval by bytes
    const int kTop = 20; int top[kTop]; int nt = 0;
    for (int i = 0; i < kSites; i++) {
        if (!g_sites[i].addr) continue;
        int pos = nt;
        while (pos > 0 && g_sites[top[pos - 1]].bytes < g_sites[i].bytes) pos--;
        if (pos < kTop) {
            if (nt < kTop) nt++;
            for (int k = nt - 1; k > pos; k--) top[k] = top[k - 1];
            top[pos] = i;
        }
    }
    Site out[kTop];
    for (int i = 0; i < nt; i++) out[i] = g_sites[top[i]];
    // top 20 call sites by memory that is STILL allocated (allocations minus frees, over the whole run): these are the leaks
    // OOM / terminate dump a much longer live table (the long tail of small per-level leaks does not show in the top 20)
    const bool deep = !std::strcmp(tag, "OOM") || !std::strcmp(tag, "terminate");
    const int kTopLive = 200; const int kLiveLimit = deep ? kTopLive : kTop; const int64_t kLiveMin = deep ? 1024 : 16 * 1024;
    LiveSite lv[kTopLive]; int nl = 0;
    for (int i = 0; i < kSites; i++) {
        if (!g_live[i].addr || g_live[i].bytes < kLiveMin) continue;
        int pos = nl;
        while (pos > 0 && lv[pos - 1].bytes < g_live[i].bytes) pos--;
        if (pos < kLiveLimit) {
            if (nl < kLiveLimit) nl++;
            for (int k = nl - 1; k > pos; k--) lv[k] = lv[k - 1];
            lv[pos] = g_live[i];
        }
    }
    std::memset(g_sites, 0, sizeof g_sites);
    g_allocs = g_allocBytes = g_frees = 0;
    unlock();
    std::fprintf(stderr, "[mem] %s t=%ums heap used=%lu KB (arena %lu KB) | since last: %lu allocs %lu KB, %lu frees | total %lu allocs %lu MB\n",
                 tag, zuma_ms(), (unsigned long)(mi.uordblks / 1024), (unsigned long)(mi.arena / 1024),
                 (unsigned long)allocs, (unsigned long)(bytes / 1024), (unsigned long)frees,
                 (unsigned long)g_totalAllocs, (unsigned long)(g_totalBytes / (1024 * 1024)));
    {
        static unsigned lastMs = 0; static long lastUsed = 0;
        unsigned now = zuma_ms(); long used = (long)(mi.uordblks / 1024);
        if (lastMs && now > lastMs) std::fprintf(stderr, "[mem] heap %+ld KB in %u ms = %+ld KB/s\n", used - lastUsed, now - lastMs, (long)((used - lastUsed) * 1000L / (long)(now - lastMs)));
        lastMs = now; lastUsed = used;
    }
    std::fprintf(stderr, "[mem] ref=0x%lx\n", (unsigned long)(uintptr_t)&zuma_mem_report);
    for (int i = 0; i < nt; i++)
        std::fprintf(stderr, "[alloc] 0x%lx n=%lu kb=%lu\n", (unsigned long)out[i].addr, (unsigned long)out[i].count, (unsigned long)(out[i].bytes / 1024));
    for (int i = 0; i < nl; i++)
        std::fprintf(stderr, "[live] 0x%lx n=%ld kb=%ld\n", (unsigned long)lv[i].addr, (long)lv[i].count, (long)(lv[i].bytes / 1024));
    std::fflush(stderr);
    g_inReport = false;
}

void* operator new(std::size_t n) { void* p = alloc_zero(n, (uintptr_t)__builtin_return_address(0)); if (!p) throw std::bad_alloc(); return p; }
void* operator new[](std::size_t n) { void* p = alloc_zero(n, (uintptr_t)__builtin_return_address(0)); if (!p) throw std::bad_alloc(); return p; }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept { return alloc_zero(n, (uintptr_t)__builtin_return_address(0)); }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { return alloc_zero(n, (uintptr_t)__builtin_return_address(0)); }
static inline void release(void* user)
{
    if (!user) return;
    if (kHdr == 0) { std::free(user); return; }
    uint8_t* p = (uint8_t*)user - kHdr;
    uint32_t idx = ((uint32_t*)p)[0], n = ((uint32_t*)p)[1];
    lock();
    g_frees++; g_liveBytes -= (int64_t)n;
    if (idx && idx <= (uint32_t)kSites) { g_live[idx - 1].count--; g_live[idx - 1].bytes -= (int64_t)n; }
    unlock();
    std::free(p);
}
void operator delete(void* p) noexcept { release(p); }
void operator delete[](void* p) noexcept { release(p); }
void operator delete(void* p, std::size_t) noexcept { release(p); }
void operator delete[](void* p, std::size_t) noexcept { release(p); }

// ---- whole-file reads. On the Vita this uses sceIoRead directly in 1 MB chunks (fread through newlib read slowly: ~3 MB/s measured in v2.32).
bool zuma_read_file(const char* path, std::vector<uint8_t>& out)
{
    unsigned t0 = zuma_ms();
#ifdef __vita__
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) return false;
    SceOff n = sceIoLseek(fd, 0, SCE_SEEK_END);
    sceIoLseek(fd, 0, SCE_SEEK_SET);
    if (n <= 0) { sceIoClose(fd); return false; }
    out.resize((size_t)n);
    size_t got = 0;
    const size_t kChunk = 1024 * 1024;
    while (got < (size_t)n) {
        size_t want = (size_t)n - got; if (want > kChunk) want = kChunk;
        int r = sceIoRead(fd, out.data() + got, (SceSize)want);
        if (r <= 0) break;
        got += (size_t)r;
    }
    sceIoClose(fd);
    if (got != (size_t)n) { out.clear(); return false; }
#else
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n <= 0) { std::fclose(f); return false; }
    out.resize((size_t)n);
    size_t got = std::fread(out.data(), 1, (size_t)n, f);
    std::fclose(f);
    if (got != (size_t)n) { out.clear(); return false; }
#endif
    unsigned dt = zuma_ms() - t0;
    if (out.size() >= 1024 * 1024) ZLOG("[io] read %lu KB in %u ms (%.1f MB/s) %s\n", (unsigned long)(out.size() / 1024), dt, dt ? (double)out.size() / 1048576.0 / (dt / 1000.0) : 0.0, path);
    return true;
}
