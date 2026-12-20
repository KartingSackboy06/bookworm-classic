// bookworm_music.cpp - streaming Ogg Vorbis music for the Vita (replaces NVorbis / VorbisMusicPlayer).
//
//  game thread : bookworm_music_open/play/stop/pause/resume/volume/is_stopped/close   (called from NativeMusicPlayer via BodyOverrides)
//  decoder thread : opens the .ogg with stb_vorbis (streamed from the file), decodes, resamples to 48 kHz stereo (linear) into a ring
//  mixer thread (vita_audio.cpp) : bookworm_music_mix() adds the ring's frames into the grain being mixed
//
// Without vita/third_party/stb_vorbis.c (BOOKWORM_HAVE_VORBIS undefined) every Open fails and the game runs silent.
#include "xna_shim.h"
#include "zuma_log.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#ifdef BOOKWORM_HAVE_VORBIS
extern "C" {
struct stb_vorbis;
struct stb_vorbis_info { unsigned int sample_rate; int channels; unsigned int setup_memory_required; unsigned int setup_temp_memory_required; unsigned int temp_memory_required; int max_frame_size; };
stb_vorbis* stb_vorbis_open_filename(const char* filename, int* error, const void* alloc_buffer);
stb_vorbis_info stb_vorbis_get_info(stb_vorbis* f);
int stb_vorbis_get_samples_short_interleaved(stb_vorbis* f, int channels, short* buffer, int num_shorts);
int stb_vorbis_seek_start(stb_vorbis* f);
void stb_vorbis_close(stb_vorbis* f);
}
#endif

namespace {

const int kOutRate = 48000;           // must match vita_audio.cpp kRate
const int kRing = 1 << 16;            // frames (1.36 s)
const int kChunk = 2048;              // source frames decoded per step

SceUID g_mutex = -1, g_thread = -1;
volatile bool g_started = false;

struct Locker {
    Locker() { sceKernelLockMutex(g_mutex, 1, NULL); }
    ~Locker() { sceKernelUnlockMutex(g_mutex, 1); }
};

// ---- state shared between threads (under g_mutex) ----
std::vector<std::string> g_paths;     // id -> path ("" once closed)
int16_t* g_ring = nullptr;            // kRing stereo frames
unsigned g_rd = 0, g_wr = 0;          // free-running frame counters
bool g_playing = false;               // a song has been started and not yet ended / stopped
bool g_paused = false;
bool g_eof = false;                   // decoder reached the end (non-looping): drain, then stop
bool g_loop = false;
float g_vol = 1.0f;
int g_serial = 0;                     // bumped by play/stop; the decoder restarts when it changes
std::string g_reqPath;

#ifdef BOOKWORM_HAVE_VORBIS
int DecoderThread(SceSize, void*)
{
    stb_vorbis* v = nullptr;
    int mySerial = -1, channels = 2;
    double step = 1.0, pos = 0.0;
    int16_t carry[2] = {0, 0};
    std::vector<int16_t> src((size_t)kChunk * 2), a((size_t)(kChunk + 1) * 2), out((size_t)(kChunk * 2 + 64) * 2);
    bool decoding = false;
    for (;;) {
        std::string path; bool restart = false, loop = false, wantRun = false, paused = false; unsigned free_ = 0;
        {
            Locker l;
            if (g_serial != mySerial) { mySerial = g_serial; restart = true; path = g_reqPath; }
            wantRun = g_playing && !g_eof;
            loop = g_loop; paused = g_paused;
            free_ = (unsigned)kRing - (g_wr - g_rd);
        }
        if (restart) {
            if (v) { stb_vorbis_close(v); v = nullptr; }
            decoding = false;
            if (!path.empty()) {
                int err = 0;
                v = stb_vorbis_open_filename(path.c_str(), &err, nullptr);
                if (!v) {
                    ZLOG("[music] cannot open %s (stb_vorbis error %d)\n", path.c_str(), err); fflush(stderr);
                    Locker l; if (mySerial == g_serial) { g_eof = true; }      // ends at once: the game moves on
                } else {
                    stb_vorbis_info info = stb_vorbis_get_info(v);
                    channels = info.channels;
                    step = (double)info.sample_rate / (double)kOutRate; pos = 0; carry[0] = carry[1] = 0;
                    decoding = true;
                    ZLOG("[music] %s: %u Hz, %d ch\n", path.c_str(), info.sample_rate, info.channels); fflush(stderr);
                }
            }
            continue;
        }
        if (!decoding || !v || !wantRun || free_ < (unsigned)((double)kChunk / step + 8.0)) {
            sceKernelDelayThread(4000);
            continue;
        }
        int n = stb_vorbis_get_samples_short_interleaved(v, 2, src.data(), kChunk * 2);
        if (n <= 0) {
            if (loop) { stb_vorbis_seek_start(v); continue; }
            Locker l; if (mySerial == g_serial) g_eof = true;
            decoding = false;
            continue;
        }
        // linear resample to 48 kHz; a[0] is the last frame of the previous chunk
        a[0] = carry[0]; a[1] = carry[1];
        std::memcpy(a.data() + 2, src.data(), (size_t)n * 2 * sizeof(int16_t));
        int produced = 0;
        while (pos < (double)n) {
            int i = (int)pos; double f = pos - (double)i;
            int l0 = a[i * 2], r0 = a[i * 2 + 1], l1 = a[i * 2 + 2], r1 = a[i * 2 + 3];
            out[produced * 2] = (int16_t)(l0 + (l1 - l0) * f);
            out[produced * 2 + 1] = (int16_t)(r0 + (r1 - r0) * f);
            produced++; pos += step;
        }
        pos -= (double)n;
        carry[0] = a[n * 2]; carry[1] = a[n * 2 + 1];
        Locker l;
        if (mySerial != g_serial) continue;                      // replaced while decoding: drop it
        for (int i = 0; i < produced; i++) {
            unsigned w = (g_wr + (unsigned)i) % (unsigned)kRing;
            g_ring[w * 2] = out[i * 2]; g_ring[w * 2 + 1] = out[i * 2 + 1];
        }
        g_wr += (unsigned)produced;
    }
    return 0;
}
#endif

void EnsureStarted()
{
    if (g_started) return;
    g_started = true;
    g_mutex = sceKernelCreateMutex("bookworm_music", 0, 0, NULL);
    g_ring = new int16_t[(size_t)kRing * 2];
#ifdef BOOKWORM_HAVE_VORBIS
    g_thread = sceKernelCreateThread("bookworm_music_dec", DecoderThread, 0x90, 256 * 1024, 0, 0, NULL);
    if (g_thread < 0 || sceKernelStartThread(g_thread, 0, NULL) < 0) { ZLOG("[music] cannot start the decoder thread\n"); fflush(stderr); }
#endif
}

}  // namespace

