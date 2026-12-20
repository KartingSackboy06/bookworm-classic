// vita_gfx.cpp - the XNA/MonoGame graphics classes (Texture2D, RenderTarget2D, GraphicsDevice drawing, EffectPass) on vitaGL (M5).
//
// What the game actually does (read from BaseXNARenderDevice): everything goes through ONE BasicEffect and
// GraphicsDevice.DrawUserPrimitives / DrawUserIndexedPrimitives with VertexPositionColorTexture vertices (triangle lists / strips, a few
// lines), plus SetRenderTarget for offscreen images. So the fixed-function pipeline is enough:
//   EffectPass.Apply()  -> matrices, texture + sampler, blend / depth / stencil / cull state, viewport
//   DrawUserPrimitivesRaw() -> convert the vertices to a compact GL layout, glDrawArrays / glDrawElements
//
// Conventions:
//  * XNA matrices are row-vector (v * M). glLoadMatrixf wants the column-major array of the column-vector matrix, which is exactly M's
//    row-major memory order, so the 16 floats go in unchanged. World*View is multiplied in row-vector order.
//  * XNA and GL both have +y up in clip space; the game's projection (0,w,h,0) puts y=0 at the top, so the screen comes out upright.
//    A RenderTarget2D texture is stored bottom-up in GL, so while one is bound the texture matrix flips v.
//  * The game's "screen" can be a different size than the 960x544 display (it says 800x480 until its own WindowResize). The viewport it sets
//    is mapped onto the display with a uniform scale and centred, so nothing is stretched. Bars are cleared to black every frame.
#include "xna_shim.h"
#include "zuma_log.h"
#include "zuma_memtrack.h"
#include "bookworm_dxt.h"
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>

#ifdef __vita__
#include <vitaGL.h>
#include <malloc.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/gxm.h>
#include <pthread.h>
#include <deque>
#include <utility>
#include <unistd.h>
#include <chrono>

#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
#ifndef GL_MIRRORED_REPEAT
#define GL_MIRRORED_REPEAT 0x8370
#endif

static const int SCREEN_W = 960, SCREEN_H = 544;

// ------------------------------------------------------------------------------------------------------------------ state
static bool g_ready = false;
static int g_virtW = 960, g_virtH = 544;
static int g_targetW = SCREEN_W, g_targetH = SCREEN_H;      // size of what is being drawn into (screen or render target)
static RenderTarget2D* g_target = nullptr;
static bool g_targetDead = false;   // r18: the bound target is a Dead one: clears and draws are skipped
// counters for the [gfx] line
static unsigned g_texCount = 0, g_texLive = 0, g_rtCount = 0;
static unsigned long long g_texBytes = 0;
unsigned long long gfx_tex_bytes() { return g_texBytes; }

// r44: when a texture upload fails, say why: how big the request was, what the OS still has free, what malloc could still hand out
static void gfx_fail_diag(const char* what, int w, int h, unsigned bytes)
{
#ifdef __vita__
    SceKernelFreeMemorySizeInfo fi; std::memset(&fi, 0, sizeof fi); fi.size = sizeof fi;
    unsigned userKB = 0, cdramKB = 0, phyKB = 0;
    if (sceKernelGetFreeMemorySize(&fi) >= 0) { userKB = (unsigned)(fi.size_user / 1024); cdramKB = (unsigned)(fi.size_cdram / 1024); phyKB = (unsigned)(fi.size_phycont / 1024); }
    struct mallinfo mi = mallinfo();
    size_t lo = 0, hi = 96u << 20;   // largest single block malloc can still give: probe in 256 KB steps
    while (hi - lo > (256u << 10)) { size_t mid = (lo + hi) / 2; void* p = malloc(mid); if (p) { free(p); lo = mid; } else hi = mid; }
    fprintf(stderr, "[gfx-fail] %s %dx%d request %u KB | gfx textures %d MB | OS free: user %u KB, cdram %u KB, phycont %u KB | heap: arena %d KB, in use %d KB, free %d KB, largest malloc ~%d KB\n",
            what, w, h, bytes / 1024, (int)(g_texBytes / 1048576ull), userKB, cdramKB, phyKB, (int)(mi.arena / 1024), (int)(mi.uordblks / 1024), (int)(mi.fordblks / 1024), (int)(lo / 1024));
    fflush(stderr);
#else
    (void)what; (void)w; (void)h; (void)bytes;
#endif
}
static unsigned g_draws = 0, g_drawsTotal = 0, g_verts = 0, g_presents = 0, g_glErrors = 0, g_uploadFails = 0;


// ------------------------------------------------------------------------------------------------------------------ deferred GL work (loader thread)
// vitaGL has one context, owned by the main thread. The resource loader runs on its own thread (so the loading screen keeps drawing at 60 fps) and
// every texture call it makes (create, SetData, Dispose) is queued here and executed by the main thread after each Present, a few ms at a time.
static pthread_t g_glThread;
static bool g_glThreadKnown = false;
static pthread_mutex_t g_jobLock = PTHREAD_MUTEX_INITIALIZER;
struct GlJob { int kind; Texture2D* t; uint8_t* data; int size; };   // kind 0 = create storage, 1 = SetData, 2 = release GL texture, 3 = compressed upload
static std::deque<GlJob> g_jobs;
static volatile long g_jobBytes = 0;
static unsigned g_jobsRun = 0, g_jobsQueued = 0;
size_t bookworm_image_cache_release();
static bool off_gl_thread() { return g_glThreadKnown && !pthread_equal(pthread_self(), g_glThread); }
static void queue_job(const GlJob& j)
{
    pthread_mutex_lock(&g_jobLock); g_jobs.push_back(j); g_jobsQueued++; pthread_mutex_unlock(&g_jobLock);
}
// like push_job, but the queue takes over a malloc'd buffer instead of copying it
static void push_owned_job(int kind, Texture2D* t, uint8_t* data, int size)
{
    while (g_jobBytes > 24 * 1024 * 1024) usleep(2000);
    __sync_fetch_and_add(&g_jobBytes, (long)size);
    GlJob j; j.kind = kind; j.t = t; j.size = size; j.data = data;
    queue_job(j);
}
static void push_job(int kind, Texture2D* t, const void* bytes, int size)
{
    GlJob j; j.kind = kind; j.t = t; j.size = size; j.data = nullptr;
    if (bytes && size > 0) {
        // back-pressure: the loader must not run far ahead of the GL thread (every queued image is a full RGBA copy in RAM)
        while (g_jobBytes > 24 * 1024 * 1024) usleep(2000);
        j.data = (uint8_t*)malloc((size_t)size);
        if (!j.data && bookworm_image_cache_release()) j.data = (uint8_t*)malloc((size_t)size);
        if (j.data) { memcpy(j.data, bytes, (size_t)size); __sync_fetch_and_add(&g_jobBytes, (long)size); } else j.size = 0;
    }
    queue_job(j);
}
int gfx_pending_jobs() { pthread_mutex_lock(&g_jobLock); int n = (int)g_jobs.size(); pthread_mutex_unlock(&g_jobLock); return n; }
static void tex_init_storage(Texture2D* t);
static void tex_release_gl(Texture2D* t);
static void tex_upload_packed(Texture2D* t, const uint8_t* blocks, uint32_t size);
void gfx_pump_uploads(int budgetUs)
{
    if (!g_glThreadKnown) return;
    auto t0 = std::chrono::steady_clock::now();
    for (;;) {
        GlJob j;
        pthread_mutex_lock(&g_jobLock);
        if (g_jobs.empty()) { pthread_mutex_unlock(&g_jobLock); break; }
        j = g_jobs.front(); g_jobs.pop_front();
        pthread_mutex_unlock(&g_jobLock);
        if (j.kind == 0) { if (!j.t->IsDisposed) tex_init_storage(j.t); }
        else if (j.kind == 1) { if (!j.t->IsDisposed && j.data) j.t->SetDataRaw(j.data, j.size); }
        else if (j.kind == 3) { if (!j.t->IsDisposed && j.data) tex_upload_packed(j.t, j.data, (uint32_t)j.size); }
        else tex_release_gl(j.t);
        if (j.data) { free(j.data); __sync_fetch_and_sub(&g_jobBytes, (long)j.size); }
        g_jobsRun++;
        if (std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count() >= budgetUs) break;
    }
}

