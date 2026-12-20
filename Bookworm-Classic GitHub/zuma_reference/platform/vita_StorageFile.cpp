// vita_StorageFile.cpp - the static save/config helpers of StorageFile (the Android original used Application.Context.FilesDir).
// Everything lives under ux0:data/zuma/save/. The instance methods (openRead, getInt, ...) are generated from the C# and unused by the game.
#include "StorageFile.h"
#include "Buffer.h"
#include "xna_shim.h"
#include <cstdio>
#include <string>
#include <sys/stat.h>
#include <vector>

static std::string Abs(const cs::String& name)
{
    std::string n = name.IsNull() ? "" : name.str();
    for (auto& c : n) if (c == '\\') c = '/';
    while (!n.empty() && n[0] == '/') n.erase(0, 1);
    return std::string(xna_data_root()) + "/save/" + n;
}

static bool FileThere(const std::string& p) { struct stat st; return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }

static void MkDirs(const std::string& dir)
{
    for (size_t i = 1; i <= dir.size(); i++)
        if (i == dir.size() || dir[i] == '/') {
            std::string part = dir.substr(0, i);
            if (!part.empty() && part.back() != ':') ::mkdir(part.c_str(), 0777);
        }
}

void StorageFile::DeleteFile(cs::String theFileName) { std::string p = Abs(theFileName); if (FileThere(p)) std::remove(p.c_str()); }
bool StorageFile::FileExists(cs::String theFileName) { return FileThere(Abs(theFileName)); }
void StorageFile::MakeDir(cs::String theFolderName) { MkDirs(Abs(theFolderName)); }

bool StorageFile::ReadBufferFromFile(cs::String theFileName, Buffer* theBuffer)
{
    std::string p = Abs(theFileName);
    FILE* f = std::fopen(p.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    auto* arr = new cs::Array<uint8_t>((int)n);
    size_t got = n > 0 ? std::fread(arr->begin(), 1, (size_t)n, f) : 0;
    std::fclose(f);
    if (got != (size_t)n) return false;
    theBuffer->Clear();
    theBuffer->SetData(arr, (int)n);
    return true;
}

bool StorageFile::WriteBufferToFile(cs::String theFileName, Buffer* theBuffer)
{
    std::string p = Abs(theFileName);
    size_t slash = p.rfind('/');
    if (slash != std::string::npos) MkDirs(p.substr(0, slash));
    cs::Array<uint8_t>* data = theBuffer->GetDataPtr();
    FILE* f = std::fopen(p.c_str(), "wb");
    if (!f) { std::fprintf(stderr, "[storage] cannot write %s\n", p.c_str()); return false; }
    if (data && data->Length() > 0) std::fwrite(data->begin(), 1, (size_t)data->Length(), f);
    std::fclose(f);
    return true;
}
