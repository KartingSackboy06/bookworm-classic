// bookworm_texpack.cpp - pre-compressed copies of the big art sheets.
//
// The level-select thumbnail sheets and the character sheet took 1-2 s each to PNG-decode on every screen change, and as RGBA they filled
// graphics memory. The first time such a sheet is loaded it is compressed (DXT1 / DXT5, which the GPU samples directly) from the same
// finished pixels the game would upload, and saved under <data>/assets/cache. Later loads read that file: no PNG decode, and 1/4 to 1/8 of the
// graphics memory (less where the size has to be rounded up to a power of two).
//
// ImageFileLoader (C#, patched by tools/prep_bookworm_src.py) calls bookworm_pack_load first and bookworm_pack_store after processing the pixels.
// The saved files travel with the assets folder (to another Vita, another build, or inside a packed assets.zip), so nothing in them depends
// on this card: a file is named from the image's path inside assets/, and it is used when the source image (and its alpha mask) have the
// same size and the same content fingerprint as when it was made. File dates are ignored. A copy is made only when no matching one exists.
// loader.cfg: pack_textures=0 turns this off; pack_min_kpix sets how large an image must be for a copy to be made (thousands of pixels).
#include "xna_shim.h"
#include "bookworm_dxt.h"
#include "zuma_log.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <string>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/types.h>
#if defined(__vita__) && !defined(BOOKWORM_SCE_IO)
#define BOOKWORM_SCE_IO 1
#endif
#ifdef BOOKWORM_SCE_IO
#include <psp2/io/fcntl.h>
#endif

int g_pack_textures = 1;
int g_pack_min_kpix = 2500;   // the three level-select sheets and the character sheet are above this; sharper UI art stays RGBA
size_t bookworm_image_cache_release();

