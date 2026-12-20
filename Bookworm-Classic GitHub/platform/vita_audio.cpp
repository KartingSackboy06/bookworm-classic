// vita_audio.cpp - M6 audio: SoundEffect / SoundEffectInstance / MediaPlayer on top of one SceAudioOut port.
//
// Design
//  * One mixer thread owns a MAIN audio port (48 kHz, stereo, 1024-frame grain = 21 ms, the same port type/grain the intro videos use).
//    Every grain it mixes all playing SoundEffectInstances (decoded 16-bit PCM from the .xnb, linear resampling, volume / pan / pitch /
//    looping read live from the instance) plus one streamed MP3 (MediaPlayer), clamps to 16 bit and hands the grain to sceAudioOutOutput.
//  * The game only talks to the XNA-shaped API below; instance State flips to Stopped by itself when a non-looping sound ends
//    (XSoundInstance polls State), MediaPlayer.State likewise, and MediaStateChanged is raised (from audio_update(), main thread) when a song ends.
//  * Music: the whole .mp3 is read into memory by the mixer thread (one file at a time) and decoded frame by frame with minimp3
//    (vita/third_party/minimp3.h, fetched by vita/build.sh). Without that header the game runs silent and logs it.
//  * Everything Vita-specific is under __vita__; the host build only gets state-tracking stand-ins.
#include "zuma_memtrack.h"
#include "zuma_log.h"
#include "xna_shim.h"
#include "bookworm_limiter.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <algorithm>

bool MediaPlayer::GameHasControl = true;
float MediaPlayer::Volume = 1.0f;
bool MediaPlayer::IsRepeating = false;
MediaState MediaPlayer::State = MediaState::Stopped;
MediaQueue* MediaPlayer::Queue = new MediaQueue();
cs::Event<XnaEventHandler> MediaPlayer::MediaStateChanged;
float SoundEffect::MasterVolume = 1.0f;

SoundEffectInstance* SoundEffect::CreateInstance() { auto* i = new SoundEffectInstance(); i->Effect = this; return i; }

#ifdef __vita__
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#if __has_include("minimp3.h")
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#include "minimp3.h"
#define ZUMA_HAVE_MP3 1
#endif

void bookworm_music_mix(float* mix, int frames);   // bookworm_music.cpp (global scope)

namespace {
const int kRate = 48000;
const int kGrain = 1024;
const int kMaxVoices = 32;

SceUID g_mutex = -1, g_thread = -1;
int g_port = -1;
volatile bool g_run = false, g_ready = false;
std::vector<SoundEffectInstance*> g_active;    // playing or paused instances (under g_mutex)
std::vector<SoundEffectInstance*> g_oneShots;  // instances made by SoundEffect::Play, reused once finished

// statistics for the [audio] line
unsigned g_plays = 0, g_stolen = 0, g_peakVoices = 0, g_grains = 0, g_lateGrains = 0, g_musicPlays = 0, g_clipped = 0, g_limited = 0;
float g_limiterGain = 1.0f;   // final-mix peak limiter (bookworm_limiter.h), mixer thread only
unsigned long long g_worstMixUs = 0;

struct Lock {
    Lock() { sceKernelLockMutex(g_mutex, 1, NULL); }
    ~Lock() { sceKernelUnlockMutex(g_mutex, 1); }
};
}

// r17c: a language switch loads the localized clips again; the old PCM is released here (the mixer reads it under the same lock, and an empty clip is skipped)
void SoundEffect::Dispose()
{
    std::vector<int16_t> aGone;
    if (g_ready) { Lock l; pcm.swap(aGone); }
    else pcm.swap(aGone);
}

