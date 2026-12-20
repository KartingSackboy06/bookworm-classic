// xna_shim.cpp - implementation of xna_shim.h.  v0.1: logging stubs, so the whole game links and the missing pieces are listed in the log.
// Real vitaGL / SceAudio / SceCtrl / SceTouch code replaces the XNA_UNIMPLEMENTED() calls milestone by milestone (M3 content, M5 graphics, M6 input and audio).
#include "xna_shim.h"
#include "zuma_log.h"
#include <cstdio>
#include "zuma_memtrack.h"
#ifdef __vita__
#include <psp2/ctrl.h>
#include <psp2/kernel/threadmgr.h>
#endif
#include <set>
#include <string>

void xna_unimplemented(const char* what)
{
    // keyed by the literal's address: no allocation on the hot path (this is called for every draw call until M5)
    static std::set<const char*> seen;
    if (seen.insert(what).second) fprintf(stderr, "[xna_shim] unimplemented: %s\n", what);
}

static volatile int g_enumLock = 0;
static std::vector<Enumerator*> g_enumPool;
Enumerator* Enumerator::Acquire(EffectPassCollection* c)
{
    Enumerator* e = nullptr;
    while (__atomic_test_and_set(&g_enumLock, __ATOMIC_ACQUIRE)) {}
    if (!g_enumPool.empty()) { e = g_enumPool.back(); g_enumPool.pop_back(); }
    __atomic_clear(&g_enumLock, __ATOMIC_RELEASE);
    if (!e) e = new Enumerator();
    e->coll = c; e->index = -1; e->Current = nullptr; e->inUse = true;
    return e;
}
void Enumerator::Dispose()
{
    if (!inUse) return;
    inUse = false; coll = nullptr; Current = nullptr;
    while (__atomic_test_and_set(&g_enumLock, __ATOMIC_ACQUIRE)) {}
    g_enumPool.push_back(this);
    __atomic_clear(&g_enumLock, __ATOMIC_RELEASE);
}

// ---- static state objects --------------------------------------------------------------------------------------------
static BlendState* MakeBlend(Blend src, Blend dst)
{
    auto* b = new BlendState();
    b->ColorSourceBlend = b->AlphaSourceBlend = src;
    b->ColorDestinationBlend = b->AlphaDestinationBlend = dst;
    return b;
}
BlendState* BlendState::Opaque = MakeBlend(Blend::One, Blend::Zero);
BlendState* BlendState::AlphaBlend = MakeBlend(Blend::One, Blend::InverseSourceAlpha);
BlendState* BlendState::Additive = MakeBlend(Blend::SourceAlpha, Blend::One);
BlendState* BlendState::NonPremultiplied = MakeBlend(Blend::SourceAlpha, Blend::InverseSourceAlpha);

static SamplerState* MakeSampler(TextureFilter f, TextureAddressMode m)
{
    auto* s = new SamplerState();
    s->Filter = f; s->AddressU = s->AddressV = m;
    return s;
}
SamplerState* SamplerState::LinearClamp = MakeSampler(TextureFilter::Linear, TextureAddressMode::Clamp);
SamplerState* SamplerState::LinearWrap = MakeSampler(TextureFilter::Linear, TextureAddressMode::Wrap);
SamplerState* SamplerState::PointClamp = MakeSampler(TextureFilter::Point, TextureAddressMode::Clamp);
SamplerState* SamplerState::PointWrap = MakeSampler(TextureFilter::Point, TextureAddressMode::Wrap);

DepthStencilState* DepthStencilState::Default = new DepthStencilState();
DepthStencilState* DepthStencilState::None = [] { auto* d = new DepthStencilState(); d->DepthBufferEnable = false; d->DepthBufferWriteEnable = false; return d; }();

static RasterizerState* MakeRaster(CullMode c) { auto* r = new RasterizerState(); r->CullMode = c; return r; }
RasterizerState* RasterizerState::CullNone = MakeRaster(CullMode::None);
RasterizerState* RasterizerState::CullClockwise = MakeRaster(CullMode::CullClockwiseFace);
RasterizerState* RasterizerState::CullCounterClockwise = MakeRaster(CullMode::CullCounterClockwiseFace);