// ---------------------------------------------------------------- called from the game (NativeMusicPlayer)
int bookworm_music_open(const cs::String& thePath)
{
#ifdef BOOKWORM_HAVE_VORBIS
    EnsureStarted();
    std::string p = thePath.c_str();
    FILE* f = std::fopen(p.c_str(), "rb");
    if (!f) { ZLOG("[music] file not found: %s\n", p.c_str()); fflush(stderr); return -1; }
    std::fclose(f);
    Locker l;
    g_paths.push_back(p);
    return (int)g_paths.size() - 1;
#else
    static bool warned = false;
    if (!warned) { warned = true; ZLOG("[music] built without stb_vorbis.c (vita/third_party): music is silent\n"); fflush(stderr); }
    return -1;
#endif
}

void bookworm_music_play(int id, bool loop)
{
    if (!g_started) return;
    Locker l;
    if (id < 0 || id >= (int)g_paths.size() || g_paths[id].empty()) return;
    g_reqPath = g_paths[id]; g_loop = loop; g_serial++;
    g_rd = g_wr = 0; g_eof = false; g_paused = false; g_playing = true;
}

void bookworm_music_stop()
{
    if (!g_started) return;
    Locker l;
    g_reqPath.clear(); g_serial++; g_playing = false; g_eof = false; g_rd = g_wr = 0;
}

void bookworm_music_pause()  { if (!g_started) return; Locker l; g_paused = true; }
void bookworm_music_resume() { if (!g_started) return; Locker l; g_paused = false; }
void bookworm_music_volume(float v) { g_vol = std::max(0.0f, std::min(1.0f, v)); }

bool bookworm_music_is_stopped()
{
    if (!g_started) return true;
    Locker l;
    return !g_playing;
}

void bookworm_music_close(int id)
{
    if (!g_started) return;
    Locker l;
    if (id >= 0 && id < (int)g_paths.size()) g_paths[id].clear();
}

// ---------------------------------------------------------------- called by the mixer thread, once per grain
void bookworm_music_mix(float* mix, int frames)
{
    if (!g_started) return;
    Locker l;
    if (!g_playing || g_paused) return;
    unsigned avail = g_wr - g_rd;
    int n = (int)std::min<unsigned>(avail, (unsigned)frames);
    float vol = g_vol;
    for (int i = 0; i < n; i++) {
        unsigned r = (g_rd + (unsigned)i) % (unsigned)kRing;
        mix[i * 2] += g_ring[r * 2] * vol;
        mix[i * 2 + 1] += g_ring[r * 2 + 1] * vol;
    }
    g_rd += (unsigned)n;
    if (g_eof && g_wr == g_rd) g_playing = false;     // drained: the song is over
}

#else   // host syntax check: no music
int bookworm_music_open(const cs::String&) { return -1; }
void bookworm_music_play(int, bool) {}
void bookworm_music_stop() {}
void bookworm_music_pause() {}
void bookworm_music_resume() {}
void bookworm_music_volume(float) {}
bool bookworm_music_is_stopped() { return true; }
void bookworm_music_close(int) {}
void bookworm_music_mix(float*, int) {}
#endif