namespace {

float Pow2(float x) { return std::exp2(x); }

// ---------------------------------------------------------------- music (one stream)
struct Music {
    // request from the game thread (under g_mutex)
    bool reqOpen = false, reqStop = false;
    std::string reqPath;
    int reqSerial = 0;
    // result of the loader thread (under g_mutex)
    bool readyFlag = false, readyOk = false;
    int readySerial = 0;
    std::vector<uint8_t> readyData;
    std::string readyFound;
    unsigned readyMs = 0;
    // stream state (mixer thread only, except where noted)
    bool active = false;                 // a decoded stream is loaded
    bool eof = false;
    std::vector<uint8_t> data;
    size_t off = 0;
    std::vector<int16_t> buf;            // decoded, interleaved stereo
    size_t head = 0;                     // first unread frame in buf
    double frac = 0.0;                   // fractional read position (source frames) relative to head
    int srcRate = 44100;
#ifdef ZUMA_HAVE_MP3
    mp3dec_t dec;
#endif
    std::string name;
};
Music g_music;
volatile int g_songEnded = 0;            // set by the mixer thread, consumed by audio_update()

bool ReadFile(const std::string& path, std::vector<uint8_t>& out) { return zuma_read_file(path.c_str(), out); }

// the song's path as the .xnb names it (e.g. Content/music/MUSIC_TUNE1): the file next to it is the .mp3
bool ResolveSong(const std::string& rel0, std::vector<uint8_t>& out, std::string& found)
{
    std::string rel = rel0;
    for (char& c : rel) if (c == '\\') c = '/';
    std::string root = xna_data_root();
    std::vector<std::string> c;
    c.push_back(root + "/" + rel);
    c.push_back(root + "/" + rel + ".mp3");
    size_t dot = rel.rfind('.'), slash = rel.rfind('/');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) c.push_back(root + "/" + rel.substr(0, dot) + ".mp3");
    if (rel.compare(0, 8, "Content/") != 0) { c.push_back(root + "/Content/" + rel + ".mp3"); c.push_back(root + "/Content/" + rel); }
    for (auto& p : c) if (ReadFile(p, out)) { found = p; return true; }
    return false;
}

#ifdef ZUMA_HAVE_MP3
// decodes one mp3 frame onto the end of m.buf; returns false at the end of the data
bool DecodeFrame(Music& m)
{
    mp3d_sample_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    mp3dec_frame_info_t info;
    for (int guard = 0; guard < 64; guard++) {
        if (m.off >= m.data.size()) return false;
        int n = mp3dec_decode_frame(&m.dec, m.data.data() + m.off, (int)(m.data.size() - m.off), pcm, &info);
        if (info.frame_bytes <= 0) return false;
        m.off += (size_t)info.frame_bytes;
        if (n > 0 && info.channels > 0) {
            m.srcRate = info.hz > 0 ? info.hz : 44100;
            size_t at = m.buf.size();
            m.buf.resize(at + (size_t)n * 2);
            if (info.channels == 1) for (int i = 0; i < n; i++) { m.buf[at + 2 * i] = pcm[i]; m.buf[at + 2 * i + 1] = pcm[i]; }
            else for (int i = 0; i < n; i++) { m.buf[at + 2 * i] = pcm[i * info.channels]; m.buf[at + 2 * i + 1] = pcm[i * info.channels + 1]; }
            return true;
        }
    }
    return true;   // a run of undecodable frames: try again next grain
}
#endif

void MusicClose(Music& m)
{
    m.active = false; m.eof = false;
    std::vector<uint8_t>().swap(m.data);
    std::vector<int16_t>().swap(m.buf);
    m.head = 0; m.frac = 0; m.off = 0;
}

void MusicEnded()
{
    MusicClose(g_music);
    MediaPlayer::State = MediaState::Stopped;
    g_songEnded = 1;
}

