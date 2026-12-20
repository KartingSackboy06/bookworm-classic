// xna_content.cpp - XNB content loading (M3) and the Android-asset stand-ins.
//
// XNB v5 envelope (all 640 files of the game are 'm', version 5, flags 0 = uncompressed):
//   'XNB' platform(1) version(1) flags(1) fileSize(4)
//   7bit typeReaderCount; per reader: string name, int32 version
//   7bit sharedResourceCount
//   root object: 7bit typeId (0 = null, else reader index + 1), then the reader's payload
#include "xna_shim.h"
#include "zuma_log.h"
#include "zuma_memtrack.h"
#include "monogame_content.h"
#include "ResourceXmlReader.h"
#include "LevelsXmlReader.h"
#include "ResourceManager.h"   // complete types: ResourceXmlReader.h / LevelsXmlReader.h only forward-declare them
#include "LevelMgr.h"
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <string>
#include <sys/stat.h>
#include <vector>

// ---------------------------------------------------------------------------------------------------- Android stand-ins
static std::string g_dataRoot = "ux0:data/zuma";

const char* xna_data_root() { return g_dataRoot.c_str(); }

void xna_platform_init(const char* dataRoot)
{
    if (dataRoot && *dataRoot) g_dataRoot = dataRoot;
    TitleContainer::SetRoot(cs::String(g_dataRoot.c_str()));
    auto* assets = new AssetManager();
    assets->Root = cs::String(g_dataRoot.c_str());
    auto* res = new Resources();
    res->DisplayMetrics = new ::DisplayMetrics();   // 960 x 544
    auto* ctx = new ::Context();
    ctx->Assets = assets;
    ctx->Resources = res;
    Application::Context = ctx;
}

cs::Array<cs::String>* AssetManager::List(const cs::String& path)
{
    std::string full = Root.str();
    if (!full.empty() && full.back() != '/') full += '/';
    full += path.IsNull() ? "" : xna_map_content_path(path.str());
    std::vector<std::string> names;
    if (DIR* d = opendir(full.c_str())) {
        while (dirent* e = readdir(d)) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            names.push_back(e->d_name);
        }
        closedir(d);
    }
    auto* arr = new cs::Array<cs::String>((int)names.size());
    for (size_t i = 0; i < names.size(); i++) (*arr)[(int)i] = cs::String(names[i]);
    return arr;
}

// ---------------------------------------------------------------------------------------------------- Microsoft ADPCM / PCM
static const int kAdaptTable[16] = { 230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230 };
static const int kCoef1[7] = { 256, 512, 0, 192, 240, 460, 392 };
static const int kCoef2[7] = { 0, -256, 0, 64, 0, -208, -232 };

static int16_t Clamp16(int v) { return (int16_t)(v < -32768 ? -32768 : (v > 32767 ? 32767 : v)); }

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

// ---------------------------------------------------------------------------------------------------- XNB
namespace {
struct XnbFile {
    std::vector<uint8_t> bytes;
    std::vector<std::string> readers;
    size_t pos = 0;

    bool Load(const std::string& path) { return zuma_read_file(path.c_str(), bytes); }
    uint8_t U8() { if (pos >= bytes.size()) cs::Throw("EndOfStreamException: xnb"); return bytes[pos++]; }
    int32_t I32() { uint32_t v = U8(); v |= (uint32_t)U8() << 8; v |= (uint32_t)U8() << 16; v |= (uint32_t)U8() << 24; return (int32_t)v; }
    int32_t Seven() { uint32_t v = 0; int sh = 0; for (;;) { uint8_t b = U8(); v |= (uint32_t)(b & 0x7F) << sh; if (!(b & 0x80)) break; sh += 7; } return (int32_t)v; }
    std::string Str() { int n = Seven(); if (n < 0 || pos + (size_t)n > bytes.size()) cs::Throw("xnb: bad string"); std::string s((const char*)&bytes[pos], (size_t)n); pos += (size_t)n; return s; }
    const uint8_t* Take(size_t n) { if (pos + n > bytes.size()) cs::Throw("EndOfStreamException: xnb data"); const uint8_t* p = &bytes[pos]; pos += n; return p; }
};

bool Has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

cs::Object* ReadTexture(XnbFile& x)
{
    int fmt = x.I32(), w = x.I32(), h = x.I32(), mips = x.I32();
    auto* t = new Texture2D();
    for (int m = 0; m < mips; m++) {
        uint32_t size = (uint32_t)x.I32();
        const uint8_t* p = x.Take(size);
        if (m == 0) {
            SurfaceFormat sf = fmt == 4 ? SurfaceFormat::Dxt1 : fmt == 5 ? SurfaceFormat::Dxt3 : fmt == 6 ? SurfaceFormat::Dxt5 : SurfaceFormat::Color;
            g_zumaTexBytes += size; t->SetFromXnb(sf, w, h, p, size);   // only the first level is used (the game's textures have no mipmaps)
        }
    }
    return t;
}

cs::Object* ReadSound(XnbFile& x)
{
    int fmtSize = x.I32();
    const uint8_t* fmt = x.Take((size_t)fmtSize);
    int dataSize = x.I32();
    const uint8_t* data = x.Take((size_t)dataSize);
    auto* se = new SoundEffect();
    se->loopStart = x.I32();
    se->loopLength = x.I32();
    int ms = x.I32();
    se->Duration = cs::TimeSpan::FromTicks((int64_t)ms * 10000);
    if (se->LoadWave(fmt, fmtSize, data, dataSize)) g_zumaPcmBytes += (unsigned long)se->pcm.size() * 2;
    else std::fprintf(stderr, "[content] unsupported sound format (tag %d)\n", fmtSize >= 2 ? fmt[0] | (fmt[1] << 8) : -1);
    return se;
}

cs::Object* ReadSong(XnbFile& x, size_t end, const std::string& assetDir)
{
    auto* s = new XnaSong();
    std::string name = x.Str();
    s->path = cs::String((assetDir.empty() ? name : assetDir + "/" + name).c_str());
    s->Name = cs::String(name.c_str());
    // duration: int32, possibly written as an object (7bit type id + int32)
    size_t left = end > x.pos ? end - x.pos : 0;
    int ms = 0;
    if (left == 5) { x.Seven(); ms = x.I32(); } else if (left >= 4) ms = x.I32();
    s->Duration = cs::TimeSpan::FromTicks((int64_t)ms * 10000);
    return s;
}

cs::Object* ReadBytes(XnbFile& x)
{
    int n = x.I32();
    const uint8_t* p = x.Take((size_t)n);
    auto* a = new cs::Array<uint8_t>(n);
    if (n > 0) std::memcpy(a->begin(), p, (size_t)n);
    return a;
}
}   // namespace