static void gl_err(const char* what)
{
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
        g_glErrors++;
        if (g_glErrors <= 20) { fprintf(stderr, "[gfx] GL error 0x%x after %s\n", (unsigned)e, what); fflush(stderr); }
    }
}

void gfx_init()
{
    if (g_ready) return;
    g_ready = true;
    g_glThread = pthread_self(); g_glThreadKnown = true;
    // same call as the working ZumaVita prototype: no extra GPU pool, 16 MB RAM threshold, no multisampling
    vglInitExtended(0, SCREEN_W, SCREEN_H, 0x1000000, SCE_GXM_MULTISAMPLE_NONE);
    glViewport(0, 0, SCREEN_W, SCREEN_H);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    ZLOG("[gfx] vitaGL ready (%dx%d)\n", SCREEN_W, SCREEN_H); fflush(stderr);
    gl_err("init");
}

void gfx_set_virtual_size(int w, int h)
{
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w == g_virtW && h == g_virtH) return;
    g_virtW = w; g_virtH = h;
    ZLOG("[gfx] game screen size is now %dx%d (display %dx%d)\n", w, h, SCREEN_W, SCREEN_H); fflush(stderr);
}

void gfx_log_stats()
{
    ZLOG("[gfx] presents=%u draws(last 300 frames)=%u verts=%u | textures live=%u uploaded=%u (%.1f MB) render targets=%u gl errors=%u upload failures=%u\n",
            g_presents, g_draws, g_verts, g_texLive, g_texCount, (double)g_texBytes / 1048576.0, g_rtCount, g_glErrors, g_uploadFails);
    {   // what the OS still has free (bytes): user RAM, CDRAM (GPU textures live here first), physically contiguous memory
        SceKernelFreeMemorySizeInfo fi; std::memset(&fi, 0, sizeof fi); fi.size = sizeof fi;
        if (sceKernelGetFreeMemorySize(&fi) >= 0)
            ZLOG("[sysmem] free: user RAM %u KB, CDRAM %u KB, phycont %u KB\n", (unsigned)(fi.size_user / 1024), (unsigned)(fi.size_cdram / 1024), (unsigned)(fi.size_phycont / 1024));
    }
    g_draws = 0; g_verts = 0;
}

// ------------------------------------------------------------------------------------------------------------------ enum mapping
static GLenum map_blend(Blend b)
{
    switch (b) {
        case Blend::One: return GL_ONE;
        case Blend::Zero: return GL_ZERO;
        case Blend::SourceColor: return GL_SRC_COLOR;
        case Blend::InverseSourceColor: return GL_ONE_MINUS_SRC_COLOR;
        case Blend::SourceAlpha: return GL_SRC_ALPHA;
        case Blend::InverseSourceAlpha: return GL_ONE_MINUS_SRC_ALPHA;
        case Blend::DestinationColor: return GL_DST_COLOR;
        case Blend::InverseDestinationColor: return GL_ONE_MINUS_DST_COLOR;
        case Blend::DestinationAlpha: return GL_DST_ALPHA;
        case Blend::InverseDestinationAlpha: return GL_ONE_MINUS_DST_ALPHA;
        case Blend::SourceAlphaSaturation: return GL_SRC_ALPHA_SATURATE;
        default: return GL_ONE;   // BlendFactor / InverseBlendFactor are not used by the game
    }
}
static GLenum map_compare(CompareFunction f)
{
    switch (f) {
        case CompareFunction::Always: return GL_ALWAYS;
        case CompareFunction::Never: return GL_NEVER;
        case CompareFunction::Less: return GL_LESS;
        case CompareFunction::LessEqual: return GL_LEQUAL;
        case CompareFunction::Equal: return GL_EQUAL;
        case CompareFunction::GreaterEqual: return GL_GEQUAL;
        case CompareFunction::Greater: return GL_GREATER;
        case CompareFunction::NotEqual: return GL_NOTEQUAL;
    }
    return GL_ALWAYS;
}
static GLenum map_stencil_op(StencilOperation o)
{
    switch (o) {
        case StencilOperation::Keep: return GL_KEEP;
        case StencilOperation::Zero: return GL_ZERO;
        case StencilOperation::Replace: return GL_REPLACE;
        case StencilOperation::Increment: return GL_INCR;
        case StencilOperation::Decrement: return GL_DECR;
        case StencilOperation::IncrementSaturation: return GL_INCR;
        case StencilOperation::DecrementSaturation: return GL_DECR;
        case StencilOperation::Invert: return GL_INVERT;
    }
    return GL_KEEP;
}
static GLint map_wrap(TextureAddressMode m)
{
    switch (m) {
        case TextureAddressMode::Wrap: return GL_REPEAT;
        case TextureAddressMode::Mirror: return GL_MIRRORED_REPEAT;
        default: return GL_CLAMP_TO_EDGE;
    }
}
static GLint map_filter(TextureFilter f) { return f == TextureFilter::Point ? GL_NEAREST : GL_LINEAR; }

// ------------------------------------------------------------------------------------------------------------------ textures
static void set_default_params(Texture2D* t)
{
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    t->glMinF = t->glMagF = GL_LINEAR; t->glWrapS = t->glWrapT = GL_CLAMP_TO_EDGE;
}

static void create_gl_texture(Texture2D* t, bool params = true)
{
    gfx_init();
    GLuint id = 0;
    while (glGetError() != GL_NO_ERROR) {}
    glGenTextures(1, &id);
    t->glTexture = id;
    glBindTexture(GL_TEXTURE_2D, id);
    if (params) set_default_params(t);
    g_texLive++; g_texCount++;
}

