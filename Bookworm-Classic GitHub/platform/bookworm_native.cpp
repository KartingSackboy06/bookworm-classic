// bookworm_native.cpp - the native half of NativeHost (shims_cs/Sexy/VitaHost.cs): image decoding and the music player.
// The C# bodies are replaced by calls to these functions (BodyOverrides "NativeHost.*" in Cs2Cpp/Program.cs).
//
//  * bookworm_decode_image: PNG / JPG / GIF -> uint[] of RGBA bytes (R in the lowest byte, straight alpha, like Android's BitmapFactory with
//    InPremultiplied=false: ImageFileLoader premultiplies itself). Uses stb_image (vita/third_party/stb_image.h, fetched by vita/build.sh).
//  * bookworm_music_*: see bookworm_music.cpp.
#include "xna_shim.h"
#include "zuma_log.h"
#include "zuma_memtrack.h"
#include <cstdio>
#ifdef __vita__
#include <malloc.h>
#endif
#include <cstring>
#include <cstdlib>
#include <string>
#include <chrono>
#include <mutex>

size_t bookworm_image_cache_release();

#if __has_include("stb_image.h")
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#include "stb_image.h"
#define BOOKWORM_HAVE_STB_IMAGE 1
#endif

static std::string g_lastLoad;
// loader.cfg hover_volume: the main menu's hover sound in percent of how the file plays at the game's current effects volume (250 = 2.5 times)
int g_hover_volume = 350;
float bookworm_hover_volume() { return (float)g_hover_volume / 100.0f; }

void bookworm_note_load(const cs::String& path) { g_lastLoad = path.IsNull() ? std::string() : path.str(); }
const char* bookworm_last_load() { return g_lastLoad.c_str(); }