// mixes up to `frames` output frames of music into mix (float, interleaved stereo)
void MixMusic(float* mix, int frames)
{
    Music& m = g_music;
    if (!m.active || MediaPlayer::State != MediaState::Playing) return;
#ifdef ZUMA_HAVE_MP3
    double step = (double)m.srcRate / (double)kRate;
    int need = (int)std::ceil(frames * step) + 4;
    for (;;) {
        size_t avail = m.buf.size() / 2 - m.head;
        if ((int)avail >= need) break;
        if (!DecodeFrame(m)) {
            if (MediaPlayer::IsRepeating && m.data.size() > 0) {   // loop: start again from the first frame
                mp3dec_init(&m.dec); m.off = 0;
                if (!DecodeFrame(m)) { m.eof = true; break; }
            } else { m.eof = true; break; }
        }
    }
    float vol = std::max(0.0f, std::min(1.0f, MediaPlayer::Volume));
    size_t avail = m.buf.size() / 2 - m.head;
    const int16_t* p = m.buf.data() + m.head * 2;
    double pos = m.frac;
    int i = 0;
    for (; i < frames; i++) {
        size_t i0 = (size_t)pos;
        if (i0 + 1 >= avail) break;
        float f = (float)(pos - (double)i0);
        float l = p[i0 * 2] + (p[i0 * 2 + 2] - p[i0 * 2]) * f;
        float r = p[i0 * 2 + 1] + (p[i0 * 2 + 3] - p[i0 * 2 + 1]) * f;
        mix[i * 2] += l * vol;
        mix[i * 2 + 1] += r * vol;
        pos += step;
    }
    size_t consumed = (size_t)pos;
    m.head += consumed;
    m.frac = pos - (double)consumed;
    if (m.eof && (m.buf.size() / 2 - m.head) < 2) { MusicEnded(); return; }
    if (m.head > 32768) {   // drop what was played
        m.buf.erase(m.buf.begin(), m.buf.begin() + (long)m.head * 2);
        m.head = 0;
    }
#endif
}

// mixer thread, once per grain: close the current stream when asked, and start the song the loader thread has finished reading
void HandleMusicRequests()
{
    std::vector<uint8_t> data; std::string found, path; bool ok = false, have = false; unsigned ms = 0;
    {
        Lock l;
        if (g_music.reqStop) { g_music.reqStop = false; MusicClose(g_music); }
        if (!g_music.readyFlag) return;
        g_music.readyFlag = false;
        if (g_music.readySerial != g_music.reqSerial) return;      // replaced by a newer request meanwhile
        have = true; ok = g_music.readyOk; found = g_music.readyFound; ms = g_music.readyMs;
        data.swap(g_music.readyData);
        if (ok) {
#ifdef ZUMA_HAVE_MP3
            mp3dec_init(&g_music.dec);
#endif
            g_music.data.swap(data);
            g_music.off = 0; g_music.buf.clear(); g_music.head = 0; g_music.frac = 0; g_music.eof = false;
            g_music.active = true; g_music.name = found;
        } else if (MediaPlayer::State == MediaState::Playing) {
            MusicEnded();   // nothing to play: end it at once so the game does not wait for a song that never finishes
        }
    }
    if (!have) return;
    if (!ok) { std::fprintf(stderr, "[audio] music not played: %s\n", found.c_str()); std::fflush(stderr); return; }
    g_musicPlays++;
    if (g_musicPlays <= 60) {
        ZLOG("[audio] music: %s (%u KB read in %u ms)\n", found.c_str(), (unsigned)(g_music.data.size() / 1024), ms);
        std::fflush(stderr);
    }
}

// loader thread: reads the .mp3 (flash reads of 3-4 MB took over a second) so the mixer never waits for the disk
int LoaderThread(SceSize, void*)
{
    while (g_run) {
        std::string path; int serial = 0; bool take = false;
        {
            Lock l;
            if (g_music.reqOpen) { take = true; g_music.reqOpen = false; path = g_music.reqPath; serial = g_music.reqSerial; }
        }
        if (!take) { sceKernelDelayThread(5000); continue; }
        std::vector<uint8_t> data; std::string found;
        unsigned t0 = (unsigned)(sceKernelGetProcessTimeWide() / 1000);
        bool ok = ResolveSong(path, data, found);
        std::string msg;
#ifndef ZUMA_HAVE_MP3
        if (ok) { ok = false; msg = "this build has no mp3 decoder (vita/third_party/minimp3.h missing): " + path; }
#endif
        if (!ok && msg.empty()) msg = "file not found for '" + path + "' under " + xna_data_root();
        Lock l;
        if (serial == g_music.reqSerial) {
            g_music.readyOk = ok; g_music.readySerial = serial; g_music.readyFound = ok ? found : msg;
            g_music.readyMs = (unsigned)(sceKernelGetProcessTimeWide() / 1000) - t0;
            g_music.readyData.swap(data);
            g_music.readyFlag = true;
        }
    }
    return 0;
}