Texture2D::Texture2D(::GraphicsDevice* gd, int width, int height) : Texture2D(gd, width, height, false, SurfaceFormat::Color) {}
static bool g_texInitFailed = false;   // r18: the last blank texture's allocation failed (read by make_fbo)
static void tex_init_storage(Texture2D* t)
{
    g_texInitFailed = false;
    int width = t->Width, height = t->Height;
    // storage for a texture the game fills with SetData (and for render targets); always RGBA8 here, whatever XNA format was asked for
    create_gl_texture(t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    t->glAllocated = true;
    g_texBytes += (unsigned long long)width * height * 4;
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) { g_texInitFailed = true; g_uploadFails++; if (g_uploadFails <= 20) { fprintf(stderr, "[gfx] texture %dx%d: GL error 0x%x (out of GPU memory?)\n", width, height, (unsigned)e); fflush(stderr); gfx_fail_diag("blank texture", width, height, (unsigned)width * height * 4); } }
}
Texture2D::Texture2D(::GraphicsDevice* gd, int width, int height, bool, SurfaceFormat format)
{
    GraphicsDevice = gd; Width = width; Height = height; Format = format;
    Bounds = Rectangle(0, 0, width, height);
    if (width <= 0 || height <= 0) return;
    if (off_gl_thread()) { push_job(0, this, nullptr, 0); return; }   // loader thread: the main thread creates the GL texture
    tex_init_storage(this);
}
Texture2D::~Texture2D() {}
// r48: a texture's GPU memory is not handed back right away. Frames that were already submitted (the pause/replay screens draw into render targets and
// sample these textures) can still be reading or writing it; if the memory is reused at once by the next group that loads, the late GPU work lands in the
// new texture and shows up as blocks of noise. The GL name is parked for a few presents and only then deleted.
struct Zombie { GLuint id; unsigned present; bool fbo; };
static std::deque<Zombie> gpu_zombies;
static unsigned g_zombieMax = 0, g_zombieDeleted = 0;
static void gl_delete_later(GLuint id) { if (id) { Zombie z; z.id = id; z.present = g_presents; z.fbo = false; gpu_zombies.push_back(z); if (gpu_zombies.size() > g_zombieMax) g_zombieMax = (unsigned)gpu_zombies.size(); } }
// a render target's framebuffer owns its depth/stencil memory, which the GPU may still be writing to: it is parked the same way
static void gl_delete_fbo_later(GLuint id) { if (id) { Zombie z; z.id = id; z.present = g_presents; z.fbo = true; gpu_zombies.push_back(z); } }
static unsigned g_lastDelPresent = 0;   // present of the most recent real glDelete*
static void gl_flush_zombies()
{
    while (!gpu_zombies.empty() && g_presents - gpu_zombies.front().present >= 4) {
        Zombie z = gpu_zombies.front(); gpu_zombies.pop_front();
        if (z.fbo) glDeleteFramebuffers(1, &z.id); else glDeleteTextures(1, &z.id);
        g_zombieDeleted++;
        g_lastDelPresent = g_presents;
    }
}
// r28: crash dump ed8540a9 (a language switch, glClear on a new title target inside glViewport, 43 targets alive): the GPU memory ran out because the parked
// (zombie) targets and textures of the old language were still held while the new language's were created. When many targets are alive, wait for the GPU
// and give back everything parked before making another one.
static unsigned g_purges = 0;
static void gl_purge_zombies_now()
{
    glFinish();
    unsigned n = 0;
    while (!gpu_zombies.empty()) {
        Zombie z = gpu_zombies.front(); gpu_zombies.pop_front();
        if (z.fbo) glDeleteFramebuffers(1, &z.id); else glDeleteTextures(1, &z.id);
        g_zombieDeleted++; n++;
        g_lastDelPresent = g_presents;
    }
    if (n && ++g_purges <= 40) { ZLOG("[gfx] %u parked GPU objects released early at present %u\n", n, g_presents); fflush(stderr); }
}
static void tex_release_gl(Texture2D* t)
{
    if (t->glTexture) {
        gl_delete_later(t->glTexture);
        t->glTexture = 0;
        if (g_texLive) g_texLive--;
        if (t->glAllocated) { unsigned long long b = t->packedBytes ? (unsigned long long)t->packedBytes : (unsigned long long)t->Width * t->Height * 4; g_texBytes = g_texBytes > b ? g_texBytes - b : 0; }
        t->glAllocated = false;
        t->packedBytes = 0;
    }
}

// r51: the loading dialog (ConfirmDialog in the game code) waits for this before the next screen loads its sheets
int g_confirm_presents = 70;   // loader.cfg confirm_presents (0 = no loading dialog)
bool bookworm_gpu_confirm(int minPresents)
{
    return gpu_zombies.empty() && gfx_pending_jobs() == 0 && (g_presents - g_lastDelPresent) >= (unsigned)minPresents;
}
int bookworm_confirm_presents() { return g_confirm_presents; }
// a compressed art sheet. If the GPU refuses it, the blocks are expanded and uploaded as ordinary RGBA.
static void tex_upload_packed(Texture2D* t, const uint8_t* blocks, uint32_t size)
{
    if (t->glTexture) tex_release_gl(t);
    create_gl_texture(t, false);
    while (glGetError() != GL_NO_ERROR) {}
    auto tUp = std::chrono::steady_clock::now();
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, t->packedDxt5 ? GL_COMPRESSED_RGBA_S3TC_DXT5_EXT : GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, t->potW, t->potH, 0, (GLsizei)size, blocks);
    GLenum e = glGetError();
    ZLOG("[tex] packed upload gl id=%u %ux%u present=%u gl error=0x%x\n", (unsigned)t->glTexture, t->potW, t->potH, g_presents, (unsigned)e); fflush(stderr);
    if (e == GL_NO_ERROR) {
        set_default_params(t);   // r51: filtering/wrap are set after the upload, not before
        t->glAllocated = true;
        t->packedBytes = size;
        g_texBytes += size;
        ZLOG("[time] compressed upload %dx%d %s %d ms\n", t->potW, t->potH, t->packedDxt5 ? "DXT5" : "DXT1", (int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - tUp).count());
        fflush(stderr);
        return;
    }
    set_default_params(t);
    g_uploadFails++;
    fprintf(stderr, "[gfx] compressed upload %dx%d: GL error 0x%x, using RGBA instead\n", t->potW, t->potH, (unsigned)e); fflush(stderr);
    gfx_fail_diag("compressed upload", t->potW, t->potH, (unsigned)size);
    t->uScale = t->vScale = 1.0f;
    const size_t bytes = (size_t)t->Width * (size_t)t->Height * 4;
    uint32_t* rgba = (uint32_t*)malloc(bytes);
    if (!rgba && bookworm_image_cache_release()) rgba = (uint32_t*)malloc(bytes);
    if (!rgba) return;
    bookworm_dxt::decode(blocks, t->potW / 4, t->packedDxt5, t->Width, t->Height, rgba);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t->Width, t->Height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    free(rgba);
    t->glAllocated = true;
    g_texBytes += bytes;
    gl_err("compressed fallback");
}
void Texture2D::SetPacked(::GraphicsDevice* gd, int width, int height, int potWidth, int potHeight, bool dxt5, uint8_t* blocks, uint32_t size)
{
    GraphicsDevice = gd; Width = width; Height = height; Format = SurfaceFormat::Color;
    Bounds = Rectangle(0, 0, width, height);
    potW = potWidth; potH = potHeight; packedDxt5 = dxt5;
    uScale = (float)width / (float)potWidth; vScale = (float)height / (float)potHeight;
    if (off_gl_thread()) { push_owned_job(3, this, blocks, (int)size); return; }
    gfx_init();
    tex_upload_packed(this, blocks, size);
    free(blocks);
}
void Texture2D::Dispose()
{
    if (off_gl_thread()) { IsDisposed = true; push_job(2, this, nullptr, 0); return; }
    tex_release_gl(this);
    GraphicsResource::Dispose();
}

Texture2D* Texture2D::FromStream(::GraphicsDevice* gd, cs::Stream*)
{
    // PNG/JPG decode is not needed for the XNB content; the game only calls this for loose image files
    XNA_UNIMPLEMENTED();
    return new Texture2D(gd, 1, 1);
}