namespace {
const uint32_t kVersion = 2;   // bump only when the pixel pipeline, the encoder or the file layout changes: it retires every saved file
const int kMaxSide = 4096;
std::string g_root, g_dir;   // the assets folder, and cache/ inside it

struct Header {
    char magic[4];
    uint32_t version, width, height, potW, potH, dxt5, salt;
    uint64_t srcSize, srcPrint, maskSize, maskPrint;
    uint32_t dataSize, reserved;
};

// File access. On the Vita it goes straight to sceIo in 1 MB requests: through newlib's fread / fwrite the card managed only about
// 3 MB/s (r42: 1.4 s to read the 4 MB character sheet, 15.5 s to save four copies).
const size_t kChunk = 1024 * 1024;
struct CardFile {
#ifdef BOOKWORM_SCE_IO
    SceUID fd = -1;
    bool open_read(const char* p) { fd = sceIoOpen(p, SCE_O_RDONLY, 0); return fd >= 0; }
    bool open_write(const char* p) { fd = sceIoOpen(p, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777); return fd >= 0; }
    long size() { return (long)sceIoLseek(fd, 0, SCE_SEEK_END); }
    bool seek(long at) { return sceIoLseek(fd, at, SCE_SEEK_SET) == at; }
    long some_read(void* d, size_t n) { return sceIoRead(fd, d, (SceSize)n); }
    long some_write(const void* d, size_t n) { return sceIoWrite(fd, d, (SceSize)n); }
    bool close() { const bool ok = fd < 0 || sceIoClose(fd) >= 0; fd = -1; return ok; }
#else
    FILE* f = nullptr;
    bool open_read(const char* p) { f = std::fopen(p, "rb"); return f != nullptr; }
    bool open_write(const char* p) { f = std::fopen(p, "wb"); return f != nullptr; }
    long size() { return std::fseek(f, 0, SEEK_END) == 0 ? std::ftell(f) : -1; }
    bool seek(long at) { return std::fseek(f, at, SEEK_SET) == 0; }
    long some_read(void* d, size_t n) { return (long)std::fread(d, 1, n, f); }
    long some_write(const void* d, size_t n) { return (long)std::fwrite(d, 1, n, f); }
    bool close() { const bool ok = !f || std::fclose(f) == 0; f = nullptr; return ok; }
#endif
    CardFile() = default;
    CardFile(const CardFile&) = delete;
    ~CardFile() { close(); }
    bool read(void* d, size_t n)    // all n bytes, or false
    {
        for (size_t done = 0; done < n;) {
            const long r = some_read((uint8_t*)d + done, n - done < kChunk ? n - done : kChunk);
            if (r <= 0) return false;
            done += (size_t)r;
        }
        return true;
    }
    bool write(const void* d, size_t n)
    {
        for (size_t done = 0; done < n;) {
            const long r = some_write((const uint8_t*)d + done, n - done < kChunk ? n - done : kChunk);
            if (r <= 0) return false;
            done += (size_t)r;
        }
        return true;
    }
};

// Identifies a source file by its length and a hash of three 16 KB samples (start, middle, end; all of a short file). Reading the samples
// costs a few milliseconds. For PNG the end holds the checksum of all the pixel data, so an edited image does not keep the same value.
struct SourceStamp { uint64_t size = 0, print = 0; };
bool stamp(const cs::String& path, SourceStamp& s)
{
    s = SourceStamp();
    if (path.IsNull()) return true;
    CardFile f;
    if (!f.open_read(path.str().c_str())) return false;   // not a plain file (virtual content): never cached
    const long kSample = 16 * 1024;
    const long len = f.size();
    uint8_t* buf = len >= 0 ? (uint8_t*)std::malloc((size_t)kSample * 3) : nullptr;
    bool ok = buf != nullptr;
    uint64_t h = 1469598103934665603ull;
    const bool whole = len <= kSample * 3;
    for (int part = 0; ok && part < (whole ? 1 : 3); part++) {
        const long at = whole ? 0 : part == 0 ? 0 : part == 1 ? (len - kSample) / 2 : len - kSample;
        const size_t n = (size_t)(whole ? len : kSample);
        ok = f.seek(at) && f.read(buf, n);
        for (size_t i = 0; ok && i < n; i++) h = (h ^ buf[i]) * 1099511628211ull;
    }
    std::free(buf);
    if (ok) { s.size = (uint64_t)len; s.print = h; }
    return ok;
}
// the path inside the assets folder, in lower case (the card's file system ignores case)
std::string asset_key(const cs::String& path)
{
    if (path.IsNull()) return std::string();
    std::string p = path.str().c_str();
    if (p.size() > g_root.size() && p.compare(0, g_root.size(), g_root) == 0 && p[g_root.size()] == '/') p.erase(0, g_root.size() + 1);
    for (char& c : p) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return p;
}
// <image name>-<hash of the image path, mask path and atlas salt>.ptx
std::string cache_name(const cs::String& path, const cs::String& mask, uint32_t salt)
{
    const std::string rel = asset_key(path);
    const std::string key = rel + "|" + asset_key(mask) + "|" + std::to_string(salt);
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : key) h = (h ^ c) * 1099511628211ull;
    std::string base = rel.substr(rel.find_last_of('/') + 1);
    base = base.substr(0, base.find_last_of('.'));
    char tail[32];
    std::snprintf(tail, sizeof tail, "-%08x%08x.ptx", (unsigned)(h >> 32), (unsigned)h);
    return g_dir + "/" + base + tail;
}
int pot(int v) { int p = 8; while (p < v) p <<= 1; return p; }
int used_blocks(int side, int potSide) { int n = (side + 3) / 4 + 1; return n < potSide / 4 ? n : potSide / 4; }   // one spare block for filtering at the edge
unsigned ms_since(std::chrono::steady_clock::time_point t) { return (unsigned)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t).count(); }
const char* short_name(const cs::String& p) { const char* s = p.str().c_str(); const char* c = std::strrchr(s, '/'); return c ? c + 1 : s; }

uint8_t* alloc_blocks(size_t size)
{
    uint8_t* p = (uint8_t*)std::calloc(size, 1);
    if (!p && bookworm_image_cache_release()) p = (uint8_t*)std::calloc(size, 1);
    return p;
}

::Texture2D* make_texture(::GraphicsDevice* gd, int w, int h, int potW, int potH, bool dxt5, uint8_t* blocks, uint32_t size)
{
    ::Texture2D* t = new ::Texture2D();
    t->SetPacked(gd, w, h, potW, potH, dxt5, blocks, size);   // owns `blocks` from here
    return t;
}

struct Slice { const uint32_t* px; int w, h; bool dxt5; uint8_t* out; int blocksW, by0, by1, usedW; };
void* encode_slice(void* arg)
{
    Slice* s = (Slice*)arg;
    bookworm_dxt::encode_rows(s->px, s->w, s->h, s->dxt5, s->out, s->blocksW, s->by0, s->by1, s->usedW);
    return nullptr;
}
void encode_parallel(const uint32_t* px, int w, int h, bool dxt5, uint8_t* out, int blocksW, int usedW, int usedH)
{
    const int kThreads = 3;   // the three CPU cores a game may use
    Slice s[kThreads]; pthread_t th[kThreads]; bool started[kThreads];
    pthread_attr_t attr; pthread_attr_init(&attr); pthread_attr_setstacksize(&attr, 64 * 1024);
    for (int i = 0; i < kThreads; i++) {
        s[i] = { px, w, h, dxt5, out, blocksW, usedH * i / kThreads, usedH * (i + 1) / kThreads, usedW };
        started[i] = i > 0 && pthread_create(&th[i], &attr, encode_slice, &s[i]) == 0;
    }
    pthread_attr_destroy(&attr);
    for (int i = 0; i < kThreads; i++) if (!started[i]) encode_slice(&s[i]);
    for (int i = 0; i < kThreads; i++) if (started[i]) pthread_join(th[i], nullptr);
}

