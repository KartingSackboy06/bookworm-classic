// bookworm_platform.cpp - small platform pieces the Bookworm build needs in place of Zuma's xna_content.cpp / vita_gamestate.cpp:
// SoundEffect.FromStream (WAV), ContentManager::ReadObject (unused: the game loads through ContentFS), xna_platform_init, log hooks.
#include "xna_shim.h"
#include "zuma_log.h"
#include "zuma_memtrack.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <string>
#include <vector>

static std::string g_dataRoot;
const char* xna_data_root() { return g_dataRoot.c_str(); }
void xna_platform_init(const char* dataRoot) { g_dataRoot = dataRoot ? dataRoot : ""; }
void zuma_log_game_state() {}

// Bookworm loads everything through ContentFS/ContentSource (no .xnb files), so the XNB content manager is not used.
cs::Object* ContentManager::ReadObject(const cs::String& assetName)
{
    cs::Throw(("ContentManager.Load is not supported (no XNB content): " + assetName.str()).c_str());
    return nullptr;
}

static const int kAdaptTable[16] = { 230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230 };
static const int kCoef1[7] = { 256, 512, 0, 192, 240, 460, 392 };
static const int kCoef2[7] = { 0, -256, 0, 64, 0, -208, -232 };

static int16_t Clamp16(int v) { return (int16_t)(v < -32768 ? -32768 : (v > 32767 ? 32767 : v)); }

// ---- WAV (RIFF) -> SoundEffect. Same decoder as the Zuma .xnb path (PCM 8/16-bit, Microsoft ADPCM); Bookworm's 101 sounds are all PCM 16-bit.
bool SoundEffect::LoadWave(const uint8_t* fmt, int fmtSize, const uint8_t* data, int dataSize)
{
    if (fmtSize < 16) return false;
    auto u16 = [&](int o) { return (int)(fmt[o] | (fmt[o + 1] << 8)); };
    auto u32 = [&](int o) { return (int)(fmt[o] | (fmt[o + 1] << 8) | (fmt[o + 2] << 16) | ((unsigned)fmt[o + 3] << 24)); };
    int tag = u16(0);
    channels = u16(2);
    sampleRate = u32(4);
    int blockAlign = u16(12), bits = u16(14);
    pcm.clear();
    if (channels < 1 || channels > 2) return false;
    if (tag == 1 && bits == 16) {
        pcm.resize(dataSize / 2);
        std::memcpy(pcm.data(), data, pcm.size() * 2);
        return true;
    }
    if (tag == 1 && bits == 8) {
        pcm.resize(dataSize);
        for (int i = 0; i < dataSize; i++) pcm[i] = (int16_t)((data[i] - 128) << 8);
        return true;
    }
    if (tag == 2 && fmtSize >= 22) {   // Microsoft ADPCM: header + coefficient table (the game's sounds are 4-bit, mono, block 70)
        int samplesPerBlock = u16(18), nCoef = u16(20);
        if (nCoef > 7 || fmtSize < 22 + nCoef * 4) return false;
        int c1[7], c2[7];
        for (int i = 0; i < nCoef; i++) { c1[i] = (int16_t)u16(22 + i * 4); c2[i] = (int16_t)u16(24 + i * 4); }
        if (blockAlign <= 0 || samplesPerBlock <= 0) return false;
        int blocks = dataSize / blockAlign;
        pcm.reserve((size_t)blocks * samplesPerBlock * channels);
        for (int b = 0; b < blocks; b++) {
            const uint8_t* p = data + (size_t)b * blockAlign;
            int pred[2], delta[2], s1[2], s2[2];
            int o = 0;
            for (int c = 0; c < channels; c++) pred[c] = p[o++];
            for (int c = 0; c < channels; c++) { delta[c] = (int16_t)(p[o] | (p[o + 1] << 8)); o += 2; }
            for (int c = 0; c < channels; c++) { s1[c] = (int16_t)(p[o] | (p[o + 1] << 8)); o += 2; }
            for (int c = 0; c < channels; c++) { s2[c] = (int16_t)(p[o] | (p[o + 1] << 8)); o += 2; }
            for (int c = 0; c < channels; c++) if (pred[c] >= nCoef) pred[c] = 0;
            for (int c = 0; c < channels; c++) pcm.push_back((int16_t)s2[c]);   // the two header samples come first, oldest first
            for (int c = 0; c < channels; c++) pcm.push_back((int16_t)s1[c]);
            int total = (blockAlign - o) * 2;                                   // nibbles left; they alternate channels when stereo
            for (int n = 0; n < total; n++) {
                int c = n % channels;
                if (n / channels + 2 >= samplesPerBlock) break;   // the two header samples are already counted
                uint8_t byte = p[o + n / 2];
                int nib = (n & 1) ? (byte & 0x0F) : (byte >> 4);
                int sn = nib >= 8 ? nib - 16 : nib;
                int predicted = (s1[c] * c1[pred[c]] + s2[c] * c2[pred[c]]) >> 8;
                int v = predicted + sn * delta[c];
                int16_t out = Clamp16(v);
                s2[c] = s1[c]; s1[c] = out;
                delta[c] = (kAdaptTable[nib] * delta[c]) >> 8;
                if (delta[c] < 16) delta[c] = 16;
                pcm.push_back(out);
            }
        }
        return !pcm.empty();
    }
    return false;
}

SoundEffect* SoundEffect::FromStream(cs::Stream* stream)
{
    if (!stream) cs::Throw("ArgumentNullException: stream");
    std::vector<uint8_t> buf;
    int64_t len = stream->Length();
    if (len > 0) buf.reserve((size_t)len);
    uint8_t tmp[16384];
    for (;;) { int n = stream->ReadRaw(tmp, (int32_t)sizeof tmp); if (n <= 0) break; buf.insert(buf.end(), tmp, tmp + n); }
    auto u32 = [&](size_t o) { return (uint32_t)(buf[o] | (buf[o + 1] << 8) | (buf[o + 2] << 16) | ((uint32_t)buf[o + 3] << 24)); };
    if (buf.size() < 12 || std::memcmp(buf.data(), "RIFF", 4) != 0 || std::memcmp(buf.data() + 8, "WAVE", 4) != 0) cs::Throw("InvalidDataException: not a WAV file");
    const uint8_t* fmt = nullptr; int fmtSize = 0; const uint8_t* data = nullptr; int dataSize = 0;
    size_t p = 12;
    while (p + 8 <= buf.size()) {
        uint32_t sz = u32(p + 4);
        size_t body = p + 8;
        if (body + sz > buf.size()) sz = (uint32_t)(buf.size() - body);
        if (std::memcmp(buf.data() + p, "fmt ", 4) == 0) { fmt = buf.data() + body; fmtSize = (int)sz; }
        else if (std::memcmp(buf.data() + p, "data", 4) == 0) { data = buf.data() + body; dataSize = (int)sz; }
        p = body + sz + (sz & 1);
    }
    auto* se = new SoundEffect();
    if (!fmt || !data || !se->LoadWave(fmt, fmtSize, data, dataSize)) cs::Throw("InvalidDataException: unsupported WAV format");
    se->Duration = cs::TimeSpan::FromSeconds((double)se->pcm.size() / (double)(se->channels * se->sampleRate));
    return se;
}