void Texture2D::SetFromXnb(SurfaceFormat fmt, int w, int h, const uint8_t* data, uint32_t size)
{
    Format = fmt; Width = w; Height = h; Bounds = Rectangle(0, 0, w, h);
    if (w <= 0 || h <= 0 || !data) return;
    if (glTexture) { gl_delete_later(glTexture); glTexture = 0; if (g_texLive) g_texLive--; }
    create_gl_texture(this);
    GLenum cfmt = 0;
    switch (fmt) {
        case SurfaceFormat::Dxt1: cfmt = GL_COMPRESSED_RGBA_S3TC_DXT1_EXT; break;
        case SurfaceFormat::Dxt3: cfmt = GL_COMPRESSED_RGBA_S3TC_DXT3_EXT; break;
        case SurfaceFormat::Dxt5: cfmt = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT; break;
        default: break;
    }
    while (glGetError() != GL_NO_ERROR) {}
    if (cfmt) glCompressedTexImage2D(GL_TEXTURE_2D, 0, cfmt, w, h, 0, (GLsizei)size, data);
    else glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    glAllocated = true;
    g_texBytes += size;
    GLenum e = glGetError();
    if (e == GL_NO_ERROR && cfmt) {
        set_default_params(this);
    }
    if (e != GL_NO_ERROR) {
        g_uploadFails++;
        if (g_uploadFails <= 20) { fprintf(stderr, "[gfx] upload %dx%d fmt=%d (%u bytes): GL error 0x%x (out of GPU memory?)\n", w, h, (int)fmt, size, (unsigned)e); fflush(stderr); gfx_fail_diag("upload", w, h, (unsigned)size); }
    }
    if (g_texCount <= 3 || g_texCount % 25 == 0) {
        ZLOG("[gfx] %u textures uploaded, %.1f MB (last: %dx%d fmt=%d)\n", g_texCount, (double)g_texBytes / 1048576.0, w, h, (int)fmt);
        fflush(stderr);
    }
}