// Diagnostic: decoded pixel buffers that have not been freed yet, by source path (leak hunting; the game has no GC).
#include <mutex>
#include <unordered_map>
#include <map>
static std::mutex g_pixMx;
static std::unordered_map<const void*, std::pair<std::string, int>> g_livePix;
void bookworm_untrack_pixels(const void* p) { std::lock_guard<std::mutex> l(g_pixMx); g_livePix.erase(p); }
void bookworm_dump_live_pixels()
{
    std::lock_guard<std::mutex> l(g_pixMx);
    long long tot = 0; for (auto& kv : g_livePix) tot += kv.second.second;
    std::fprintf(stderr, "[pix-live] %d decoded buffers not freed, %d MB\n", (int)g_livePix.size(), (int)(tot / 1048576));
    std::multimap<int, std::string> top;
    for (auto& kv : g_livePix) top.insert({kv.second.second, kv.second.first});
    int k = 0;
    for (auto it = top.rbegin(); it != top.rend() && k < 25; ++it, ++k) std::fprintf(stderr, "[pix-live]   %d KB  %s\n", it->first / 1024, it->second.c_str());
    std::fflush(stderr);
}
// ---- decoded-image cache. The menus unload their art when you leave them and load it again when you come back; for the big sheets the PNG decode
// is part of that wait, so the decoder's output is kept (least recently used goes first). Only the decode is saved: the file is still read, and the
// pixel processing and GPU upload still run. loader.cfg image_cache_mb sets the size (0 = off).
// Off by default since r42: in the r40 log the levelthumbs_bonus sheet failed to upload (GL error 0x501) with a 64 MB cache, and the
// add-on level pages drew wrong from then on. Graphics memory is nearly full on that screen, so the cache's RAM is the likely cause.
int g_image_cache_mb = 0;
namespace {
const long long kCacheMinPixels = 1000000;                 // smaller images decode quickly
const int kCacheSlots = 24;
const int kCacheHeapLimit = 128 * 1024 * 1024;             // of the 176 MB heap: never cache past this
struct CacheEntry { uint64_t key; int len, w, h; unsigned char* px; unsigned long used; };
CacheEntry g_cache[kCacheSlots];                           // fixed array: nothing is allocated while the lock is held
size_t g_cacheBytes = 0;
unsigned long g_cacheClock = 0;
std::mutex g_cacheMx;

uint64_t cache_key(const unsigned char* p, int n)           // FNV-1a over the whole file, 4 bytes at a time
{
    uint64_t k = 1469598103934665603ull;
    int i = 0;
    for (; i + 4 <= n; i += 4) { uint32_t v; std::memcpy(&v, p + i, 4); k = (k ^ v) * 1099511628211ull; }
    for (; i < n; i++) k = (k ^ p[i]) * 1099511628211ull;
    return k;
}
size_t cache_free_slot(int i)                              // lock held
{
    size_t b = (size_t)g_cache[i].w * g_cache[i].h * 4;
    std::free(g_cache[i].px);
    g_cache[i] = CacheEntry{};
    g_cacheBytes -= b;
    return b;
}
size_t cache_drop_oldest()                                 // lock held
{
    int best = -1;
    for (int i = 0; i < kCacheSlots; i++) if (g_cache[i].px && (best < 0 || g_cache[i].used < g_cache[best].used)) best = i;
    return best < 0 ? 0 : cache_free_slot(best);
}
int heap_in_use()
{
#ifdef __vita__
    return (int)mallinfo().uordblks;
#else
    return 0;
#endif
}
bool cache_size_of(uint64_t key, int len, int& w, int& h)
{
    std::lock_guard<std::mutex> l(g_cacheMx);
    for (auto& e : g_cache) if (e.px && e.key == key && e.len == len) { w = e.w; h = e.h; return true; }
    return false;
}
bool cache_copy(uint64_t key, int len, int w, int h, void* dst)
{
    std::lock_guard<std::mutex> l(g_cacheMx);
    for (auto& e : g_cache) if (e.px && e.key == key && e.len == len && e.w == w && e.h == h) {
        std::memcpy(dst, e.px, (size_t)w * h * 4);
        e.used = ++g_cacheClock;
        return true;
    }
    return false;
}
void cache_keep(uint64_t key, int len, int w, int h, unsigned char* px)   // takes ownership of px (a malloc block)
{
    size_t bytes = (size_t)w * h * 4, cap = (size_t)(g_image_cache_mb > 0 ? g_image_cache_mb : 0) * 1024 * 1024;
    std::lock_guard<std::mutex> l(g_cacheMx);
    for (auto& e : g_cache) if (e.px && e.key == key && e.len == len) { std::free(px); return; }
    if (bytes > cap) { std::free(px); return; }
    while (g_cacheBytes + bytes > cap && cache_drop_oldest()) {}
    while (heap_in_use() > kCacheHeapLimit && cache_drop_oldest()) {}
    if (heap_in_use() > kCacheHeapLimit) { std::free(px); return; }
    int slot = -1;
    for (int i = 0; i < kCacheSlots; i++) if (!g_cache[i].px) { slot = i; break; }
    if (slot < 0) { cache_drop_oldest(); for (int i = 0; i < kCacheSlots; i++) if (!g_cache[i].px) { slot = i; break; } }
    if (slot < 0) { std::free(px); return; }
    g_cache[slot] = CacheEntry{ key, len, w, h, px, ++g_cacheClock };
    g_cacheBytes += bytes;
}
unsigned long long now_us()
{
    return (unsigned long long)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
unsigned ms_since(unsigned long long t0) { return (unsigned)((now_us() - t0) / 1000); }
}  // namespace

// memory ran short somewhere: give the whole cache back. Returns the bytes released (0 if it was empty or is in use right now).
size_t bookworm_image_cache_release()
{
    if (!g_cacheMx.try_lock()) return 0;
    size_t total = 0, b;
    while ((b = cache_drop_oldest()) != 0) total += b;
    g_cacheMx.unlock();
    if (total) { ZLOG("[cache] released %d MB (memory was short)\n", (int)(total / 1048576)); std::fflush(stderr); }
    return total;
}

cs::Array<uint32_t>* bookworm_decode_image(cs::Array<uint8_t>* data, int& w, int& h)
{
    w = 0; h = 0;
#ifdef BOOKWORM_HAVE_STB_IMAGE
    if (!data || data->Length() <= 0) return nullptr;
    int comp = 0;
    const unsigned char* file = (const unsigned char*)data->begin();
    const int fileLen = data->Length();
    uint64_t key = 0;
    cs::Array<uint32_t>* out = nullptr;
    unsigned char* px = nullptr;
    unsigned long long t0 = now_us();
    int iw = 0, ih = 0;
    if (g_image_cache_mb > 0 && stbi_info_from_memory(file, fileLen, &iw, &ih, &comp) && (long long)iw * ih >= kCacheMinPixels) {
        key = cache_key(file, fileLen);
        int cw = 0, ch = 0;
        if (cache_size_of(key, fileLen, cw, ch)) {
            out = new cs::Array<uint32_t>(cw * ch);
            if (cache_copy(key, fileLen, cw, ch, out->begin())) { w = cw; h = ch; }
            else { delete out; out = nullptr; }   // dropped in between: decode after all
        }
    }
    const bool hit = out != nullptr;
    if (!hit) {
        px = stbi_load_from_memory(file, fileLen, &w, &h, &comp, 4);
        if (!px && bookworm_image_cache_release()) px = stbi_load_from_memory(file, fileLen, &w, &h, &comp, 4);
    }
    const unsigned decodeMs = ms_since(t0);
    {   // always-on progress line (release builds log nothing else): count, size, heap in use, GPU texture bytes
        static int n = 0;
        if ((++n % 25) == 0 || n <= 3) {
#ifdef __vita__
            int heapKB = mallinfo().uordblks / 1024;
#else
            int heapKB = 0;
#endif
            ZLOG("[load] image #%d %dx%d, heap in use %d KB, GPU textures %d MB, file %d KB\n", n, w, h, heapKB, (int)(gfx_tex_bytes() / 1048576ull), (int)(data->Length() / 1024));
            std::fflush(stderr);
#ifndef ZUMA_RELEASE
            if ((n % 100) == 0) { zuma_mem_report("load"); bookworm_dump_live_pixels(); }   // debug build: top allocation sites + still-live (leaking) sites
#endif
        }
    }
    if ((long long)w * h >= 1000000) { ZLOG("[load] big image %dx%d (%d MB as RGBA): %s\n", w, h, (int)((long long)w * h * 4 / 1048576), g_lastLoad.c_str()); std::fflush(stderr); }
    if ((long long)w * h >= kCacheMinPixels) { ZLOG("[time] %s %u ms\n", hit ? "decode skipped, cached copy" : "decode", decodeMs); std::fflush(stderr); }
    delete data;   // the file bytes are a fresh array per call and there is no GC: free them now
    if (hit) {
        std::lock_guard<std::mutex> l(g_pixMx); g_livePix[out] = { g_lastLoad, w * h * 4 };
        return out;
    }
    if (!px) {
        static int logged = 0;
        if (logged++ < 20) { fprintf(stderr, "[image] decode failed: %s\n", stbi_failure_reason()); fflush(stderr); }
        w = h = 0;
        return nullptr;   // ImageFileLoader falls back to Texture2D.FromStream (which throws there)
    }
    out = new cs::Array<uint32_t>(w * h);
    { std::lock_guard<std::mutex> l(g_pixMx); g_livePix[out] = { g_lastLoad, w * h * 4 }; }
    std::memcpy(out->begin(), px, (size_t)w * (size_t)h * 4);
    if (key && (long long)w * h >= kCacheMinPixels) cache_keep(key, fileLen, w, h, px);   // stbi allocates with malloc
    else stbi_image_free(px);
    return out;
#else
    static bool warned = false;
    if (!warned) { warned = true; ZLOG("[image] no stb_image.h (vita/third_party): no images will load\n"); fflush(stderr); }
    return nullptr;
#endif
}

// music lives in bookworm_music.cpp (stb_vorbis)

// ---- on-screen keyboard (Vita IME dialog) for EditManager.TextPromptHandler ----
//  bookworm_prompt_start(text) opens the dialog; bookworm_prompt_poll() -> 0 still open, 1 OK (bookworm_prompt_text() has the text), 2 cancelled.
//  While it is open the renderer calls vglSwapBuffers(GL_TRUE) (sceCommonDialogUpdate) and vita_input.cpp mutes touch + buttons.
#ifdef __vita__
#include <psp2/ime_dialog.h>
#include <psp2/common_dialog.h>
#include <string>
namespace {
const int kImeMax = 40;
bool g_imeRunning = false;
int g_imeResult = 0;
std::string g_imeText;
SceWChar16 g_imeTitle[16], g_imeInit[SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1], g_imeBuf[SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1];

void ToU16(const std::string& in, SceWChar16* out, int maxChars)
{
    int n = 0;
    for (size_t i = 0; i < in.size() && n < maxChars; ) {
        unsigned char c = (unsigned char)in[i];
        unsigned cp = c; int len = 1;
        if (c >= 0xF0) { cp = c & 7; len = 4; } else if (c >= 0xE0) { cp = c & 15; len = 3; } else if (c >= 0xC0) { cp = c & 31; len = 2; }
        for (int k = 1; k < len && i + k < in.size(); k++) cp = (cp << 6) | ((unsigned char)in[i + k] & 63);
        i += (size_t)len;
        if (cp < 0x10000) out[n++] = (SceWChar16)cp;       // characters beyond the BMP are dropped
    }
    out[n] = 0;
}

std::string FromU16(const SceWChar16* in)
{
    std::string r;
    for (int i = 0; in[i] && i < SCE_IME_DIALOG_MAX_TEXT_LENGTH; i++) {
        unsigned cp = in[i];
        if (cp < 0x80) r += (char)cp;
        else if (cp < 0x800) { r += (char)(0xC0 | (cp >> 6)); r += (char)(0x80 | (cp & 63)); }
        else { r += (char)(0xE0 | (cp >> 12)); r += (char)(0x80 | ((cp >> 6) & 63)); r += (char)(0x80 | (cp & 63)); }
    }
    return r;
}
}  // namespace

bool bookworm_ime_active() { return g_imeRunning; }

bool bookworm_prompt_start(const cs::String& initial)
{
    if (g_imeRunning) return false;
    ToU16("Bookworm", g_imeTitle, 15);
    ToU16(initial.IsNull() ? std::string() : initial.str(), g_imeInit, kImeMax);
    std::memset(g_imeBuf, 0, sizeof g_imeBuf);
    SceImeDialogParam p;
    sceImeDialogParamInit(&p);
    p.supportedLanguages = 0x0001FFFF;
    p.languagesForced = SCE_FALSE;
    p.type = SCE_IME_TYPE_DEFAULT;
    p.option = 0;
    p.textBoxMode = SCE_IME_DIALOG_TEXTBOX_MODE_DEFAULT;
    p.maxTextLength = kImeMax;
    p.title = g_imeTitle;
    p.initialText = g_imeInit;
    p.inputTextBuffer = g_imeBuf;
    int r = sceImeDialogInit(&p);
    if (r < 0) { std::fprintf(stderr, "[ime] sceImeDialogInit failed 0x%08x\n", (unsigned)r); std::fflush(stderr); return false; }
    g_imeRunning = true; g_imeResult = 0;
    return true;
}

int bookworm_prompt_poll()
{
    if (!g_imeRunning) return g_imeResult;
    if (sceImeDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_FINISHED) {
        SceImeDialogResult res;
        std::memset(&res, 0, sizeof res);
        sceImeDialogGetResult(&res);
        if (res.button == SCE_IME_DIALOG_BUTTON_ENTER) { g_imeText = FromU16(g_imeBuf); g_imeResult = 1; }
        else g_imeResult = 2;
        sceImeDialogTerm();
        g_imeRunning = false;
    }
    return g_imeRunning ? 0 : g_imeResult;
}

cs::String bookworm_prompt_text() { return cs::String(g_imeText); }
#else
bool bookworm_ime_active() { return false; }
bool bookworm_prompt_start(const cs::String&) { return false; }
int bookworm_prompt_poll() { return 2; }
cs::String bookworm_prompt_text() { return cs::String(std::string()); }
#endif

// ------------------------------------------------------------------------------------------------------------------ image resize (native)
// Same Catmull-Rom filter, weights and rounding as the C# ImageLib.Resize, but in plain C++: the translated C# version took ~12 s for the 2925x1575 Nights
// loading sheet on the Vita (bounds-checked cs::Array accesses in a ~200 M multiply-add loop). Rows are filtered horizontally into a small ring of float
// rows (no whole-image float buffers), then vertically straight into the output.
#include <cmath>
#include <vector>
namespace {
double catmull_rom(double x)
{
    x = std::fabs(x);
    if (x < 1.0) return (1.5 * x - 2.5) * x * x + 1.0;
    if (x < 2.0) return ((-0.5 * x + 2.5) * x - 4.0) * x + 2.0;
    return 0.0;
}
struct Weights { std::vector<int> start, off; std::vector<float> w; std::vector<int> len; };
void compute_weights(int srcLen, int dstLen, Weights& o)
{
    double scale = (double)dstLen / (double)srcLen;
    double s2 = scale < 1.0 ? scale : 1.0;
    double support = 2.0 / s2;
    o.start.resize(dstLen); o.off.resize(dstLen); o.len.resize(dstLen);
    for (int i = 0; i < dstLen; i++) {
        double centre = ((double)i + 0.5) / scale - 0.5;
        int a = (int)std::floor(centre - support) + 1;
        int b = (int)std::floor(centre + support);
        int n = b - a + 1;
        size_t base = o.w.size();
        double sum = 0.0;
        std::vector<float> tmp((size_t)n);
        for (int j = a; j <= b; j++) { double v = catmull_rom(((double)j - centre) * s2); tmp[(size_t)(j - a)] = (float)v; sum += v; }
        for (int k = 0; k < n; k++) o.w.push_back((float)((double)tmp[(size_t)k] / sum));
        o.start[i] = a; o.off[i] = (int)base; o.len[i] = n;
    }
}
inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
}

void bookworm_resize_bits(const uint32_t* src, int sw, int sh, uint32_t* dst, int dw, int dh)
{
    if (!src || !dst || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
    Weights wx, wy;
    compute_weights(sw, dw, wx);
    compute_weights(sh, dh, wy);
    int ring = 2;
    for (int y = 0; y < dh; y++) if (wy.len[y] + 1 > ring) ring = wy.len[y] + 1;
    std::vector<const float*> rp((size_t)ring);
    std::vector<float> rows((size_t)ring * dw * 4);
    std::vector<int> rowSrc((size_t)ring, -1);
    for (int n = 0; n < dh; n++) {
        const float* wv = &wy.w[(size_t)wy.off[n]];
        int taps = wy.len[n];
        for (int t = 0; t < taps; t++) {
            int sy = clampi(wy.start[n] + t, 0, sh - 1);
            int slot = sy % ring;
            if (rowSrc[(size_t)slot] == sy) continue;
            rowSrc[(size_t)slot] = sy;
            float* d = &rows[(size_t)slot * dw * 4];
            const uint32_t* srow = src + (size_t)sy * sw;
            for (int k = 0; k < dw; k++) {
                const float* wk = &wx.w[(size_t)wx.off[k]];
                int a = wx.start[k], len = wx.len[k];
                float fr = 0, fg = 0, fb = 0, fa = 0;
                if (a >= 0 && a + len <= sw) {
                    for (int l = 0; l < len; l++) { uint32_t px = srow[a + l]; float w = wk[l]; fr += (float)(px & 0xFF) * w; fg += (float)((px >> 8) & 0xFF) * w; fb += (float)((px >> 16) & 0xFF) * w; fa += (float)(px >> 24) * w; }
                } else {
                    for (int l = 0; l < len; l++) { uint32_t px = srow[clampi(a + l, 0, sw - 1)]; float w = wk[l]; fr += (float)(px & 0xFF) * w; fg += (float)((px >> 8) & 0xFF) * w; fb += (float)((px >> 16) & 0xFF) * w; fa += (float)(px >> 24) * w; }
                }
                d[k * 4] = fr; d[k * 4 + 1] = fg; d[k * 4 + 2] = fb; d[k * 4 + 3] = fa;
            }
        }
        uint32_t* orow = dst + (size_t)n * dw;
        for (int t = 0; t < taps; t++) rp[(size_t)t] = &rows[(size_t)(clampi(wy.start[n] + t, 0, sh - 1) % ring) * dw * 4];
        for (int x = 0; x < dw; x++) {
            float ar = 0, ag = 0, ab = 0, aa = 0;
            for (int t = 0; t < taps; t++) { const float* s = rp[(size_t)t] + x * 4; float w = wv[t]; ar += s[0] * w; ag += s[1] * w; ab += s[2] * w; aa += s[3] * w; }
            int ia = clampi((int)(aa + 0.5f), 0, 255);
            int ir = clampi((int)(ar + 0.5f), 0, ia), ig = clampi((int)(ag + 0.5f), 0, ia), ib = clampi((int)(ab + 0.5f), 0, ia);
            orow[x] = ((uint32_t)ia << 24) | ((uint32_t)ib << 16) | ((uint32_t)ig << 8) | (uint32_t)ir;
        }
    }
}


// ------------------------------------------------------------------------------------------------------------------ loader thread
// Thread.Start() on an IsBackground thread (the resource loader) runs here as a real Vita thread; see xna_shim / vita_gfx.cpp for how its texture
// calls are deferred to the main thread. loader.cfg "threaded_load=0" (bookworm_main.cpp) switches back to the old time-sliced loader.
extern int g_threaded_load;
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#include <functional>
namespace {
int loader_entry(SceSize, void* argp)
{
    std::function<void()>* job = *(std::function<void()>**)argp;
    try { (*job)(); }
    catch (cs::Exception& e) { std::fprintf(stderr, "[loader] exception on the loader thread: %s\n", e.Message_.IsNull() ? "(none)" : e.Message_.c_str()); std::fflush(stderr); }
    catch (std::exception& e) { std::fprintf(stderr, "[loader] exception on the loader thread: %s\n", e.what()); std::fflush(stderr); }
    catch (...) { std::fprintf(stderr, "[loader] unknown exception on the loader thread\n"); std::fflush(stderr); }
    delete job;
    return sceKernelExitDeleteThread(0);
}
bool spawn_loader(std::function<void()>* job)
{
    SceUID t = sceKernelCreateThread("bookworm_loader", loader_entry, 0xA8, 1024 * 1024, 0, 0, NULL);
    if (t < 0) { std::fprintf(stderr, "[loader] could not create the loader thread (0x%08x), loading in time slices instead\n", (unsigned)t); std::fflush(stderr); return false; }
    ZLOG("[loader] loader thread started\n");
    sceKernelStartThread(t, sizeof(job), &job);
    return true;
}
}
// hook install must happen after read_cfg(): called from bookworm_main.cpp
void bookworm_install_loader_hook() { if (g_threaded_load) cs::Thread::SpawnHook() = spawn_loader; }
#else
void bookworm_install_loader_hook() {}
#endif
bool bookworm_threaded_loading() { return g_threaded_load != 0 && cs::Thread::SpawnHook() != nullptr; }
// called by the loader thread when it has queued its last texture: wait until the main thread has uploaded them all
void bookworm_wait_uploads()
{
#ifdef __vita__
    while (gfx_pending_jobs() > 0) sceKernelDelayThread(5000);
#endif
#ifndef ZUMA_RELEASE
    bookworm_dump_live_pixels();   // debug: which decoded buffers are still alive once the background load has finished
#endif
}

// ---------------------------------------------------------------------------------------------------------------------------------------------
// Pixel loops of ImageFileLoader (premultiply, alpha-mask merge, atlas edge extrusion). Same results as the C# they replace.
namespace {
struct PixelTimer {   // "[time]" lines for the big sheets, to show where a screen change spends its time
    const char* what; int n; unsigned long long t0;
    PixelTimer(const char* w, int count) : what(w), n(count), t0(now_us()) {}
    ~PixelTimer() { if (n >= kCacheMinPixels) { ZLOG("[time] %s %u ms\n", what, ms_since(t0)); std::fflush(stderr); } }
};
}
void bookworm_premultiply(uint32_t* p, int n, bool pre)
{
    PixelTimer timer(pre ? "premultiply" : "unpremultiply", n);
    if (pre) {
        for (int i = 0; i < n; i++) {
            uint32_t v = p[i], a = v >> 24;
            if (a == 255) continue;
            if (a == 0) { p[i] = 0; continue; }   // large parts of the UI sheets are empty
            uint32_t b = (v & 0xFF) * a / 255, g = ((v >> 8) & 0xFF) * a / 255, r = ((v >> 16) & 0xFF) * a / 255;
            p[i] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    } else {
        // the Vita CPU divides in software: x / a == (x * ceil(2^24 / a)) >> 24 for every x < 2^16 and a < 256
        uint32_t recip[256];
        recip[0] = 0;
        for (uint32_t d = 1; d < 256; d++) recip[d] = ((1u << 24) + d - 1) / d;
        for (int i = 0; i < n; i++) {
            uint32_t v = p[i], a = v >> 24;
            if (a == 255 || a == 0) continue;
            const uint64_t q = recip[a];
            uint32_t b = (uint32_t)((((v & 0xFF) * 255 + a / 2) * q) >> 24), g = (uint32_t)(((((v >> 8) & 0xFF) * 255 + a / 2) * q) >> 24), r = (uint32_t)(((((v >> 16) & 0xFF) * 255 + a / 2) * q) >> 24);
            if (b > 255) b = 255; if (g > 255) g = 255; if (r > 255) r = 255;
            p[i] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
}

void bookworm_merge_alpha(uint32_t* c, const uint32_t* a, int n)
{
    PixelTimer timer("alpha mask", n);
    for (int i = 0; i < n; i++) c[i] = (c[i] & 0xFFFFFF) | ((a[i] & 0xFF) << 24);
}

// rects: count x {left, top, right, bottom}. One byte per pixel: 0 free, 1 inside a rect, 2 gutter pixel claimed by exactly one rect, 3 claimed by two (left untouched).
void bookworm_extrude_edges(uint32_t* pixels, int w, int h, const int* rects, int count)
{
    if (w <= 0 || h <= 0) return;
    PixelTimer timer("edge extrude", (int)((long long)w * h));
    std::vector<uint8_t> map((size_t)w * h, 0);
    for (int k = 0; k < count; k++) {
        int t = rects[k * 4 + 1] > 0 ? rects[k * 4 + 1] : 0, b = rects[k * 4 + 3] < h ? rects[k * 4 + 3] : h;
        int l = rects[k * 4] > 0 ? rects[k * 4] : 0, r = rects[k * 4 + 2] < w ? rects[k * 4 + 2] : w;
        for (int y = t; y < b; y++) std::memset(&map[(size_t)y * w + l], 1, r > l ? (size_t)(r - l) : 0);
    }
    // pass 1: claim the one-pixel gutter around every rect; a pixel wanted by two rects is left alone
    for (int k = 0; k < count; k++) {
        int L = rects[k * 4], T = rects[k * 4 + 1], R = rects[k * 4 + 2], B = rects[k * 4 + 3];
        if (R - L <= 0 || B - T <= 0) continue;
        for (int y = T - 1; y <= B; y++) for (int x = L - 1; x <= R; x++) {
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            if (!(x < L || x >= R || y < T || y >= B)) continue;
            uint8_t& m = map[(size_t)y * w + x];
            if (m == 0) m = 2; else if (m == 2) m = 3;
        }
    }
    // pass 2: copy the nearest edge pixel of the owning rect into every singly-claimed gutter pixel
    for (int k = 0; k < count; k++) {
        int L = rects[k * 4], T = rects[k * 4 + 1], R = rects[k * 4 + 2], B = rects[k * 4 + 3];
        if (R - L <= 0 || B - T <= 0) continue;
        for (int y = T - 1; y <= B; y++) for (int x = L - 1; x <= R; x++) {
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            if (!(x < L || x >= R || y < T || y >= B)) continue;
            size_t n = (size_t)y * w + x;
            if (map[n] != 2) continue;
            int cx = x < L ? L : (x > R - 1 ? R - 1 : x), cy = y < T ? T : (y > B - 1 ? B - 1 : y);
            pixels[n] = pixels[(size_t)cy * w + cx];
        }
    }
}

#ifdef __vita__
#include <psp2/rtc.h>
// local time minus UTC, in seconds, from the Vita's own system clock settings (time zone + daylight saving)
int bookworm_local_utc_offset_seconds()
{
    SceRtcTick utc, loc;
    if (sceRtcGetCurrentTick(&utc) < 0) return 0;
    if (sceRtcConvertUtcToLocalTime(&utc, &loc) < 0) return 0;
    return (int)(((long long)loc.tick - (long long)utc.tick) / 1000000ll);
}
#endif