// the header and the used block rows, gathered into large writes
bool write_file(const std::string& name, const Header& hd, const uint8_t* blocks, int blocksW, int usedW, int usedH, int bs)
{
    mkdir(g_dir.c_str(), 0777);   // fails harmlessly when it exists
    const std::string tmp = name + ".tmp";
    size_t cap = kChunk;
    uint8_t* stage = (uint8_t*)std::malloc(cap);
    if (!stage) { cap = 64 * 1024; stage = (uint8_t*)std::malloc(cap); }   // memory is short: smaller writes
    if (!stage) return false;
    CardFile f;
    bool ok = f.open_write(tmp.c_str());
    std::memcpy(stage, &hd, sizeof hd);
    size_t fill = sizeof hd;
    const size_t row = (size_t)usedW * (size_t)bs;
    for (int by = 0; ok && by < usedH; by++) {
        const uint8_t* src = blocks + (size_t)by * (size_t)blocksW * (size_t)bs;
        for (size_t left = row; ok && left > 0;) {
            const size_t n = left < cap - fill ? left : cap - fill;
            std::memcpy(stage + fill, src, n);
            fill += n; src += n; left -= n;
            if (fill == cap) { ok = f.write(stage, fill); fill = 0; }
        }
    }
    if (ok && fill) ok = f.write(stage, fill);
    if (!f.close()) ok = false;
    std::free(stage);
    if (ok) { std::remove(name.c_str()); ok = std::rename(tmp.c_str(), name.c_str()) == 0; }
    if (!ok) std::remove(tmp.c_str());
    return ok;
}
}   // namespace

void bookworm_pack_set_assets(const char* assetsDir)
{
    g_root = assetsDir ? assetsDir : "";
    g_dir = g_root.empty() ? std::string() : g_root + "/cache";
}

::Texture2D* bookworm_pack_load(::GraphicsDevice* gd, const cs::String& path, const cs::String& mask, uint32_t salt)
{
    if (!g_pack_textures || g_dir.empty() || path.IsNull()) return nullptr;
    const auto t0 = std::chrono::steady_clock::now();
    CardFile f;
    if (!f.open_read(cache_name(path, mask, salt).c_str())) return nullptr;
    Header hd;
    SourceStamp src, msk;
    bool ok = f.read(&hd, sizeof hd) && std::memcmp(hd.magic, "PTX1", 4) == 0 && hd.version == kVersion && hd.salt == salt;
    ok = ok && hd.width >= 1 && hd.height >= 1 && hd.width <= (uint32_t)kMaxSide && hd.height <= (uint32_t)kMaxSide && hd.dxt5 <= 1;
    ok = ok && hd.potW == (uint32_t)pot((int)hd.width) && hd.potH == (uint32_t)pot((int)hd.height);
    ok = ok && stamp(path, src) && stamp(mask, msk) && src.size == hd.srcSize && src.print == hd.srcPrint && msk.size == hd.maskSize && msk.print == hd.maskPrint;
    uint8_t* blocks = nullptr;
    uint32_t size = 0;
    unsigned readMs = 0, readKB = 0;
    if (ok) {
        const bool dxt5 = hd.dxt5 != 0;
        const int bs = bookworm_dxt::block_bytes(dxt5), blocksW = (int)hd.potW / 4, blocksH = (int)hd.potH / 4;
        const int usedW = used_blocks((int)hd.width, (int)hd.potW), usedH = used_blocks((int)hd.height, (int)hd.potH);
        const size_t row = (size_t)usedW * (size_t)bs, full = (size_t)blocksW * (size_t)bs, used = row * (size_t)usedH;
        size = (uint32_t)(full * (size_t)blocksH);
        // The whole file is read from its start (so each request begins on a 1 MB boundary), then the header is shifted off the front.
        ok = hd.dataSize == used && (blocks = alloc_blocks(size + sizeof hd)) != nullptr;
        if (ok) {
            const auto r0 = std::chrono::steady_clock::now();
            ok = f.seek(0) && f.read(blocks, sizeof hd + used);
            readMs = ms_since(r0); readKB = (unsigned)((sizeof hd + used) / 1024);
        }
        if (ok) {
            std::memmove(blocks, blocks + sizeof hd, used);
            std::memset(blocks + used, 0, sizeof hd);   // the shifted-from tail; zero wherever no row lands on it
        }
        if (ok && row != full) {   // spread the stored rows to the power-of-two stride, last row first (in place)
            for (int by = usedH - 1; by >= 0; by--) {
                std::memmove(blocks + (size_t)by * full, blocks + (size_t)by * row, row);
                std::memset(blocks + (size_t)by * full + row, 0, full - row);
            }
        }
    }
    f.close();
    if (!ok) {
        std::free(blocks);
        ZLOG("[pack] saved copy not usable (source image changed, older format or damaged file): %s\n", short_name(path));
        std::fflush(stderr);
        return nullptr;
    }
    ::Texture2D* t = make_texture(gd, (int)hd.width, (int)hd.height, (int)hd.potW, (int)hd.potH, hd.dxt5 != 0, blocks, size);
    ZLOG("[pack] loaded %ux%u %s from assets/cache in %u ms (%u KB read in %u ms): %s\n", (unsigned)hd.width, (unsigned)hd.height, hd.dxt5 ? "DXT5" : "DXT1",
                 ms_since(t0), readKB, readMs, short_name(path));
    std::fflush(stderr);
    return t;
}