// SetData<uint>/SetData<Color>: the game keeps pixels as RGBA bytes (R in the lowest byte of the uint), which is the GL layout, so no conversion.
static std::vector<uint32_t> g_conv;   // scratch for 16-bit -> RGBA8 conversion
void Texture2D::SetDataRaw(const void* bytes, int size)
{
    if (!bytes || size <= 0 || Width <= 0 || Height <= 0) return;
    if (off_gl_thread()) { push_job(1, this, bytes, size); return; }   // loader thread: copied, uploaded later by the main thread
    if (potW) { tex_release_gl(this); potW = potH = 0; uScale = vScale = 1.0f; }   // new pixels for a compressed sheet: back to RGBA
    if (!glTexture) { gfx_init(); create_gl_texture(this); }
    const void* pixels = bytes;
    int n;
    if (Format == SurfaceFormat::Bgr565) {
        // Image.FromMemory: ushort RGB565 (red in the top 5 bits) -> RGBA8 (opaque)
        n = size / 2;
        int rows16 = n / Width; if (rows16 > Height) rows16 = Height; if (rows16 <= 0) return;
        n = rows16 * Width;
        if ((int)g_conv.size() < n) g_conv.resize((size_t)n);
        const uint16_t* src = (const uint16_t*)bytes;
        for (int i = 0; i < n; i++) {
            uint32_t v = src[i], r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
            g_conv[(size_t)i] = 0xFF000000u | (((b << 3) | (b >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((r << 3) | (r >> 2));
        }
        pixels = g_conv.data();
    } else n = size / 4;
    int rows = n / Width;
    if (rows > Height) rows = Height;
    if (rows <= 0) return;
    glBindTexture(GL_TEXTURE_2D, glTexture);
    if (!glAllocated) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, Width, Height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glAllocated = true;
        g_texBytes += (unsigned long long)Width * Height * 4;
    }
    auto tUp = std::chrono::steady_clock::now();
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, Width, rows, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    gl_err("SetData");
    if ((long long)Width * rows >= 1000000) {
        ZLOG("[time] upload %dx%d %d ms\n", Width, rows, (int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - tUp).count());
        fflush(stderr);
    }
}

void Texture2D::GetDataRaw(void*, int) { XNA_UNIMPLEMENTED(); }   // the game never reads textures back (RecoverImageBitsFromRenderData returns 0)

// ------------------------------------------------------------------------------------------------------------------ render targets
static void make_fbo(RenderTarget2D* rt)
{
    if (!rt->glTexture) { rt->Dead = true; return; }
    // r29: the language switch disposes ~24 targets (19 live afterwards) and then builds the new ones in the same frame, so the live count never reached 30 and
    // the purge never ran (dump 2ef82707). Purge whenever a batch of objects is parked too.
    if (!gpu_zombies.empty() && (g_rtCount >= 30 || gpu_zombies.size() >= 8)) gl_purge_zombies_now();
    while (glGetError() != GL_NO_ERROR) {}
    glGenFramebuffers(1, &rt->glFramebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, rt->glFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt->glTexture, 0);
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    GLenum ge = glGetError();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    g_rtCount++;
    // r18: a target the GPU could not back (texture or framebuffer allocation failed) is marked Dead. Clearing one crashed the app inside sceGxm
    // (crash dumps 2d68eb49 and c91e3757: glClear on a new 800x96 title image with 43-45 targets alive and no GPU memory left).
    bool bad = (st != GL_FRAMEBUFFER_COMPLETE) || ge != GL_NO_ERROR || g_texInitFailed || !rt->glFramebuffer;
    unsigned userKB = 0, cdramKB = 0;
#ifdef __vita__
    { SceKernelFreeMemorySizeInfo fi; std::memset(&fi, 0, sizeof fi); fi.size = sizeof fi;
      if (sceKernelGetFreeMemorySize(&fi) >= 0) { userKB = (unsigned)(fi.size_user / 1024); cdramKB = (unsigned)(fi.size_cdram / 1024); } }
#endif
    ZLOG("[gfx] render target %dx%d created at present %u (%u live, free user %u KB cdram %u KB)\n", rt->Width, rt->Height, g_presents, g_rtCount, userKB, cdramKB); fflush(stderr);
    if (bad) {
        rt->Dead = true;
        static unsigned s_deadLogs = 0;
        if (++s_deadLogs <= 20) { fprintf(stderr, "[gfx] render target %dx%d is DEAD: framebuffer status 0x%x, GL error 0x%x (drawing to it is skipped)\n", rt->Width, rt->Height, (unsigned)st, (unsigned)ge); fflush(stderr); gfx_fail_diag("render target", rt->Width, rt->Height, (unsigned)rt->Width * rt->Height * 8); }
    }
}
RenderTarget2D::RenderTarget2D(::GraphicsDevice* gd, int width, int height) : Texture2D(gd, width, height) { make_fbo(this); }
RenderTarget2D::RenderTarget2D(::GraphicsDevice* gd, int width, int height, bool mipmap, SurfaceFormat format, int) : Texture2D(gd, width, height, mipmap, format) { make_fbo(this); }
void RenderTarget2D::Dispose()
{
    if (glFramebuffer) {
        if (g_target == this) { glBindFramebuffer(GL_FRAMEBUFFER, 0); g_target = nullptr; g_targetDead = false; g_targetW = SCREEN_W; g_targetH = SCREEN_H; }
        ZLOG("[gfx] render target %dx%d disposed at present %u (framebuffer and texture parked)\n", Width, Height, g_presents); fflush(stderr);
        gl_delete_fbo_later(glFramebuffer); glFramebuffer = 0;
        if (g_rtCount) g_rtCount--;
    }
    Texture2D::Dispose();
}

void GraphicsDevice::SetRenderTarget(RenderTarget2D* t)
{
    CurrentTarget = t;
    g_target = t;
    g_targetDead = false;
    if (t && t->Dead) {
        // r18: nothing can be drawn to it. Stay on the back buffer's state, but every clear and draw is skipped until the target changes.
        g_targetDead = true;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        g_targetW = t->Width; g_targetH = t->Height;
        Viewport.X = 0; Viewport.Y = 0; Viewport.Width = t->Width; Viewport.Height = t->Height;
        Viewport.MinDepth = 0.0f; Viewport.MaxDepth = 1.0f;
    } else if (t && t->glFramebuffer) {
        glBindFramebuffer(GL_FRAMEBUFFER, t->glFramebuffer);
        g_targetW = t->Width; g_targetH = t->Height;
        // XNA/MonoGame reset the viewport to the whole render target here, and the game relies on it (BaseXNARenderDevice.SetCurrentContext sets
        // only the projection for a target). Without this a small off-screen text image (frog lives "x 3", the map zone name) was drawn with the
        // previous 800x480 screen viewport: stretched and clipped.
        Viewport.X = 0; Viewport.Y = 0; Viewport.Width = t->Width; Viewport.Height = t->Height;
        Viewport.MinDepth = 0.0f; Viewport.MaxDepth = 1.0f;
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        g_targetW = SCREEN_W; g_targetH = SCREEN_H;
        g_target = nullptr;
        Viewport.X = 0; Viewport.Y = 0; Viewport.Width = g_virtW; Viewport.Height = g_virtH;   // back buffer (the game sets its own viewport right after)
        Viewport.MinDepth = 0.0f; Viewport.MaxDepth = 1.0f;
    }
}

// ------------------------------------------------------------------------------------------------------------------ clear / present
static void do_clear(unsigned flags, const Color& c)
{
    if (g_targetDead) return;   // r18
    glDisable(GL_SCISSOR_TEST);
    glClearColor(c.R / 255.0f, c.G / 255.0f, c.B / 255.0f, c.A / 255.0f);
    GLbitfield m = 0;
    if (flags & 1) { glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); m |= GL_COLOR_BUFFER_BIT; }
    if (flags & 2) { glDepthMask(GL_TRUE); glClearDepth(1.0f); m |= GL_DEPTH_BUFFER_BIT; }
    if (flags & 4) { glStencilMask(0xFF); glClearStencil(0); m |= GL_STENCIL_BUFFER_BIT; }
    if (m) glClear(m);
}
void GraphicsDevice::Clear(const ::Color& color) { do_clear(1 | 2 | 4, color); }
void GraphicsDevice::Clear(ClearOptions options, const ::Color& color, float, int) { do_clear((unsigned)options, color); }

// ---- r17c: the page-slide snapshot. The old page's pixels are read back in the Present that shows it (so the layout can change underneath), kept as one
//      960x544 texture while the slide lasts, and drawn with raw GL by bookworm_snapshot_draw. State: 0 none, 1 asked for, 2 ready, 3 failed.
static int g_snapState = 0;
static GLuint g_snapTex = 0;
static int g_snapTopFirst = -1;   // glReadPixels row order, found once (snap_calibrate): 1 = the first row is the top of the screen, 0 = the bottom (GL's convention)
static void snap_calibrate();
static void snap_release()
{
    if (g_snapTex) { gl_delete_later(g_snapTex); g_snapTex = 0; }
}
static void snap_capture()
{
    snap_release();
    g_snapState = 3;
    std::vector<uint8_t> px((size_t)SCREEN_W * SCREEN_H * 4);
    glReadPixels(0, 0, SCREEN_W, SCREEN_H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    while (glGetError() != GL_NO_ERROR) {}
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, SCREEN_W, SCREEN_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
        gl_delete_later(id);
        ZLOG("[slide] snapshot upload failed: GL error 0x%x\n", (unsigned)e); fflush(stderr);
        return;
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    g_snapTex = id;
    g_snapState = 2;
    ZLOG("[slide] snapshot taken at present %u\n", g_presents); fflush(stderr);
}
void bookworm_snapshot_request() { snap_release(); g_snapState = 1; }
int bookworm_snapshot_state() { return g_snapState; }
void bookworm_snapshot_free()
{
    if (g_snapState == 2) { ZLOG("[slide] snapshot freed at present %u\n", g_presents); fflush(stderr); }
    snap_release();
    g_snapState = 0;
}

void GraphicsDevice::Present()
{
    g_presents++;
    gl_flush_zombies();
    if (g_presents == 1 || g_presents == 60 || g_presents == 600 || g_presents == 3600) {   // always on: is anything being drawn?
        fprintf(stderr, "[gfx] present #%u: draws so far %u, textures live %u (%.0f MB), render targets %u, gl errors %u, upload failures %u\n", g_presents, g_drawsTotal, g_texLive, (double)g_texBytes / 1048576.0, g_rtCount, g_glErrors, g_uploadFails);
        fflush(stderr);
    }
    if (g_presents == 1) { ZLOG("[gfx] first Present (draw calls so far: %u)\n", g_drawsTotal); fflush(stderr); }
    gl_err("frame");
    // Bookworm is natively 960x544: no pillarbox bars (apply_viewport still maps a smaller virtual size onto the display, centred).
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, SCREEN_W, SCREEN_H);
    if (g_snapTopFirst < 0 && g_presents >= 3) snap_calibrate();
    if (g_snapState == 1) snap_capture();
    if (g_presents == 30 || g_presents == 300 || g_presents == 900) {   // always on: what is in the back buffer right now? (12 sample pixels)
        int nonblack = 0; unsigned char px[4] = {0, 0, 0, 0}, centre[4] = {0, 0, 0, 0};
        for (int gy = 1; gy <= 3; gy++)
            for (int gx = 1; gx <= 4; gx++) {
                glReadPixels(SCREEN_W * gx / 5, SCREEN_H * gy / 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
                if (px[0] | px[1] | px[2]) nonblack++;
                if (gx == 3 && gy == 2) { centre[0] = px[0]; centre[1] = px[1]; centre[2] = px[2]; centre[3] = px[3]; }
            }
        ZLOG("[gfx] back buffer probe at present #%u: %d of 12 sample pixels are not black; centre = %d,%d,%d,%d\n", g_presents, nonblack, centre[0], centre[1], centre[2], centre[3]);
        fflush(stderr);
    }
    vglSwapBuffers(bookworm_ime_active() ? GL_TRUE : GL_FALSE);   // GL_TRUE: also runs sceCommonDialogUpdate for the IME dialog
    // the game's own Clear covers only what it thinks is the screen; keep the letterbox bars (and any stale buffer) black
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, SCREEN_W, SCREEN_H);
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    if (g_target) glBindFramebuffer(GL_FRAMEBUFFER, g_target->glFramebuffer);
    gfx_pump_uploads(6000);   // textures the loader thread queued: at least one, then up to ~6 ms more
}


// ------------------------------------------------------------------------------------------------------------------ effect state
struct StateSnap {      // everything glEnable/glBlendFunc/... depends on; compared with the last applied one so unchanged state costs nothing
    int blendEnable, bSrcC, bDstC, bSrcA, bDstA;
    int depthEnable, depthWrite, depthFunc;
    int stencilEnable, stencilFunc, stencilRef, sPass, sFail, sZFail;
    int cull;
    int alphaTest, alphaFunc, alphaRef;
};
static StateSnap g_lastSnap;
static bool g_haveSnap = false;
static void reset_state_cache() { g_haveSnap = false; }
static float g_effectAlpha = 1.0f;

static void apply_pipeline_state(::GraphicsDevice* gd, bool alphaTest, CompareFunction alphaFn, int alphaRef)
{
    StateSnap s;
    memset(&s, 0, sizeof s);
    BlendState* b = gd ? gd->BlendState : nullptr;
    if (b) {
        s.bSrcC = (int)map_blend(b->ColorSourceBlend); s.bDstC = (int)map_blend(b->ColorDestinationBlend);
        s.bSrcA = (int)map_blend(b->AlphaSourceBlend); s.bDstA = (int)map_blend(b->AlphaDestinationBlend);
        s.blendEnable = !(s.bSrcC == GL_ONE && s.bDstC == GL_ZERO && s.bSrcA == GL_ONE && s.bDstA == GL_ZERO);
    }
    DepthStencilState* d = gd ? gd->DepthStencilState : nullptr;
    if (d) {
        s.depthEnable = d->DepthBufferEnable; s.depthWrite = d->DepthBufferWriteEnable; s.depthFunc = (int)map_compare(d->DepthBufferFunction);
        s.stencilEnable = d->StencilEnable; s.stencilFunc = (int)map_compare(d->StencilFunction); s.stencilRef = d->ReferenceStencil;
        s.sPass = (int)map_stencil_op(d->StencilPass); s.sFail = (int)map_stencil_op(d->StencilFail); s.sZFail = (int)map_stencil_op(d->StencilDepthBufferFail);
    }
    RasterizerState* r = gd ? gd->RasterizerState : nullptr;
    s.cull = r ? (int)r->CullMode : 0;
    s.alphaTest = alphaTest; s.alphaFunc = (int)map_compare(alphaFn); s.alphaRef = alphaRef;
    if (g_haveSnap && memcmp(&s, &g_lastSnap, sizeof s) == 0) return;
    g_lastSnap = s; g_haveSnap = true;

    if (s.blendEnable) { glEnable(GL_BLEND); glBlendFuncSeparate((GLenum)s.bSrcC, (GLenum)s.bDstC, (GLenum)s.bSrcA, (GLenum)s.bDstA); }
    else glDisable(GL_BLEND);
    // Bookworm is purely 2D and draws everything at z=0 in painter's order: never depth-test (a LESS test would reject every draw after the first)
    glDisable(GL_DEPTH_TEST);
    glDepthMask(s.depthWrite ? GL_TRUE : GL_FALSE);
    if (s.stencilEnable) {
        glEnable(GL_STENCIL_TEST);
        glStencilFunc((GLenum)s.stencilFunc, s.stencilRef, 0xFF);
        glStencilOp((GLenum)s.sFail, (GLenum)s.sZFail, (GLenum)s.sPass);
        glStencilMask(0xFF);
    } else glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);   // a 2D game never wants culling; the XNA default (CullCounterClockwise) can drop every y-down quad
    if (s.alphaTest) { glEnable(GL_ALPHA_TEST); glAlphaFunc((GLenum)s.alphaFunc, s.alphaRef / 255.0f); } else glDisable(GL_ALPHA_TEST);
}