// ---------------------------------------------------------------- sound effects
void FinishInstance(SoundEffectInstance* in)   // under g_mutex
{
    in->State = SoundState::Stopped;
    in->pos = 0;
    in->inList = false;
}

void MixVoices(float* mix, int frames)
{
    for (size_t k = 0; k < g_active.size();) {
        SoundEffectInstance* in = g_active[k];
        SoundEffect* e = in->Effect;
        if (in->State == SoundState::Paused) { k++; continue; }
        int ch = e ? e->channels : 0;
        int64_t total = (e && ch > 0) ? (int64_t)(e->pcm.size() / (size_t)ch) : 0;
        if (in->State != SoundState::Playing || total < 2) {   // stopped elsewhere, or nothing to play
            FinishInstance(in); g_active.erase(g_active.begin() + (long)k); continue;
        }
        const int16_t* p = e->pcm.data();
        double step = ((double)e->sampleRate / (double)kRate) * (double)Pow2(std::max(-1.0f, std::min(1.0f, in->Pitch)));
        float vol = std::max(0.0f, std::min(4.0f, in->Volume * SoundEffect::MasterVolume));   // above 1 = louder than the file (menu hover); the limiter catches peaks
        float pan = std::max(-1.0f, std::min(1.0f, in->Pan));
        float gl = vol * (pan > 0 ? 1.0f - pan : 1.0f), gr = vol * (pan < 0 ? 1.0f + pan : 1.0f);
        bool loop = in->IsLooped;
        int64_t lb = 0, le = total;
        if (loop && e->loopLength > 0) { lb = std::min<int64_t>(e->loopStart, total - 1); le = std::min<int64_t>(total, lb + e->loopLength); if (le - lb < 2) { lb = 0; le = total; } }
        double pos = in->pos;
        bool done = false;
        for (int i = 0; i < frames; i++) {
            if (pos >= (double)le) {
                if (loop) { pos = (double)lb + std::fmod(pos - (double)le, (double)(le - lb)); }
                else { done = true; break; }
            }
            int64_t i0 = (int64_t)pos;
            int64_t i1 = i0 + 1;
            if (i1 >= le) i1 = loop ? lb : i0;
            float f = (float)(pos - (double)i0);
            float l, r;
            if (ch == 1) { float a = p[i0], b = p[i1]; l = r = a + (b - a) * f; }
            else { float a = p[i0 * 2], b = p[i1 * 2], c = p[i0 * 2 + 1], d = p[i1 * 2 + 1]; l = a + (b - a) * f; r = c + (d - c) * f; }
            mix[i * 2] += l * gl;
            mix[i * 2 + 1] += r * gr;
            pos += step;
        }
        in->pos = pos;
        if (done) { FinishInstance(in); g_active.erase(g_active.begin() + (long)k); continue; }
        k++;
    }
}

int MixerThread(SceSize, void*)
{
    static int16_t out[2][kGrain * 2] __attribute__((aligned(64)));
    static float mix[kGrain * 2];
    int which = 0;
    while (g_run) {
        unsigned long long t0 = sceKernelGetProcessTimeWide();
        HandleMusicRequests();
        std::memset(mix, 0, sizeof mix);
        {
            Lock l;
            if (g_active.size() > g_peakVoices) g_peakVoices = (unsigned)g_active.size();
            MixVoices(mix, kGrain);
            MixMusic(mix, kGrain);
            bookworm_music_mix(mix, kGrain);
        }
        if (bookworm_limit(mix, kGrain, g_limiterGain)) g_limited++;
        int16_t* o = out[which]; which ^= 1;
        for (int i = 0; i < kGrain * 2; i++) {
            float v = mix[i];
            if (v > 32767.0f) { v = 32767.0f; g_clipped++; } else if (v < -32768.0f) { v = -32768.0f; g_clipped++; }
            o[i] = (int16_t)v;
        }
        unsigned long long us = sceKernelGetProcessTimeWide() - t0;
        if (us > g_worstMixUs) g_worstMixUs = us;
        g_grains++;
        if (us > 15000) g_lateGrains++;
        sceAudioOutOutput(g_port, o);   // blocks until the previous grain has been played
    }
    return 0;
}
}   // namespace