// ---- textures, render targets, device drawing, effects: platform/vita_gfx.cpp (vitaGL) -----------------------------------
GraphicsDevice::GraphicsDevice()
{
    BlendState = BlendState::AlphaBlend;   // ::BlendState (static) - the member of the same name is not in scope in a ctor initializer
    DepthStencilState = DepthStencilState::Default;
    RasterizerState = RasterizerState::CullNone;
}

static ::GraphicsDeviceManager* g_gdm = nullptr;   // the game's one manager (for the DeviceCreated event)

GraphicsDeviceManager::GraphicsDeviceManager(Game* game)
{
    g_gdm = this;
    gfx_init();
    GraphicsDevice = new ::GraphicsDevice();
    GraphicsDevice->PresentationParameters->BackBufferWidth = 960;    // the real screen; the game letterboxes into it itself (GameMain.UpdateDisplayRect)
    GraphicsDevice->PresentationParameters->BackBufferHeight = 544;
    GraphicsDevice->Viewport.X = 0; GraphicsDevice->Viewport.Y = 0; GraphicsDevice->Viewport.Width = 960; GraphicsDevice->Viewport.Height = 544;
    GraphicsDevice->Viewport.MinDepth = 0.0f; GraphicsDevice->Viewport.MaxDepth = 1.0f;
    if (game) game->GraphicsDevice = GraphicsDevice;
}
void GraphicsDeviceManager::ApplyChanges()
{
    // Preferred size = the "screen" size the game's own viewport maths is written against (800x480 at first, then 960x544 after WindowResize).
    // vita_gfx.cpp maps it onto the 960x544 display, so a stale 800x480 still shows up undistorted (centred, with black bars).
    gfx_set_virtual_size(PreferredBackBufferWidth, PreferredBackBufferHeight);
}

void SpriteBatch::BeginRaw(SpriteSortMode, BlendState*) {}   // the game draws through PrimitiveBatch; a deferred SpriteBatch with no sprites touches nothing
void SpriteBatch::EndRaw() {}

// ---- game --------------------------------------------------------------------------------------------------------
Game::Game() { Content = new ContentManager(); }
void Game::Initialize() { if (!contentLoaded) { contentLoaded = true; LoadContent(); } }
void Game::Exit() { ExitRequested = true; }
static void RunLog(const char* what) { ZLOG("[run] %s\n", what); }
static Game* g_runGame = nullptr;
static bool g_inLoop = false;

// The translated Thread runs the game's loading thread synchronously inside Update, so no frame would be drawn until every resource is loaded.
// The loader calls xna_pump_frame() between images: draw the game's current screen (the loading screen) at most every 100 ms.
// Draw/Present run on the same (GL) thread, so this is safe for vitaGL; a guard stops re-entry and 3 exceptions switch the pump off.
void Game::PumpFrame()
{
    static bool busy = false;
    static int fails = 0;
    static unsigned long long last = 0;
    static ::GameTime* gt = nullptr;
    if (busy || fails >= 3 || !g_inLoop || !GraphicsDevice) return;
    unsigned long long now = zuma_us();
    if (last && now - last < 100000) return;
    last = now;
    busy = true;
    try {
        if (!gt) gt = new ::GameTime();
        Draw(gt);
        GraphicsDevice->Present();
    } catch (cs::Exception& e) {
        fails++;
        fprintf(stderr, "[pump] exception while drawing during load (#%d): %s\n", fails, e.Message_.IsNull() ? "(none)" : e.Message_.c_str());
        fflush(stderr);
    }
    busy = false;
}
void xna_pump_frame() { if (g_runGame) g_runGame->PumpFrame(); }