static float g_dbgProj[16], g_dbgWV[16];
static int g_dbgVp[4] = {0, 0, 0, 0};
static int g_dbgScissor = 0;
static void apply_viewport(::GraphicsDevice* gd)
{
    const ::Viewport& vp = gd->Viewport;
    int x, y, w, h;
    if (g_target) {
        x = vp.X; w = vp.Width; h = vp.Height; y = g_targetH - (vp.Y + vp.Height);
    } else {
        float sc = std::fmin((float)SCREEN_W / (float)g_virtW, (float)SCREEN_H / (float)g_virtH);
        float ox = ((float)SCREEN_W - (float)g_virtW * sc) * 0.5f, oy = ((float)SCREEN_H - (float)g_virtH * sc) * 0.5f;
        int x0 = (int)std::lround(ox + (float)vp.X * sc), x1 = (int)std::lround(ox + (float)(vp.X + vp.Width) * sc);
        int y0 = (int)std::lround(oy + (float)vp.Y * sc), y1 = (int)std::lround(oy + (float)(vp.Y + vp.Height) * sc);
        x = x0; w = x1 - x0; h = y1 - y0; y = SCREEN_H - y1;
    }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    glViewport(x, y, w, h);
    g_dbgVp[0] = x; g_dbgVp[1] = y; g_dbgVp[2] = w; g_dbgVp[3] = h;
}

// RasterizerState.ScissorTestEnable + GraphicsDevice.ScissorRectangle (in the game's screen / render-target pixels, y down)
static void apply_scissor(::GraphicsDevice* gd)
{
    RasterizerState* r = gd ? gd->RasterizerState : nullptr;
    g_dbgScissor = (r && r->ScissorTestEnable) ? 1 : 0;
    if (!r || !r->ScissorTestEnable) { glDisable(GL_SCISSOR_TEST); return; }
    const ::Rectangle& sr = gd->ScissorRectangle;
    int x0, y0, x1, y1;
    if (g_target) {
        x0 = sr.X; x1 = sr.X + sr.Width; y0 = sr.Y; y1 = sr.Y + sr.Height;
        int t = g_targetH - y1; y1 = g_targetH - y0; y0 = t;
    } else {
        float sc = std::fmin((float)SCREEN_W / (float)g_virtW, (float)SCREEN_H / (float)g_virtH);
        float ox = ((float)SCREEN_W - (float)g_virtW * sc) * 0.5f, oy = ((float)SCREEN_H - (float)g_virtH * sc) * 0.5f;
        x0 = (int)std::lround(ox + (float)sr.X * sc); x1 = (int)std::lround(ox + (float)(sr.X + sr.Width) * sc);
        int yt = (int)std::lround(oy + (float)sr.Y * sc), yb = (int)std::lround(oy + (float)(sr.Y + sr.Height) * sc);
        y0 = SCREEN_H - yb; y1 = SCREEN_H - yt;
    }
    if (x1 < x0) x1 = x0;
    if (y1 < y0) y1 = y0;
    glEnable(GL_SCISSOR_TEST);
    glScissor(x0, y0, x1 - x0, y1 - y0);
}

static void load_matrices(const ::Matrix& proj, const ::Matrix& view, const ::Matrix& world)
{
    const float* p = &proj.M11;
    const float* v = &view.M11;
    const float* w = &world.M11;
    float wv[16];
    for (int r = 0; r < 4; r++)           // row-vector order: (World * View)
        for (int c = 0; c < 4; c++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += w[r * 4 + k] * v[k * 4 + c];
            wv[r * 4 + c] = s;
        }
    for (int i = 0; i < 16; i++) { g_dbgProj[i] = p[i]; g_dbgWV[i] = wv[i]; }
    glMatrixMode(GL_PROJECTION); glLoadMatrixf(p);
    glMatrixMode(GL_MODELVIEW);  glLoadMatrixf(wv);
}

static int g_lastTexId = 0;
static float g_uScale = 1.0f, g_vScale = 1.0f;   // of the bound texture (below 1 for compressed sheets padded to power-of-two sides)
static void bind_texture(::GraphicsDevice* gd, Texture2D* tex)
{
    g_lastTexId = (tex && tex->glTexture) ? (int)tex->glTexture : 0;
    g_uScale = tex ? tex->uScale : 1.0f; g_vScale = tex ? tex->vScale : 1.0f;
    if (!tex || !tex->glTexture) { glDisable(GL_TEXTURE_2D); return; }
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex->glTexture);
    SamplerState* ss = gd ? gd->SamplerStates[0] : nullptr;
    GLint minf = ss ? map_filter(ss->Filter) : GL_LINEAR, wu = ss ? map_wrap(ss->AddressU) : GL_CLAMP_TO_EDGE, wv = ss ? map_wrap(ss->AddressV) : GL_CLAMP_TO_EDGE;
    if (tex->potW) wu = wv = GL_CLAMP_TO_EDGE;   // repeating would run into the padding
    if (tex->glMinF != (uint32_t)minf) { glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minf); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, minf); tex->glMinF = tex->glMagF = (uint32_t)minf; }
    if (tex->glWrapS != (uint32_t)wu) { glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wu); tex->glWrapS = (uint32_t)wu; }
    if (tex->glWrapT != (uint32_t)wv) { glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wv); tex->glWrapT = (uint32_t)wv; }
    // a render target is stored upside down relative to what the game expects: flip v
    glMatrixMode(GL_TEXTURE);
    if (dynamic_cast<RenderTarget2D*>(tex)) {
        const float flip[16] = { 1,0,0,0,  0,-1,0,0,  0,0,1,0,  0,1,0,1 };
        glLoadMatrixf(flip);
    } else glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
}