int g_pack_menu = 1;   // loader.cfg pack_menu=0: leave the main menu backgrounds as RGBA
// r44: the painted main menu sheets (day, night, shared) are below pack_min_kpix but are decoded on every trip back to the menu
static bool is_menu_art(const cs::String& path)
{
    const std::string full = path.str();
    const size_t slash = full.find_last_of('/');
    const char* n = full.c_str() + (slash == std::string::npos ? 0 : slash + 1);
    return !strcasecmp(n, "MainMenu.png") || !strcasecmp(n, "MainMenuNights.png") || !strcasecmp(n, "MAINMENUCOMMON.png")
        || !strcasecmp(n, "nights_loading.png") || !strcasecmp(n, "nights_pc.png");   // r44 log: nights_loading is 2925x1575, ~1.4 s of decode at startup
}

// returns nullptr when the image is not one to compress: the caller then uploads it as RGBA, as before
::Texture2D* bookworm_pack_store(::GraphicsDevice* gd, const cs::String& path, const cs::String& mask, uint32_t salt, const uint32_t* px, int count, int w, int h)
{
    if (!g_pack_textures || g_dir.empty() || path.IsNull() || !px) return nullptr;
    if (w < 1 || h < 1 || w > kMaxSide || h > kMaxSide || (long long)w * h > count) return nullptr;
    if ((long long)w * h < (long long)g_pack_min_kpix * 1000 && !(g_pack_menu && is_menu_art(path))) return nullptr;
    bool opaque = true;
    for (size_t i = 0, n = (size_t)w * (size_t)h; i < n; i++) if ((px[i] >> 24) != 255) { opaque = false; break; }
    const bool dxt5 = !opaque;
    const int potW = pot(w), potH = pot(h), bs = bookworm_dxt::block_bytes(dxt5), blocksW = potW / 4;
    const int usedW = used_blocks(w, potW), usedH = used_blocks(h, potH);
    const uint32_t size = (uint32_t)((size_t)blocksW * (size_t)(potH / 4) * (size_t)bs);
    uint8_t* blocks = alloc_blocks(size);
    if (!blocks) { std::fprintf(stderr, "[pack] no memory to compress %dx%d: %s\n", w, h, short_name(path)); std::fflush(stderr); return nullptr; }
    auto t0 = std::chrono::steady_clock::now();
    encode_parallel(px, w, h, dxt5, blocks, blocksW, usedW, usedH);
    const unsigned encodeMs = ms_since(t0);
    t0 = std::chrono::steady_clock::now();
    Header hd;
    std::memset(&hd, 0, sizeof hd);
    std::memcpy(hd.magic, "PTX1", 4);
    hd.version = kVersion; hd.width = (uint32_t)w; hd.height = (uint32_t)h; hd.potW = (uint32_t)potW; hd.potH = (uint32_t)potH; hd.dxt5 = dxt5 ? 1u : 0u; hd.salt = salt;
    hd.dataSize = (uint32_t)((size_t)usedW * (size_t)usedH * (size_t)bs);
    SourceStamp src, msk;
    bool saved = stamp(path, src) && stamp(mask, msk);
    if (saved) {
        hd.srcSize = src.size; hd.srcPrint = src.print; hd.maskSize = msk.size; hd.maskPrint = msk.print;
        saved = write_file(cache_name(path, mask, salt), hd, blocks, blocksW, usedW, usedH, bs);
    }
    ZLOG("[pack] compressed %dx%d to %s (%u KB of graphics memory) in %u ms, %s %u ms: %s\n", w, h, dxt5 ? "DXT5" : "DXT1", (unsigned)(size / 1024), encodeMs,
                 saved ? "saved in" : "NOT SAVED after", ms_since(t0), short_name(path));
    std::fflush(stderr);
    return make_texture(gd, w, h, potW, potH, dxt5, blocks, size);
}