void Game::Run()
{
    g_runGame = this;
    // M4 first-boot loop: Initialize -> (LoadContent) -> Update/Draw at 60 Hz. Nothing is drawn until M5 (vitaGL).
    audio_init();   // mixer thread + SceAudio port (vita_audio.cpp); the intro videos have released theirs by now
    try {
        zuma_set_phase("Initialize");
        RunLog("Initialize");
        if (g_gdm) g_gdm->DeviceCreated(this, (cs::EventArgs*)nullptr);   // the game sets render-target usage / present interval here (no-ops on the Vita)
        Initialize();
        if (!contentLoaded) { contentLoaded = true; RunLog("LoadContent"); LoadContent(); }
        RunLog("Initialize + LoadContent done");
#ifndef ZUMA_RELEASE
        zuma_mem_report("after Initialize");
#endif
    } catch (cs::Exception& e) {
        fprintf(stderr, "[run] exception during startup: %s\n", e.Message_.IsNull() ? "(none)" : e.Message_.c_str());
        fflush(stderr);
        return;
    }
#ifdef __vita__
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
#endif
    int failedInARow = 0, failedTotal = 0;   // frames that threw (see the catch below)
    ::GameTime* gt = new ::GameTime();
    long long total = 0;                       // 100 ns ticks
    long long accum = 0;                       // real time not yet consumed by Update steps
    unsigned long long g_updates = 0;
    int frame = 0;
    unsigned long long last = zuma_us(), statStart = last;
    zuma_set_phase("loop");
    g_inLoop = true;
    // per-frame timing, reported every 300 frames: where the time goes (game Update / game Draw / swap = GPU + vsync wait) and how many frames were long
    unsigned long long tUpd = 0, tDraw = 0, tSwap = 0, tAud = 0, wUpd = 0, wDraw = 0, wSwap = 0, wFrame = 0;
    int nOver20 = 0, nOver25 = 0, nOver34 = 0, nOver50 = 0;
    while (!ExitRequested) {
        unsigned long long frameStart = zuma_us();
        // XNA fixed time step: the game asks for TargetElapsedTime = 10 ms (Main.cs), i.e. 100 logic updates a second, independent of the 60 Hz
        // screen. Real time is accumulated and Update() runs once per full step (1 or 2 times per 16.7 ms frame), each with
        // ElapsedGameTime = the step. Running one Update per frame made the game play at 60% speed.
        long long dt = (long long)(frameStart - last); last = frameStart;
        if (dt < 0) dt = 0; else if (dt > 100000) dt = 16667;   // r44: a long stall (a screen loading, suspend) counts as one normal frame; 6 catch-up updates in a row used up the whole 7-update swipe before it was ever drawn   // a long stall (loading hitch, suspend) must not trigger a burst of catch-up updates
        long long target = TargetElapsedTime.ticks > 10000 ? TargetElapsedTime.ticks : 166666;
        accum += dt * 10;
        try {
            unsigned long long t0 = zuma_us();
            audio_update();     // fires MediaStateChanged when a song ended (vita_audio.cpp)
            gfx_poll_input();   // front touch -> TouchPanel, buttons -> GamePad (vita_input.cpp)
            if (frame < 3) RunLog("Update");
            unsigned long long t1 = zuma_us();
            if (!IsFixedTimeStep) {
                total += accum; gt->ElapsedGameTime = cs::TimeSpan::FromTicks(accum); gt->TotalGameTime = cs::TimeSpan::FromTicks(total); accum = 0;
                Update(gt);
            } else {
                int ups = 0;
                while (accum >= target && ups < 6) {
                    accum -= target; total += target;
                    gt->ElapsedGameTime = cs::TimeSpan::FromTicks(target);
                    gt->TotalGameTime = cs::TimeSpan::FromTicks(total);
                    if (ups > 0) gfx_input_repeat();   // same touch sample again: a new press / release must be seen by one update only
                    Update(gt);
                    ups++;
                }
                if (accum >= target) accum %= target;   // could not keep up: drop the backlog instead of spiralling
                g_updates += ups;
            }
            unsigned long long t2 = zuma_us();
            if (frame < 3) RunLog("Draw");
            Draw(gt);
            unsigned long long t3 = zuma_us();
            if (GraphicsDevice) GraphicsDevice->Present();
            unsigned long long t4 = zuma_us();
            tAud += t1 - t0; tUpd += t2 - t1; tDraw += t3 - t2; tSwap += t4 - t3;
            if (t2 - t1 > wUpd) wUpd = t2 - t1;
            if (t3 - t2 > wDraw) wDraw = t3 - t2;
            if (t4 - t3 > wSwap) wSwap = t4 - t3;
            unsigned long long ft = t4 - t0;
            if (ft > wFrame) wFrame = ft;
            if (ft > 50000) ZLOG("[hitch] frame %d t=%ums took %.1f ms: update %.1f draw %.1f swap %.1f\n", frame, zuma_ms(), ft / 1000.0, (t2 - t1) / 1000.0, (t3 - t2) / 1000.0, (t4 - t3) / 1000.0);
            if (ft > 20000) nOver20++;
            if (ft > 25000) nOver25++;
            if (ft > 34000) nOver34++;
            if (ft > 50000) nOver50++;
        } catch (cs::Exception& e) {
            // log it and keep going: one bad frame should not end the session (the game catches many of these itself in C#).
            // Give up after 50 failures in a row so a permanently broken state cannot spin forever.
            failedTotal++;
            if (failedTotal <= 40) { fprintf(stderr, "[run] exception in frame %d: %s (#%d, %d in a row)\n", frame, e.Message_.IsNull() ? "(none)" : e.Message_.c_str(), failedTotal, failedInARow + 1); fflush(stderr); }
            if (++failedInARow >= 50) { fprintf(stderr, "[run] 50 failed frames in a row, stopping\n"); fflush(stderr); break; }
            frame++; zuma_set_frame(frame);
            continue;
        }
        failedInARow = 0;
        if (frame < 3) ZLOG("[run] frame %d t=%ums\n", frame, zuma_ms());
        frame++;
        zuma_set_frame(frame);
#ifndef ZUMA_RELEASE   // debug build only: the 300-frame report (frame times, game state, graphics, audio, heap). Costs several file writes.
        if (frame % 300 == 0) {
            unsigned long long now = zuma_us();
            fprintf(stderr, "[stats] frame %d: 300 frames in %llu ms = %.1f fps, %llu logic updates = %.1f updates/s (the game wants %.1f)\n", frame, (now - statStart) / 1000, 300.0 * 1e6 / (double)(now - statStart), g_updates, g_updates * 1e6 / (double)(now - statStart), 1e7 / (double)target);
            g_updates = 0;
            statStart = now;
            fprintf(stderr, "[frame] avg ms: audio+input %.2f update %.2f draw(CPU) %.2f swap(GPU+vsync) %.2f | worst ms: update %.1f draw %.1f swap %.1f frame %.1f | frames >20ms:%d >25ms:%d >34ms:%d >50ms:%d\n",
                    tAud / 300000.0, tUpd / 300000.0, tDraw / 300000.0, tSwap / 300000.0, wUpd / 1000.0, wDraw / 1000.0, wSwap / 1000.0, wFrame / 1000.0, nOver20, nOver25, nOver34, nOver50);
            tUpd = tDraw = tSwap = tAud = wUpd = wDraw = wSwap = wFrame = 0; nOver20 = nOver25 = nOver34 = nOver50 = 0;
            zuma_log_game_state();
            gfx_log_stats();
            audio_log_stats();
            zuma_mem_report("frame");
            fprintf(stderr, "[frame] stats block took %.2f ms (was ~600-1700 ms with per-line card writes)\n", (zuma_us() - now) / 1000.0);
        }
#endif
        // no sleep here: vglSwapBuffers (Present) already waits for vsync, and sleeping on top of that made every slow frame cost two refreshes
    }
    g_inLoop = false;
    RunLog("loop ended");
    try { Exiting(this, new ::ExitingEventArgs()); } catch (cs::Exception& e) { fprintf(stderr, "[run] exception in Exiting: %s\n", e.Message_.IsNull() ? "(none)" : e.Message_.c_str()); }   // the game saves here
}

// ---- audio: MediaPlayer / SoundEffect / SoundEffectInstance live in vita_audio.cpp ----

::Context* Application::Context = nullptr;
::GraphicsAdapter* GraphicsAdapter::DefaultAdapter = new ::GraphicsAdapter();   // Main.ToggleFullscreen reads CurrentDisplayMode (960x544)