static int g_loads = 0; static unsigned long g_loadedBytes = 0;
unsigned long g_zumaPcmBytes = 0, g_zumaTexBytes = 0;
cs::Object* ContentManager::ReadObject(const cs::String& assetName)
{
    unsigned t0 = zuma_ms();
    struct Done { unsigned t0; const cs::String& n; ~Done() {
        unsigned dt = zuma_ms() - t0; g_loads++;
        if (dt > 150) ZLOG("[content] slow: %s %u ms\n", n.IsNull() ? "" : n.c_str(), dt);
        if (g_loads % 50 == 0) { ZLOG("[content] %d loaded, %lu KB read, decoded sounds %lu KB, textures (not uploaded yet) %lu KB, t=%ums\n", g_loads, g_loadedBytes / 1024, g_zumaPcmBytes / 1024, g_zumaTexBytes / 1024, zuma_ms()); zuma_mem_report("content"); }
    } } done{t0, assetName};
    std::string name = assetName.IsNull() ? "" : assetName.str();
    for (auto& c : name) if (c == '\\') c = '/';
    while (!name.empty() && name[0] == '/') name.erase(0, 1);
    std::string dir = RootDirectory.IsNull() ? "" : xna_map_content_path(RootDirectory.str());
    std::string path = g_dataRoot + "/" + (dir.empty() ? "" : dir + "/") + name + ".xnb";

    XnbFile x;
    if (!x.Load(path)) { std::fprintf(stderr, "[content] missing %s\n", path.c_str()); cs::Throw("FileNotFoundException: xnb"); }
    if (x.bytes.size() < 10 || x.bytes[0] != 'X' || x.bytes[1] != 'N' || x.bytes[2] != 'B') cs::Throw("ContentLoadException: not an xnb");
    int version = x.bytes[4], flags = x.bytes[5];
    if (version != 5 || (flags & 0xC0)) cs::Throw("ContentLoadException: only uncompressed XNB v5 is supported");
    g_loadedBytes += x.bytes.size();
    x.pos = 10;
    int nReaders = x.Seven();
    for (int i = 0; i < nReaders; i++) { x.readers.push_back(x.Str()); x.I32(); }
    x.Seven();   // shared resources: none in this game's files
    int typeId = x.Seven();
    if (typeId == 0) return nullptr;
    if (typeId > nReaders) cs::Throw("ContentLoadException: bad type id");
    const std::string& rn = x.readers[(size_t)typeId - 1];

    std::string assetDir;
    size_t slash = name.rfind('/');
    if (slash != std::string::npos) assetDir = (dir.empty() ? "" : dir + "/") + name.substr(0, slash);

    if (Has(rn, "Texture2DReader")) return ReadTexture(x);
    if (Has(rn, "SoundEffectReader")) return ReadSound(x);
    if (Has(rn, "SongReader")) return ReadSong(x, x.bytes.size(), assetDir);
    if (Has(rn, "SpriteFontReader")) return new SpriteFont();   // only used for debug text (GameMain.mSpriteFont); glyph data is not read
    if (Has(rn, "ArrayReader") && Has(rn, "Byte")) return ReadBytes(x);
    if (Has(rn, "ResourceXmlReader") || Has(rn, "LevelsXmlReader")) {
        // the game's own readers take a BinaryReader positioned at the payload
        auto* arr = new cs::Array<uint8_t>((int)(x.bytes.size() - x.pos));
        std::memcpy(arr->begin(), &x.bytes[x.pos], x.bytes.size() - x.pos);
        auto* br = new cs::BinaryReader(new cs::MemoryStream(arr));
        if (Has(rn, "ResourceXmlReader")) { ContentTypeReader<ResourceManager*>* r = new ResourceXmlReader(); return r->Read(br, nullptr); }
        ContentTypeReader<LevelMgr*>* r = new LevelsXmlReader();
        return r->Read(br, nullptr);
    }
    std::fprintf(stderr, "[content] unknown type reader '%s' in %s\n", rn.c_str(), path.c_str());
    cs::Throw("ContentLoadException: unknown type reader");
}