void EffectPass::Apply()
{
    if (!Owner) return;
    ::GraphicsDevice* gd = Owner->GraphicsDevice;
    if (!gd) return;
    if (auto* be = dynamic_cast<BasicEffect*>(Owner)) {
        load_matrices(be->Projection, be->View, be->World);
        bind_texture(gd, be->TextureEnabled ? be->Texture : nullptr);
        g_effectAlpha = be->Alpha;
        apply_pipeline_state(gd, false, CompareFunction::Always, 0);
    } else if (auto* ae = dynamic_cast<AlphaTestEffect*>(Owner)) {
        load_matrices(ae->Projection, ae->View, ae->World);
        bind_texture(gd, ae->Texture);
        g_effectAlpha = ae->Alpha;
        apply_pipeline_state(gd, true, ae->AlphaFunction, ae->ReferenceAlpha);
    }
    apply_viewport(gd);
    apply_scissor(gd);
}

// ------------------------------------------------------------------------------------------------------------------ drawing
struct GLVert { float x, y, z; uint8_t r, g, b, a; float u, v; };   // 24 bytes
static std::vector<GLVert> g_verts_buf;

static inline uint8_t clamp255(int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }

void GraphicsDevice::DrawUserPrimitivesRaw(PrimitiveType type, const void* vertices, int stride, int kind, int primitiveCount, const int16_t* indices, int numVertices)
{
    if (!vertices || primitiveCount <= 0 || g_targetDead) return;   // r18: g_targetDead = drawing to a render target the GPU could not make
    GLenum mode; int count;
    switch (type) {
        case PrimitiveType::TriangleList:  mode = GL_TRIANGLES;      count = primitiveCount * 3; break;
        case PrimitiveType::TriangleStrip: mode = GL_TRIANGLE_STRIP; count = primitiveCount + 2; break;
        case PrimitiveType::LineList:      mode = GL_LINES;          count = primitiveCount * 2; break;
        case PrimitiveType::LineStrip:     mode = GL_LINE_STRIP;     count = primitiveCount + 1; break;
        default:                           mode = GL_POINTS;         count = primitiveCount; break;
    }
    // vertices that must be converted: all of them for an indexed draw (the indices may reach anywhere up to numVertices)
    int nv = indices ? numVertices : count;
    if (nv <= 0) return;
    if ((int)g_verts_buf.size() < nv) g_verts_buf.resize((size_t)nv);
    const uint8_t* src = (const uint8_t*)vertices;
    const float alphaMul = g_effectAlpha;
    const float uMul = g_uScale, vMul = g_vScale;
    for (int i = 0; i < nv; i++) {
        GLVert& o = g_verts_buf[(size_t)i];
        if (kind == 0) {
            const ::VertexPositionColorTexture* v = (const ::VertexPositionColorTexture*)(src + (size_t)i * stride);
            o.x = v->Position.X; o.y = v->Position.Y; o.z = v->Position.Z;
            o.r = v->Color.R; o.g = v->Color.G; o.b = v->Color.B;
            o.a = clamp255((int)((float)v->Color.A * alphaMul));
            o.u = v->TextureCoordinate.X * uMul; o.v = v->TextureCoordinate.Y * vMul;
        } else if (kind == 2) {
            const ::VertexPositionTexture* v = (const ::VertexPositionTexture*)(src + (size_t)i * stride);
            o.x = v->Position.X; o.y = v->Position.Y; o.z = v->Position.Z;
            o.r = o.g = o.b = 255;
            o.a = clamp255((int)(255.0f * alphaMul));
            o.u = v->TextureCoordinate.X * uMul; o.v = v->TextureCoordinate.Y * vMul;
        } else {
            const ::VertexPositionColor* v = (const ::VertexPositionColor*)(src + (size_t)i * stride);
            o.x = v->Position.X; o.y = v->Position.Y; o.z = v->Position.Z;
            o.r = v->Color.R; o.g = v->Color.G; o.b = v->Color.B;
            o.a = clamp255((int)((float)v->Color.A * alphaMul));
            o.u = o.v = 0;
        }
    }
#ifndef ZUMA_RELEASE
    if (g_drawsTotal < 4 || (g_drawsTotal >= 3000 && g_drawsTotal < 3006)) {   // evidence for "is the geometry on screen?": clip-space position of the first vertices
        fprintf(stderr, "[drawlog] #%u type=%d prim=%d idx=%d kind=%d viewport=%d,%d,%d,%d scissor=%d blend=%d(%d->%d) depth=%d alpha=%.2f tex=%d\n", g_drawsTotal + 1, (int)type, primitiveCount, indices ? 1 : 0, kind,
                g_dbgVp[0], g_dbgVp[1], g_dbgVp[2], g_dbgVp[3], g_dbgScissor, g_lastSnap.blendEnable, g_lastSnap.bSrcC, g_lastSnap.bDstC, g_lastSnap.depthEnable, alphaMul, g_lastTexId);
        fprintf(stderr, "[drawlog]   proj row0=%.5f %.5f %.5f %.5f row1=%.5f %.5f %.5f %.5f row3=%.3f %.3f %.3f %.3f | wv row3=%.3f %.3f %.3f %.3f\n",
                g_dbgProj[0], g_dbgProj[1], g_dbgProj[2], g_dbgProj[3], g_dbgProj[4], g_dbgProj[5], g_dbgProj[6], g_dbgProj[7], g_dbgProj[12], g_dbgProj[13], g_dbgProj[14], g_dbgProj[15], g_dbgWV[12], g_dbgWV[13], g_dbgWV[14], g_dbgWV[15]);
        for (int i = 0; i < nv && i < 4; i++) {
            const GLVert& o = g_verts_buf[(size_t)i];
            float t[4], c[4], in[4] = { o.x, o.y, o.z, 1.0f };
            for (int k = 0; k < 4; k++) { t[k] = 0; for (int j = 0; j < 4; j++) t[k] += in[j] * g_dbgWV[j * 4 + k]; }
            for (int k = 0; k < 4; k++) { c[k] = 0; for (int j = 0; j < 4; j++) c[k] += t[j] * g_dbgProj[j * 4 + k]; }
            fprintf(stderr, "[drawlog]   v%d pos=(%.1f,%.1f,%.1f) rgba=%d,%d,%d,%d uv=(%.3f,%.3f) -> clip x=%.3f y=%.3f z=%.3f w=%.3f ndc=(%.3f,%.3f)\n", i, o.x, o.y, o.z, o.r, o.g, o.b, o.a, o.u, o.v, c[0], c[1], c[2], c[3], c[3] != 0 ? c[0] / c[3] : 0.f, c[3] != 0 ? c[1] / c[3] : 0.f);
        }
        fflush(stderr);
    }
#endif
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(3, GL_FLOAT, sizeof(GLVert), &g_verts_buf[0].x);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(GLVert), &g_verts_buf[0].r);
    glTexCoordPointer(2, GL_FLOAT, sizeof(GLVert), &g_verts_buf[0].u);
    if (indices) glDrawElements(mode, count, GL_UNSIGNED_SHORT, indices);
    else glDrawArrays(mode, 0, count);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    g_draws++; g_drawsTotal++; g_verts += (unsigned)count;
    if (g_drawsTotal == 1) { ZLOG("[gfx] first draw call: type=%d primitives=%d indexed=%d\n", (int)type, primitiveCount, indices ? 1 : 0); fflush(stderr); gl_err("first draw"); }
}