void audio_init()
{
    if (g_ready) return;
    g_mutex = sceKernelCreateMutex("zuma_audio", 0, 0, NULL);
    g_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, kGrain, kRate, SCE_AUDIO_OUT_MODE_STEREO);
    ZLOG("[audio] sceAudioOutOpenPort(MAIN, %d, %d Hz, stereo) = 0x%08x, mutex=0x%08x\n", kGrain, kRate, (unsigned)g_port, (unsigned)g_mutex);
    if (g_port < 0 || g_mutex < 0) { std::fprintf(stderr, "[audio] no audio output - the game will be silent\n"); std::fflush(stderr); return; }
    int vol[2] = { SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB };
    sceAudioOutSetVolume(g_port, (SceAudioOutChannelFlag)(SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH), vol);
    g_run = true;
    g_thread = sceKernelCreateThread("zuma_audio", MixerThread, 0x70, 256 * 1024, 0, 0, NULL);
    if (g_thread < 0 || sceKernelStartThread(g_thread, 0, NULL) < 0) { std::fprintf(stderr, "[audio] cannot start the mixer thread (0x%08x)\n", (unsigned)g_thread); g_run = false; std::fflush(stderr); return; }
    SceUID loader = sceKernelCreateThread("zuma_music_load", LoaderThread, 0x90, 64 * 1024, 0, 0, NULL);
    if (loader < 0 || sceKernelStartThread(loader, 0, NULL) < 0) std::fprintf(stderr, "[audio] cannot start the music loader thread (0x%08x)\n", (unsigned)loader);
    g_ready = true;
#ifdef ZUMA_HAVE_MP3
    ZLOG("[audio] ready: mixer thread running, mp3 decoder built in\n");
#else
    std::fprintf(stderr, "[audio] ready: mixer thread running, NO mp3 decoder (music is silent; put minimp3.h in vita/third_party and rebuild)\n");
#endif
    std::fflush(stderr);
}

void audio_update()
{
    if (g_songEnded) {
        g_songEnded = 0;
        MediaPlayer::MediaStateChanged((cs::Object*)nullptr, (cs::EventArgs*)cs::EventArgs::Empty);
    }
}

void audio_log_stats()
{
    unsigned active; { if (!g_ready) return; Lock l; active = (unsigned)g_active.size(); }
    ZLOG("[audio] voices now=%u peak=%u plays=%u stolen=%u | music plays=%u state=%d | mix grains=%u late(>15ms)=%u worst=%llu us clipped=%u limited=%u\n",
                 active, g_peakVoices, g_plays, g_stolen, g_musicPlays, (int)MediaPlayer::State, g_grains, g_lateGrains, g_worstMixUs, g_clipped, g_limited);
    std::fflush(stderr);
    g_peakVoices = 0; g_worstMixUs = 0;
}