// r17c: raw GL for the snapshot: whole screen, no tests or blending, pixel coordinates with y down. Everything the normal draws depend on is set again by the next
// EffectPass::Apply (matrices, texture, viewport, scissor) or by reset_state_cache (blend, depth, stencil, cull, alpha test).
static void snap_state_2d()
{
    glViewport(0, 0, SCREEN_W, SCREEN_H);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_BLEND); glDisable(GL_ALPHA_TEST); glDisable(GL_CULL_FACE);
    const float proj[16] = { 2.0f / SCREEN_W, 0, 0, 0,  0, -2.0f / SCREEN_H, 0, 0,  0, 0, -1, 0,  -1, 1, 0, 1 };
    const float ident[16] = { 1,0,0,0,  0,1,0,0,  0,0,1,0,  0,0,0,1 };
    glMatrixMode(GL_PROJECTION); glLoadMatrixf(proj);
    glMatrixMode(GL_MODELVIEW);  glLoadMatrixf(ident);
    glMatrixMode(GL_TEXTURE);    glLoadMatrixf(ident);
    glMatrixMode(GL_MODELVIEW);
}
static void snap_quad(const GLVert* q)
{
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(3, GL_FLOAT, sizeof(GLVert), &q[0].x);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(GLVert), &q[0].r);
    glTexCoordPointer(2, GL_FLOAT, sizeof(GLVert), &q[0].u);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
    reset_state_cache();
}

// Which end of a glReadPixels result is the top of the screen? Found once, early (a 3rd present is still the loading screen; the next frame draws over it): a magenta 8x8 square is
// drawn in the top-left corner and looked for in the first and in the last row.
static void snap_calibrate()
{
    g_snapTopFirst = 0;
    snap_state_2d();
    glDisable(GL_TEXTURE_2D);
    GLVert q[4];
    q[0] = { 0.0f, 0.0f, 0.0f, 255, 0, 255, 255, 0.0f, 0.0f };
    q[1] = { 8.0f, 0.0f, 0.0f, 255, 0, 255, 255, 0.0f, 0.0f };
    q[2] = { 0.0f, 8.0f, 0.0f, 255, 0, 255, 255, 0.0f, 0.0f };
    q[3] = { 8.0f, 8.0f, 0.0f, 255, 0, 255, 255, 0.0f, 0.0f };
    snap_quad(q);
    unsigned char a[8 * 4] = {0}, b[8 * 4] = {0};
    glReadPixels(0, 0, 8, 1, GL_RGBA, GL_UNSIGNED_BYTE, a);
    glReadPixels(0, SCREEN_H - 1, 8, 1, GL_RGBA, GL_UNSIGNED_BYTE, b);
    bool inFirst = a[16] > 200 && a[17] < 60 && a[18] > 200, inLast = b[16] > 200 && b[17] < 60 && b[18] > 200;
    if (inFirst && !inLast) g_snapTopFirst = 1;
    ZLOG("[slide] glReadPixels row order: magenta marker in first row=%d last row=%d -> %s\n", inFirst ? 1 : 0, inLast ? 1 : 0, g_snapTopFirst ? "first row is the top" : "first row is the bottom");
    fflush(stderr);
}

// the snapshot of the old page, drawn over the screen yUnits (of a layout theHeight units high) from the top
void bookworm_snapshot_draw(int yUnits, int theHeight)
{
    if (g_snapState != 2 || !g_snapTex || g_target || theHeight < 1) return;
    int y = (int)std::lround((double)yUnits * (double)SCREEN_H / (double)theHeight);
    if (y <= -SCREEN_H || y >= SCREEN_H) return;
    snap_state_2d();
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_snapTex);
    float y0 = (float)y, y1 = (float)(y + SCREEN_H);
    float vTop = g_snapTopFirst == 1 ? 0.0f : 1.0f, vBottom = 1.0f - vTop;
    GLVert q[4];
    q[0] = { 0.0f, y0, 0.0f, 255, 255, 255, 255, 0.0f, vTop };
    q[1] = { (float)SCREEN_W, y0, 0.0f, 255, 255, 255, 255, 1.0f, vTop };
    q[2] = { 0.0f, y1, 0.0f, 255, 255, 255, 255, 0.0f, vBottom };
    q[3] = { (float)SCREEN_W, y1, 0.0f, 255, 255, 255, 255, 1.0f, vBottom };
    snap_quad(q);
    g_lastTexId = (int)g_snapTex;   // the next bind_texture sets it again
}

#else   // ---------------------------------------------------------------- not the Vita: logging stubs (host syntax checks, tests)
void gfx_init() {}
int gfx_pending_jobs() { return 0; }
int g_confirm_presents = 0;
bool bookworm_gpu_confirm(int) { return true; }
int bookworm_confirm_presents() { return 0; }
void gfx_pump_uploads(int) {}
unsigned long long gfx_tex_bytes() { return 0; }
void gfx_set_virtual_size(int, int) {}
void bookworm_snapshot_request() {}
int bookworm_snapshot_state() { return 3; }
void bookworm_snapshot_draw(int, int) {}
void bookworm_snapshot_free() {}
void gfx_log_stats() {}
Texture2D::Texture2D(::GraphicsDevice* gd, int width, int height) : Texture2D(gd, width, height, false, SurfaceFormat::Color) {}
Texture2D::Texture2D(::GraphicsDevice* gd, int width, int height, bool, SurfaceFormat format) { GraphicsDevice = gd; Width = width; Height = height; Format = format; Bounds = Rectangle(0, 0, width, height); }
Texture2D::~Texture2D() {}
void Texture2D::Dispose() { GraphicsResource::Dispose(); }
Texture2D* Texture2D::FromStream(::GraphicsDevice* gd, cs::Stream*) { return new Texture2D(gd, 1, 1); }
void Texture2D::SetFromXnb(SurfaceFormat fmt, int w, int h, const uint8_t*, uint32_t) { Format = fmt; Width = w; Height = h; Bounds = Rectangle(0, 0, w, h); }
void Texture2D::SetDataRaw(const void*, int) {}
void Texture2D::SetPacked(::GraphicsDevice* gd, int width, int height, int potWidth, int potHeight, bool dxt5, uint8_t* blocks, uint32_t) { GraphicsDevice = gd; Width = width; Height = height; Bounds = Rectangle(0, 0, width, height); potW = potWidth; potH = potHeight; packedDxt5 = dxt5; std::free(blocks); }
void Texture2D::GetDataRaw(void*, int) {}
RenderTarget2D::RenderTarget2D(::GraphicsDevice* gd, int width, int height) : Texture2D(gd, width, height) {}
RenderTarget2D::RenderTarget2D(::GraphicsDevice* gd, int width, int height, bool mipmap, SurfaceFormat format, int) : Texture2D(gd, width, height, mipmap, format) {}
void RenderTarget2D::Dispose() { Texture2D::Dispose(); }
void GraphicsDevice::Clear(const ::Color&) {}
void GraphicsDevice::Clear(ClearOptions, const ::Color&, float, int) {}
void GraphicsDevice::SetRenderTarget(RenderTarget2D* t) { CurrentTarget = t; }
void GraphicsDevice::Present() {}
void GraphicsDevice::DrawUserPrimitivesRaw(PrimitiveType, const void*, int, int, int, const int16_t*, int) {}
void EffectPass::Apply() {}
#endif