void SoundEffectInstance::Play()
{
    if (!g_ready) { State = SoundState::Stopped; return; }
    unsigned play;
    {
        Lock l;
        if (State == SoundState::Paused && inList) { State = SoundState::Playing; return; }
        if (!Effect || Effect->pcm.size() < 2) { State = SoundState::Stopped; return; }   // not decodable: nothing to wait for
        pos = 0;
        State = SoundState::Playing;
        if (!inList) {
            if ((int)g_active.size() >= kMaxVoices) { FinishInstance(g_active.front()); g_active.erase(g_active.begin()); g_stolen++; }
            g_active.push_back(this);
            inList = true;
        }
        play = ++g_plays;
    }
    // debug builds: the first plays with their volumes (logged outside the lock so the mixer never waits on the card)
    if (play <= 80 && Effect->channels > 0 && Effect->sampleRate > 0)
        ZLOG("[sfx] play %u: %.2f s sound, volume %.2f x master %.2f, pitch %+.2f\n", play,
             (double)(Effect->pcm.size() / (size_t)Effect->channels) / (double)Effect->sampleRate, Volume, SoundEffect::MasterVolume, Pitch);
}
void SoundEffectInstance::Stop()
{
    if (!g_ready) { State = SoundState::Stopped; return; }
    Lock l;
    if (inList) g_active.erase(std::remove(g_active.begin(), g_active.end(), this), g_active.end());
    FinishInstance(this);
}
void SoundEffectInstance::Pause() { if (!g_ready) return; Lock l; if (State == SoundState::Playing) State = SoundState::Paused; }
void SoundEffectInstance::Resume() { if (!g_ready) return; Lock l; if (State == SoundState::Paused) State = SoundState::Playing; }
// r17d: a clip's instance is made per play (XNASoundManager.GetSoundInstance) and released through here; it was never freed (16,000 of them live after 30 minutes). Stop() has taken it
// out of the mixer's list under the lock, and XNASoundInstance.Release drops its pointer right after, so it is deleted here. The reusable one-shots of SoundEffect::Play are never disposed.
void SoundEffectInstance::Dispose() { Stop(); IsDisposed = true; if (!OneShot) delete this; }

bool SoundEffect::Play(float volume, float pitch, float pan)
{
    if (!g_ready || pcm.size() < 2) return false;
    SoundEffectInstance* in = nullptr;
    {
        Lock l;
        for (auto* c : g_oneShots) if (!c->inList) { in = c; break; }   // a finished one-shot is reused, so this does not grow
    }
    if (!in) { in = CreateInstance(); in->OneShot = true; g_oneShots.push_back(in); }
    in->Effect = this; in->Volume = volume; in->Pitch = pitch; in->Pan = pan; in->IsLooped = false;
    in->Play();
    return true;
}

void MediaPlayer::Play(XnaSong* song)
{
    Queue->ActiveSong = song;
    State = MediaState::Playing;
    if (!g_ready || !song) return;
    Lock l;
    g_music.reqPath = song->path.IsNull() ? std::string() : std::string(song->path.str());
    g_music.reqOpen = true; g_music.reqStop = true; g_music.reqSerial++;   // the old song stops now, the new one starts when the loader has read it
}
void MediaPlayer::Stop()
{
    State = MediaState::Stopped;
    if (!g_ready) return;
    Lock l;
    g_music.reqStop = true; g_music.reqOpen = false; g_music.reqSerial++;
}
void MediaPlayer::Pause() { if (State == MediaState::Playing) State = MediaState::Paused; }
void MediaPlayer::Resume() { if (State == MediaState::Paused) State = MediaState::Playing; }

#else   // ------------------------------------------------------------------------------------------ host stand-ins (no sound)
void audio_init() {}
void audio_update() {}
void audio_log_stats() {}
void SoundEffectInstance::Play() { State = SoundState::Playing; }
void SoundEffectInstance::Stop() { State = SoundState::Stopped; }
void SoundEffectInstance::Pause() { if (State == SoundState::Playing) State = SoundState::Paused; }
void SoundEffectInstance::Resume() { if (State == SoundState::Paused) State = SoundState::Playing; }
void SoundEffectInstance::Dispose() { State = SoundState::Stopped; IsDisposed = true; if (!OneShot) delete this; }
bool SoundEffect::Play(float, float, float) { return true; }
void SoundEffect::Dispose() { std::vector<int16_t>().swap(pcm); }
void MediaPlayer::Play(XnaSong* song) { Queue->ActiveSong = song; State = MediaState::Playing; }
void MediaPlayer::Stop() { State = MediaState::Stopped; }
void MediaPlayer::Pause() { if (State == MediaState::Playing) State = MediaState::Paused; }
void MediaPlayer::Resume() { if (State == MediaState::Paused) State = MediaState::Playing; }
#endif
