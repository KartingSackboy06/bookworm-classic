// cs_io.h - System.IO stand-ins: Stream, MemoryStream, FileStream, BinaryReader, StreamReader, Encoding,
// File, Directory, Path.  v0.1.  Needs cs_runtime.h (v0.3 or later).
// Conventions (same as the translator's): classes are used through pointers, library properties are read as
// methods (stream->Length(), stream->Position()) and written with set_X(value); static properties are static
// functions (Encoding::UTF8()); static readonly fields stay fields (Path::DirectorySeparatorChar).
// Errors throw cs::Exception (every C# exception type collapses to it). Strings are UTF-8 inside cs::String.
#pragma once
#include "cs_runtime.h"
#include <cctype>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <dirent.h>
#include <algorithm>
#include <unistd.h>
#include <vector>
#ifdef __vita__
#include <cstdint>
bool zuma_read_file(const char* path, std::vector<uint8_t>& out);   // platform/vita_memtrack.cpp
#endif

namespace cs {

enum class SeekOrigin : int32_t { Begin = 0, Current = 1, End = 2 };
enum class FileMode : int32_t { CreateNew = 1, Create = 2, Open = 3, OpenOrCreate = 4, Truncate = 5, Append = 6 };
enum class FileAccess : int32_t { Read = 1, Write = 2, ReadWrite = 3 };
enum class FileShare : int32_t { None = 0, Read = 1, Write = 2, ReadWrite = 3, Delete = 4 };

namespace detail {
// UTF-8 <-> UTF-16 (invalid input becomes U+FFFD; unpaired surrogates too)
inline std::u16string Utf8ToUtf16(const std::string& s) {
    std::u16string out;
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        uint32_t cp = 0xFFFD; size_t len = 1;
        if (c < 0x80) { cp = c; }
        else if (c >= 0xC2 && c <= 0xDF && i + 1 < n && ((unsigned char)s[i + 1] & 0xC0) == 0x80) {
            cp = ((c & 0x1Fu) << 6) | ((unsigned char)s[i + 1] & 0x3Fu); len = 2;
        } else if (c >= 0xE0 && c <= 0xEF && i + 2 < n && ((unsigned char)s[i + 1] & 0xC0) == 0x80 && ((unsigned char)s[i + 2] & 0xC0) == 0x80) {
            uint32_t v = ((c & 0x0Fu) << 12) | (((unsigned char)s[i + 1] & 0x3Fu) << 6) | ((unsigned char)s[i + 2] & 0x3Fu);
            if (v >= 0x800 && !(v >= 0xD800 && v <= 0xDFFF)) { cp = v; len = 3; }
        } else if (c >= 0xF0 && c <= 0xF4 && i + 3 < n && ((unsigned char)s[i + 1] & 0xC0) == 0x80 && ((unsigned char)s[i + 2] & 0xC0) == 0x80 && ((unsigned char)s[i + 3] & 0xC0) == 0x80) {
            uint32_t v = ((c & 0x07u) << 18) | (((unsigned char)s[i + 1] & 0x3Fu) << 12) | (((unsigned char)s[i + 2] & 0x3Fu) << 6) | ((unsigned char)s[i + 3] & 0x3Fu);
            if (v >= 0x10000 && v <= 0x10FFFF) { cp = v; len = 4; }
        }
        i += len;
        if (cp >= 0x10000) { cp -= 0x10000; out.push_back((char16_t)(0xD800 + (cp >> 10))); out.push_back((char16_t)(0xDC00 + (cp & 0x3FF))); }
        else out.push_back((char16_t)cp);
    }
    return out;
}
inline void AppendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) out.push_back((char)cp);
    else if (cp < 0x800) { out.push_back((char)(0xC0 | (cp >> 6))); out.push_back((char)(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) { out.push_back((char)(0xE0 | (cp >> 12))); out.push_back((char)(0x80 | ((cp >> 6) & 0x3F))); out.push_back((char)(0x80 | (cp & 0x3F))); }
    else { out.push_back((char)(0xF0 | (cp >> 18))); out.push_back((char)(0x80 | ((cp >> 12) & 0x3F))); out.push_back((char)(0x80 | ((cp >> 6) & 0x3F))); out.push_back((char)(0x80 | (cp & 0x3F))); }
}
inline std::string Utf16ToUtf8(const char16_t* p, size_t n) {
    std::string out;
    for (size_t i = 0; i < n; i++) {
        uint32_t c = p[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n && p[i + 1] >= 0xDC00 && p[i + 1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (p[i + 1] - 0xDC00); i++;
        } else if (c >= 0xD800 && c <= 0xDFFF) c = 0xFFFD;
        AppendUtf8(out, c);
    }
    return out;
}
inline Array<uint8_t>* MakeBytes(const void* src, size_t n) {
    auto* a = new Array<uint8_t>((int32_t)n);
    if (n) std::memcpy(a->begin(), src, n);
    return a;
}
} // namespace detail

// ---------------------------------------------------------------- Stream
struct Stream : Object {
    virtual int64_t Length() = 0;
    virtual int64_t Position() = 0;
    virtual void set_Position(int64_t p) { Seek(p, SeekOrigin::Begin); }
    virtual int64_t Seek(int64_t offset, SeekOrigin origin) = 0;
    int64_t Seek(int64_t offset, int origin) { return Seek(offset, (SeekOrigin)origin); }   // translated code passes library enum constants as ints
    virtual int32_t ReadRaw(void* dst, int32_t n) = 0;          // bytes actually read; 0 at end
    virtual void WriteRaw(const void* src, int32_t n) = 0;
    virtual void SetLength(int64_t) { Throw("NotSupportedException: SetLength"); }
    virtual void Flush() {}
    virtual void Close() {}
    virtual bool CanRead() { return true; }
    virtual bool CanWrite() { return true; }
    virtual bool CanSeek() { return true; }
    void Dispose() { Close(); }

    int32_t Read(Array<uint8_t>* buffer, int32_t offset, int32_t count) {
        Check(buffer, offset, count);
        return count == 0 ? 0 : ReadRaw(buffer->begin() + offset, count);
    }
    void Write(Array<uint8_t>* buffer, int32_t offset, int32_t count) {
        Check(buffer, offset, count);
        if (count > 0) WriteRaw(buffer->begin() + offset, count);
    }
    int32_t ReadByte() { uint8_t b; return ReadRaw(&b, 1) == 1 ? (int32_t)b : -1; }
    void WriteByte(uint8_t b) { WriteRaw(&b, 1); }
    void ReadExactly(Array<uint8_t>* buffer, int32_t offset, int32_t count) {
        int32_t got = 0;
        while (got < count) { int32_t n = Read(buffer, offset + got, count - got); if (n <= 0) Throw("EndOfStreamException"); got += n; }
    }
    void CopyTo(Stream* destination) {
        uint8_t buf[4096]; int32_t n;
        while ((n = ReadRaw(buf, (int32_t)sizeof(buf))) > 0) destination->WriteRaw(buf, n);
    }
private:
    static void Check(Array<uint8_t>* b, int32_t offset, int32_t count) {
        if (b == nullptr) Throw("ArgumentNullException: buffer");
        if (offset < 0 || count < 0 || (int64_t)offset + count > b->Length()) Throw("ArgumentException: offset/count out of range");
    }
};

// ---------------------------------------------------------------- MemoryStream
struct MemoryStream : Stream {
    std::vector<uint8_t> own_;
    uint8_t* ext_ = nullptr;      // wrapped byte[]: fixed size, shares the array (as in .NET)
    int64_t extLen_ = 0;
    bool wrapped_ = false;
    int64_t pos_ = 0;

    MemoryStream() {}
    explicit MemoryStream(int32_t capacity) { if (capacity < 0) Throw("ArgumentOutOfRangeException"); own_.reserve((size_t)capacity); }
    explicit MemoryStream(Array<uint8_t>* buffer) {
        if (buffer == nullptr) Throw("ArgumentNullException: buffer");
        wrapped_ = true; ext_ = buffer->begin(); extLen_ = buffer->Length();
    }
    MemoryStream(Array<uint8_t>* buffer, bool /*writable*/) : MemoryStream(buffer) {}
    using Stream::Seek;
    Array<uint8_t>* GetBuffer() {
        if (wrapped_) { auto* a = new Array<uint8_t>((int32_t)extLen_); if (extLen_) memcpy(a->begin(), ext_, (size_t)extLen_); return a; }
        auto* a = new Array<uint8_t>((int32_t)own_.size()); if (!own_.empty()) memcpy(a->begin(), own_.data(), own_.size()); return a;
    }
    int64_t Length() override { return wrapped_ ? extLen_ : (int64_t)own_.size(); }
    int64_t Position() override { return pos_; }
    int64_t Seek(int64_t offset, SeekOrigin origin) override {
        int64_t base = origin == SeekOrigin::Begin ? 0 : origin == SeekOrigin::Current ? pos_ : Length();
        int64_t np = base + offset;
        if (np < 0) Throw("IOException: seek before beginning");
        pos_ = np;
        return pos_;
    }
    int32_t ReadRaw(void* dst, int32_t n) override {
        int64_t avail = Length() - pos_;
        if (avail <= 0 || n <= 0) return 0;
        int32_t k = (int32_t)(avail < n ? avail : n);
        std::memcpy(dst, Data() + pos_, (size_t)k);
        pos_ += k;
        return k;
    }
    void WriteRaw(const void* src, int32_t n) override {
        if (n <= 0) return;
        if (wrapped_) {
            if (pos_ + n > extLen_) Throw("NotSupportedException: MemoryStream is not expandable");
        } else if (pos_ + n > (int64_t)own_.size()) own_.resize((size_t)(pos_ + n), 0);   // a gap is zero-filled
        std::memcpy(Data() + pos_, src, (size_t)n);
        pos_ += n;
    }
    void SetLength(int64_t len) override {
        if (wrapped_) Throw("NotSupportedException: MemoryStream is not expandable");
        if (len < 0) Throw("ArgumentOutOfRangeException");
        own_.resize((size_t)len, 0);
        if (pos_ > len) pos_ = len;
    }
    Array<uint8_t>* ToArray() { return detail::MakeBytes(Data(), (size_t)Length()); }
private:
    uint8_t* Data() { return wrapped_ ? ext_ : own_.data(); }
};

// ---------------------------------------------------------------- FileStream
struct FileStream : Stream {
    FILE* f_ = nullptr;
    bool canRead_ = false, canWrite_ = false;
    // Vita: a read-only open pulls the whole file in with sceIoRead (1 MB chunks, ~10x faster than newlib fread) and serves reads from memory.
    bool mem_ = false, memOpen_ = false;
    std::vector<uint8_t> buf_;
    int64_t pos_ = 0;

    FileStream(const String& path, FileMode mode, FileAccess access = FileAccess::ReadWrite, FileShare = FileShare::Read) {
        canRead_ = ((int32_t)access & 1) != 0; canWrite_ = ((int32_t)access & 2) != 0;
        const char* p = path.c_str();
        if (path.IsNull() || path.Length() == 0) Throw("ArgumentException: empty path");
        if (mode != FileMode::Open && mode != FileMode::Truncate && !canWrite_) Throw("ArgumentException: mode needs write access");
        bool exists = Exists(p);
        switch (mode) {
            case FileMode::CreateNew: if (exists) Throw("IOException: file exists"); f_ = std::fopen(p, canRead_ ? "w+b" : "wb"); break;
            case FileMode::Create: f_ = std::fopen(p, canRead_ ? "w+b" : "wb"); break;
            case FileMode::Open:
#ifdef __vita__
                if (!canWrite_) {
                    struct stat st2;
                    if (::stat(p, &st2) == 0 && st2.st_size > 0 && st2.st_size <= (48 << 20) && zuma_read_file(p, buf_)) { mem_ = memOpen_ = true; return; }
                    buf_.clear();
                }
#endif
                f_ = std::fopen(p, canWrite_ ? "r+b" : "rb");
#ifdef __vita__
                if (f_) std::setvbuf(f_, nullptr, _IOFBF, 256 * 1024);
#endif
                break;
            case FileMode::OpenOrCreate: f_ = std::fopen(p, exists ? (canWrite_ ? "r+b" : "rb") : "w+b"); break;
            case FileMode::Truncate: f_ = std::fopen(p, "w+b"); break;
            case FileMode::Append: f_ = std::fopen(p, "ab"); break;
        }
        if (f_ == nullptr) Throw(exists ? "IOException: cannot open file" : "FileNotFoundException");
    }
    using Stream::Seek;
    FileStream(const String& path, int mode, int access) : FileStream(path, (FileMode)mode, (FileAccess)access) {}
    ~FileStream() override { Close(); }
    static bool Exists(const char* p) { struct stat st; return ::stat(p, &st) == 0; }
    int64_t Length() override {
        if (mem_) { Open(); return (int64_t)buf_.size(); }
        int64_t cur = Position(); fseeko(f_, 0, SEEK_END); int64_t len = ftello(f_); fseeko(f_, (off_t)cur, SEEK_SET); return len;
    }
    int64_t Position() override { Open(); if (mem_) return pos_; return (int64_t)ftello(f_); }
    int64_t Seek(int64_t offset, SeekOrigin origin) override {
        Open();
        if (mem_) {
            int64_t base = origin == SeekOrigin::Begin ? 0 : origin == SeekOrigin::Current ? pos_ : (int64_t)buf_.size();
            if (base + offset < 0) Throw("IOException: seek failed");
            pos_ = base + offset; return pos_;
        }
        int wh = origin == SeekOrigin::Begin ? SEEK_SET : origin == SeekOrigin::Current ? SEEK_CUR : SEEK_END;
        if (fseeko(f_, (off_t)offset, wh) != 0) Throw("IOException: seek failed");
        return (int64_t)ftello(f_);
    }
    int32_t ReadRaw(void* dst, int32_t n) override {
        Open(); if (!canRead_) Throw("NotSupportedException: stream is not readable");
        if (mem_) {
            int64_t avail = (int64_t)buf_.size() - pos_; if (avail <= 0 || n <= 0) return 0;
            int32_t c = (int32_t)(avail < n ? avail : n); std::memcpy(dst, buf_.data() + pos_, (size_t)c); pos_ += c; return c;
        }
        return n <= 0 ? 0 : (int32_t)std::fread(dst, 1, (size_t)n, f_);
    }
    void WriteRaw(const void* src, int32_t n) override {
        Open(); if (!canWrite_ || mem_) Throw("NotSupportedException: stream is not writable");
        if (n > 0 && std::fwrite(src, 1, (size_t)n, f_) != (size_t)n) Throw("IOException: write failed");
    }
    void Flush() override { if (f_) std::fflush(f_); }
    void Close() override { if (mem_) { mem_ = memOpen_ = false; std::vector<uint8_t>().swap(buf_); } if (f_) { std::fclose(f_); f_ = nullptr; } }
    bool CanRead() override { return (f_ != nullptr || mem_) && canRead_; }
    bool CanWrite() override { return f_ != nullptr && canWrite_; }
private:
    void Open() { if (f_ == nullptr && !mem_) Throw("ObjectDisposedException: stream is closed"); }
};

// ---------------------------------------------------------------- BinaryReader
struct BinaryReader : Object {
    Stream* s_;
    bool leaveOpen_;
    explicit BinaryReader(Stream* input, bool leaveOpen = false) : s_(input), leaveOpen_(leaveOpen) {
        if (input == nullptr) Throw("ArgumentNullException: input");
    }
    Stream* BaseStream() { return s_; }
    void Close() { if (!leaveOpen_ && s_) s_->Close(); }
    void Dispose() { Close(); }

    bool ReadBoolean() { return ReadByte() != 0; }
    uint8_t ReadByte() { uint8_t b[1]; Fill(b, 1); return b[0]; }
    int8_t ReadSByte() { return (int8_t)ReadByte(); }
    int16_t ReadInt16() { return (int16_t)ReadUInt16(); }
    uint16_t ReadUInt16() { uint8_t b[2]; Fill(b, 2); return (uint16_t)(b[0] | (b[1] << 8)); }
    int32_t ReadInt32() { return (int32_t)ReadUInt32(); }
    uint32_t ReadUInt32() { uint8_t b[4]; Fill(b, 4); return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24); }
    int64_t ReadInt64() { return (int64_t)ReadUInt64(); }
    uint64_t ReadUInt64() { uint8_t b[8]; Fill(b, 8); uint64_t v = 0; for (int i = 7; i >= 0; i--) v = (v << 8) | b[i]; return v; }
    float ReadSingle() { uint32_t u = ReadUInt32(); float f; std::memcpy(&f, &u, 4); return f; }
    double ReadDouble() { uint64_t u = ReadUInt64(); double d; std::memcpy(&d, &u, 8); return d; }

    int32_t Read7BitEncodedInt() {
        uint32_t v = 0; int shift = 0;
        for (;;) {
            if (shift == 35) Throw("FormatException: bad 7-bit encoded int");
            uint8_t b = ReadByte();
            v |= (uint32_t)(b & 0x7F) << shift;
            if ((b & 0x80) == 0) break;
            shift += 7;
        }
        return (int32_t)v;
    }
    // length-prefixed (7-bit encoded byte count) UTF-8, like BinaryWriter.Write(string)
    String ReadString() {
        int32_t len = Read7BitEncodedInt();
        if (len < 0) Throw("IOException: invalid string length");
        std::string buf((size_t)len, '\0');
        if (len > 0) Fill(&buf[0], len);
        return String(std::move(buf));
    }
    Array<uint8_t>* ReadBytes(int32_t count) {     // fewer bytes at end of stream
        if (count < 0) Throw("ArgumentOutOfRangeException: count");
        auto* a = new Array<uint8_t>(count);
        int32_t got = count == 0 ? 0 : s_->ReadRaw(a->begin(), count);
        if (got == count) return a;
        return detail::MakeBytes(a->begin(), (size_t)got);
    }
    char16_t ReadChar() { return ReadUtf8Unit(); }
    Array<char16_t>* ReadChars(int32_t count) {    // decodes UTF-8; fewer chars at end of stream
        if (count < 0) Throw("ArgumentOutOfRangeException: count");
        std::vector<char16_t> v;
        while ((int32_t)v.size() < count) {
            int32_t b = s_->ReadByte();
            if (b < 0) break;
            std::string seq(1, (char)b);
            int extra = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : b >= 0xC0 ? 1 : 0;
            for (int i = 0; i < extra; i++) { int32_t c = s_->ReadByte(); if (c < 0) break; seq.push_back((char)c); }
            for (char16_t u : detail::Utf8ToUtf16(seq)) if ((int32_t)v.size() < count) v.push_back(u);
        }
        auto* a = new Array<char16_t>((int32_t)v.size());
        for (size_t i = 0; i < v.size(); i++) (*a)[(int32_t)i] = v[i];
        return a;
    }
private:
    void Fill(void* dst, int32_t n) {
        uint8_t* p = (uint8_t*)dst; int32_t got = 0;
        while (got < n) {
            int32_t k = s_->ReadRaw(p + got, n - got);
            if (k <= 0) Throw("EndOfStreamException");
            got += k;
        }
    }
    char16_t ReadUtf8Unit() {
        std::string seq(1, (char)ReadByte());
        unsigned char b = (unsigned char)seq[0];
        int extra = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : b >= 0xC0 ? 1 : 0;
        for (int i = 0; i < extra; i++) seq.push_back((char)ReadByte());
        std::u16string u = detail::Utf8ToUtf16(seq);
        return u.empty() ? (char16_t)0xFFFD : u[0];
    }
};

// ---------------------------------------------------------------- StreamReader (UTF-8 / UTF-16 by BOM)
struct StreamReader : Object {
    Stream* s_;
    int32_t look_ = -2;            // -2 = nothing buffered, -1 = end of stream
    bool started_ = false;

    explicit StreamReader(Stream* s) : s_(s) { if (s == nullptr) Throw("ArgumentNullException: stream"); }
    explicit StreamReader(const String& path) : s_(new FileStream(path, FileMode::Open, FileAccess::Read)) {}
    void Close() { if (s_) s_->Close(); }
    void Dispose() { Close(); }
    bool EndOfStream() { return PeekByte() < 0; }
    int32_t Peek() { return PeekByte(); }     // UTF-8 BYTE of the next char; -1 at the end. ASCII text (all the game reads) is exact.
    int32_t Read() { int32_t b = PeekByte(); look_ = -2; return b; }
    String ReadLine() {
        if (PeekByte() < 0) return String();   // null at end, like .NET
        std::string line;
        for (;;) {
            int32_t b = NextByte();
            if (b < 0 || b == '\n') break;
            if (b == '\r') { if (PeekByte() == '\n') NextByte(); break; }
            line.push_back((char)b);
        }
        return String(std::move(line));
    }
    String ReadToEnd() {
        std::string all;
        for (int32_t b; (b = NextByte()) >= 0;) all.push_back((char)b);
        return String(std::move(all));
    }
private:
    // The encoding is detected from the byte-order mark like .NET does: EF BB BF = UTF-8, FF FE = UTF-16 LE, FE FF = UTF-16 BE; no BOM = UTF-8.
    // UTF-16 text (the game's text/text_EN.txt is UTF-16 LE) is handed out as UTF-8 bytes, so everything above this works on UTF-8 only.
    int mode_ = 0;                 // 0 UTF-8, 1 UTF-16 LE, 2 UTF-16 BE
    uint8_t pend_[8]; int pendPos_ = 0, pendLen_ = 0;
    int32_t ReadUnit() {           // one UTF-16 code unit, -1 at the end
        int32_t a = s_->ReadByte(); if (a < 0) return -1;
        int32_t b = s_->ReadByte(); if (b < 0) return -1;
        return mode_ == 1 ? (a | (b << 8)) : ((a << 8) | b);
    }
    int32_t RawNext() {
        if (mode_ == 0) return s_->ReadByte();
        if (pendPos_ < pendLen_) return pend_[pendPos_++];
        int32_t u = ReadUnit(); if (u < 0) return -1;
        uint32_t cp = (uint32_t)u;
        if (u >= 0xD800 && u < 0xDC00) {
            int32_t lo = ReadUnit();
            if (lo >= 0xDC00 && lo < 0xE000) cp = 0x10000 + (((uint32_t)u - 0xD800) << 10) + ((uint32_t)lo - 0xDC00);
            else cp = 0xFFFD;
        } else if (u >= 0xDC00 && u < 0xE000) cp = 0xFFFD;
        int n = 0;
        if (cp < 0x80) pend_[n++] = (uint8_t)cp;
        else if (cp < 0x800) { pend_[n++] = (uint8_t)(0xC0 | (cp >> 6)); pend_[n++] = (uint8_t)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { pend_[n++] = (uint8_t)(0xE0 | (cp >> 12)); pend_[n++] = (uint8_t)(0x80 | ((cp >> 6) & 0x3F)); pend_[n++] = (uint8_t)(0x80 | (cp & 0x3F)); }
        else { pend_[n++] = (uint8_t)(0xF0 | (cp >> 18)); pend_[n++] = (uint8_t)(0x80 | ((cp >> 12) & 0x3F)); pend_[n++] = (uint8_t)(0x80 | ((cp >> 6) & 0x3F)); pend_[n++] = (uint8_t)(0x80 | (cp & 0x3F)); }
        pendLen_ = n; pendPos_ = 1;
        return pend_[0];
    }
    int32_t PeekByte() {
        if (look_ == -2) {
            if (!started_) {
                started_ = true;
                uint8_t bom[3];
                int32_t got = s_->ReadRaw(bom, 3);
                int skip = 0;
                if (got >= 3 && bom[0] == 0xEF && bom[1] == 0xBB && bom[2] == 0xBF) skip = 3;
                else if (got >= 2 && bom[0] == 0xFF && bom[1] == 0xFE) { mode_ = 1; skip = 2; }
                else if (got >= 2 && bom[0] == 0xFE && bom[1] == 0xFF) { mode_ = 2; skip = 2; }
                if (got > skip) s_->Seek(skip - got, SeekOrigin::Current);
            }
            look_ = RawNext();
        }
        return look_;
    }
    int32_t NextByte() { int32_t b = PeekByte(); look_ = -2; return b; }
};

// ---------------------------------------------------------------- Encoding
struct Encoding : Object {
    enum class Kind { K_UTF8, K_Unicode, K_ASCII, K_UTF32, K_Latin1 };
    Kind kind_;
    explicit Encoding(Kind k) : kind_(k) {}
    static Encoding* UTF8() { static Encoding e(Kind::K_UTF8); return &e; }
    static Encoding* Unicode() { static Encoding e(Kind::K_Unicode); return &e; }   // UTF-16 little-endian
    static Encoding* ASCII() { static Encoding e(Kind::K_ASCII); return &e; }
    static Encoding* UTF32() { static Encoding e(Kind::K_UTF32); return &e; }
    static Encoding* Latin1() { static Encoding e(Kind::K_Latin1); return &e; }

    Array<uint8_t>* GetBytes(const String& s) {
        if (kind_ == Kind::K_Unicode) {
            std::u16string u = detail::Utf8ToUtf16(s.str());
            auto* a = new Array<uint8_t>((int32_t)(u.size() * 2));
            for (size_t i = 0; i < u.size(); i++) { (*a)[(int32_t)(2 * i)] = (uint8_t)(u[i] & 0xFF); (*a)[(int32_t)(2 * i + 1)] = (uint8_t)(u[i] >> 8); }
            return a;
        }
        if (kind_ == Kind::K_UTF32) {
            std::u16string u = detail::Utf8ToUtf16(s.str());
            std::vector<uint32_t> cps;
            for (size_t i = 0; i < u.size(); i++) {
                uint32_t c = u[i];
                if (c >= 0xD800 && c < 0xDC00 && i + 1 < u.size() && u[i + 1] >= 0xDC00 && u[i + 1] < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (u[i + 1] - 0xDC00); i++; }
                cps.push_back(c);
            }
            auto* a = new Array<uint8_t>((int32_t)(cps.size() * 4));
            for (size_t i = 0; i < cps.size(); i++) for (int k = 0; k < 4; k++) (*a)[(int32_t)(4 * i + k)] = (uint8_t)(cps[i] >> (8 * k));
            return a;
        }
        if (kind_ == Kind::K_ASCII || kind_ == Kind::K_Latin1) {
            const char16_t lim = kind_ == Kind::K_ASCII ? 0x80 : 0x100;
            std::u16string u = detail::Utf8ToUtf16(s.str());
            auto* a = new Array<uint8_t>((int32_t)u.size());
            for (size_t i = 0; i < u.size(); i++) (*a)[(int32_t)i] = u[i] < lim ? (uint8_t)u[i] : (uint8_t)'?';
            return a;
        }
        return detail::MakeBytes(s.c_str(), (size_t)s.Length());
    }
    int32_t GetByteCount(const String& s) { Array<uint8_t>* a = GetBytes(s); return a->Length(); }
    String GetString(Array<uint8_t>* b) { return GetString(b, 0, b == nullptr ? 0 : b->Length()); }
    String GetString(Array<uint8_t>* b, int32_t index, int32_t count) {
        if (b == nullptr) Throw("ArgumentNullException: bytes");
        if (index < 0 || count < 0 || (int64_t)index + count > b->Length()) Throw("ArgumentOutOfRangeException");
        const uint8_t* p = b->begin() + index;
        if (kind_ == Kind::K_Unicode) {
            std::u16string u;
            for (int32_t i = 0; i + 1 < count; i += 2) u.push_back((char16_t)(p[i] | (p[i + 1] << 8)));
            if (count & 1) u.push_back((char16_t)0xFFFD);
            return String(detail::Utf16ToUtf8(u.data(), u.size()));
        }
        if (kind_ == Kind::K_ASCII) {
            std::string out;
            for (int32_t i = 0; i < count; i++) out.push_back(p[i] < 0x80 ? (char)p[i] : '?');
            return String(std::move(out));
        }
        if (kind_ == Kind::K_Latin1) {
            std::u16string u;
            for (int32_t i = 0; i < count; i++) u.push_back((char16_t)p[i]);
            return String(detail::Utf16ToUtf8(u.data(), u.size()));
        }
        if (kind_ == Kind::K_UTF32) {
            std::u16string u;
            for (int32_t i = 0; i + 3 < count; i += 4) {
                uint32_t c = p[i] | (p[i + 1] << 8) | (p[i + 2] << 16) | ((uint32_t)p[i + 3] << 24);
                if (c >= 0x10000 && c <= 0x10FFFF) { c -= 0x10000; u.push_back((char16_t)(0xD800 + (c >> 10))); u.push_back((char16_t)(0xDC00 + (c & 0x3FF))); }
                else u.push_back((char16_t)(c < 0x10000 ? c : 0xFFFD));
            }
            return String(detail::Utf16ToUtf8(u.data(), u.size()));
        }
        // UTF-8: normalize invalid bytes to U+FFFD like .NET does
        std::string raw((const char*)p, (size_t)count);
        std::u16string u = detail::Utf8ToUtf16(raw);
        return String(detail::Utf16ToUtf8(u.data(), u.size()));
    }
    Array<char16_t>* GetChars(Array<uint8_t>* b) { return GetChars(b, 0, b == nullptr ? 0 : b->Length()); }
    Array<char16_t>* GetChars(Array<uint8_t>* b, int32_t index, int32_t count) {
        String s = GetString(b, index, count);
        std::u16string u = detail::Utf8ToUtf16(s.str());
        auto* a = new Array<char16_t>((int32_t)u.size());
        for (size_t i = 0; i < u.size(); i++) (*a)[(int32_t)i] = u[i];
        return a;
    }
};

// AppContext.BaseDirectory: where the game's data lives (the Vita layer can overwrite it at startup)
struct AppContext {
    static String& BaseDir() { static String d("ux0:data/zuma/"); return d; }
    static String BaseDirectory() { return BaseDir(); }
};

// ---------------------------------------------------------------- Path / Directory / File
struct Path {
    static constexpr char16_t DirectorySeparatorChar = u'/';
    static constexpr char16_t AltDirectorySeparatorChar = u'\\';
    static bool IsRooted_(const std::string& p) {
        if (!p.empty() && p[0] == '/') return true;
        size_t colon = p.find(':'), slash = p.find('/');
        return colon != std::string::npos && (slash == std::string::npos || colon < slash);   // device paths like ux0:data/zuma
    }
    static String Combine(const String& a, const String& b) {
        if (a.IsNull() || b.IsNull()) Throw("ArgumentNullException: path");
        const std::string &x = a.str(), &y = b.str();
        if (x.empty()) return b;
        if (y.empty()) return a;
        if (IsRooted_(y)) return b;
        return String(x.back() == '/' ? x + y : x + "/" + y);
    }
    static String Combine(const String& a, const String& b, const String& c) { return Combine(Combine(a, b), c); }
    static String GetFileName(const String& p) {
        if (p.IsNull()) return String();
        size_t s = p.str().find_last_of('/');
        return String(s == std::string::npos ? p.str() : p.str().substr(s + 1));
    }
    static String GetFileNameWithoutExtension(const String& p) {
        String n = GetFileName(p); if (n.IsNull()) return n;
        size_t d = n.str().find_last_of('.');
        return d == std::string::npos ? n : String(n.str().substr(0, d));
    }
    static String GetFullPath(const String& p) {
        if (p.IsNull()) Throw("ArgumentNullException: path");
        if (IsRooted_(p.str())) return p;
        char buf[4096]; if (!::getcwd(buf, sizeof buf)) return p;
        return Combine(String(buf), p);
    }
    static String GetDirectoryName(const String& p) {
        if (p.IsNull()) return String();
        const std::string& x = p.str();
        size_t s = x.find_last_of('/');
        if (s == std::string::npos) return String("");
        if (s == 0) return x.size() == 1 ? String() : String("/");
        return String(x.substr(0, s));
    }
    static String GetExtension(const String& p) {
        if (p.IsNull()) return String();
        const std::string& x = p.str();
        size_t slash = x.find_last_of('/'), dot = x.find_last_of('.');
        if (dot == std::string::npos || (slash != std::string::npos && dot < slash) || dot + 1 == x.size()) return String("");
        return String(x.substr(dot));
    }
    static String ChangeExtension(const String& p, const String& ext) {
        if (p.IsNull()) return String();
        std::string x = p.str();
        size_t slash = x.find_last_of('/'), dot = x.find_last_of('.');
        if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) x.erase(dot);
        if (ext.IsNull()) return String(x);
        if (!ext.str().empty() && ext.str()[0] != '.') x += '.';
        return String(x + ext.str());
    }
};

enum class SearchOption : int32_t { TopDirectoryOnly = 0, AllDirectories = 1 };
struct Directory {
    // Directory.GetFiles(path, pattern, option): full paths ('path/name'), sorted. Pattern: * and ? anywhere ("*", "*.peg", "*.peg*"), case-insensitive.
    static bool Glob_(const char* p, const char* n) {
        while (*p) {
            if (*p == '*') {
                while (*p == '*') p++;
                if (!*p) return true;
                for (; *n; n++) if (Glob_(p, n)) return true;
                return Glob_(p, n);
            }
            if (!*n) return false;
            if (*p != '?' && std::tolower((unsigned char)*p) != std::tolower((unsigned char)*n)) return false;
            p++; n++;
        }
        return !*n;
    }
    static Array<String>* GetFiles(const String& path, const String& pattern, SearchOption opt = SearchOption::TopDirectoryOnly) {
        std::vector<std::string> out;
        std::string pat = pattern.IsNull() ? "*" : pattern.str();
        if (pat.empty() || pat == "*.*") pat = "*";
        Walk_(path.str(), opt == SearchOption::AllDirectories, pat, out);
        std::sort(out.begin(), out.end());
        auto* a = new Array<String>((int32_t)out.size());
        for (size_t i = 0; i < out.size(); i++) (*a)[(int32_t)i] = String(out[i]);
        return a;
    }
    static Array<String>* GetFiles(const String& path) { return GetFiles(path, String("*")); }
    static Array<String>* GetFiles(const String& path, const String& pattern, int opt) { return GetFiles(path, pattern, (SearchOption)opt); }
    static void Walk_(const std::string& dir, bool recurse, const std::string& suffix, std::vector<std::string>& out) {
        DIR* d = ::opendir(dir.c_str());
        if (!d) return;
        while (dirent* e = ::readdir(d)) {
            std::string n = e->d_name;
            if (n == "." || n == "..") continue;
            std::string full = dir.empty() || dir.back() == '/' ? dir + n : dir + "/" + n;
            struct stat st;
            if (::stat(full.c_str(), &st) != 0) continue;
            if (S_ISDIR(st.st_mode)) { if (recurse) Walk_(full, true, suffix, out); }
            else if (Glob_(suffix.c_str(), n.c_str())) out.push_back(full);
        }
        ::closedir(d);
    }
    static bool Exists(const String& p) { struct stat st; return !p.IsNull() && ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
    static String GetCurrentDirectory() { char buf[4096]; return String(::getcwd(buf, sizeof buf) ? buf : ""); }
    static void Delete(const String& path, bool recursive) {
        if (path.IsNull() || !Exists(path)) return;
        if (recursive) {
            DIR* d = ::opendir(path.c_str());
            if (d) {
                while (dirent* e = ::readdir(d)) {
                    std::string n = e->d_name; if (n == "." || n == "..") continue;
                    std::string full = path.str() + "/" + n; struct stat st;
                    if (::stat(full.c_str(), &st) != 0) continue;
                    if (S_ISDIR(st.st_mode)) Delete(String(full), true); else ::unlink(full.c_str());
                }
                ::closedir(d);
            }
        }
        ::rmdir(path.c_str());
    }
    static void CreateDirectory(const String& path) {     // creates every missing level, like .NET
        if (path.IsNull() || path.Length() == 0) Throw("ArgumentException: empty path");
        const std::string& p = path.str();
        for (size_t i = 1; i <= p.size(); i++) {
            if (i == p.size() || p[i] == '/') {
                std::string part = p.substr(0, i);
                if (part.empty() || part.back() == ':' || part.back() == '/') continue;
                if (!Exists(String(part)) && ::mkdir(part.c_str(), 0777) != 0 && !Exists(String(part))) Throw("IOException: cannot create directory");
            }
        }
    }
};

struct File {
    static bool Exists(const String& p) { struct stat st; return !p.IsNull() && ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }
    static DateTime GetLastWriteTimeUtc(const String& p) { return GetLastWriteTime(p); }
    static void Move(const String& a, const String& b, bool overwrite) { if (overwrite) ::unlink(b.c_str()); if (::rename(a.c_str(), b.c_str()) != 0) Throw("IOException: cannot move file"); }
    static DateTime GetLastWriteTime(const String& p) {
        struct stat st; DateTime r; if (p.IsNull() || ::stat(p.c_str(), &st) != 0) return r;
        r.ticks = 621355968000000000ll + (int64_t)st.st_mtime * 10000000ll; return r;
    }
    static void Delete(const String& p) { if (!p.IsNull() && Exists(p) && ::unlink(p.c_str()) != 0) Throw("IOException: cannot delete file"); }
    static FileStream* OpenRead(const String& p) { return new FileStream(p, FileMode::Open, FileAccess::Read, FileShare::Read); }
    static FileStream* Create(const String& p) { return new FileStream(p, FileMode::Create, FileAccess::ReadWrite, FileShare::None); }
    static Array<uint8_t>* ReadAllBytes(const String& p) {
        FileStream fs(p, FileMode::Open, FileAccess::Read);
        int64_t n = fs.Length();
        auto* a = new Array<uint8_t>((int32_t)n);
        if (n > 0 && fs.ReadRaw(a->begin(), (int32_t)n) != (int32_t)n) Throw("IOException: short read");
        return a;
    }
    static void WriteAllBytes(const String& p, Array<uint8_t>* bytes) {
        if (bytes == nullptr) Throw("ArgumentNullException: bytes");
        FileStream fs(p, FileMode::Create, FileAccess::Write);
        if (bytes->Length() > 0) fs.WriteRaw(bytes->begin(), bytes->Length());
    }
    static String ReadAllText(const String& p) { StreamReader r(p); String s = r.ReadToEnd(); r.Close(); return s; }
    template <class E> static void WriteAllText(const String& p, const String& text, E*) { WriteAllText(p, text); }
    static Array<String>* ReadAllLines(const String& p) {
        std::string all = ReadAllText(p).str(); std::vector<String> lines; size_t a = 0;
        while (a < all.size()) { size_t b = all.find('\n', a); if (b == std::string::npos) b = all.size(); size_t e = b; if (e > a && all[e - 1] == '\r') e--; lines.push_back(String(all.substr(a, e - a))); a = b + 1; }
        auto* r = new Array<String>((int)lines.size()); for (size_t i = 0; i < lines.size(); i++) (*r)[(int)i] = lines[i]; return r;
    }
    template <class E> static Array<String>* ReadAllLines(const String& p, E*) { return ReadAllLines(p); }
    static void WriteAllText(const String& p, const String& text) {
        FileStream fs(p, FileMode::Create, FileAccess::Write);
        if (!text.IsNull() && text.Length() > 0) fs.WriteRaw(text.c_str(), text.Length());
    }
};

} // namespace cs

// ---------------------------------------------------------------- misc System types
namespace cs {
struct UTF8Encoding : Encoding {      // new UTF8Encoding() / new UTF8Encoding(emitBOM)
    UTF8Encoding() : Encoding(Kind::K_UTF8) {}
    explicit UTF8Encoding(bool) : Encoding(Kind::K_UTF8) {}
    UTF8Encoding(bool, bool) : Encoding(Kind::K_UTF8) {}
};
struct Environment {
    static int64_t TickCount64() { return (int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    static int32_t TickCount() { return (int32_t)(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() & 0x7FFFFFFF); }
    static String GetEnvironmentVariable(const String& n) { const char* v = n.IsNull() ? nullptr : std::getenv(n.c_str()); return v ? String(v) : String(); }
    static String NewLine() { return String("\n"); }
};
struct XmlConvert { static String DecodeName(const String& s) { return s; } static String EncodeName(const String& s) { return s; } };
struct StackTrace : Object { String ToString() override { return String(""); } };
template <class T, class = void> struct HasGetHash : std::false_type {};
template <class T> struct HasGetHash<T, decltype((void)std::declval<T&>().GetHashCode())> : std::true_type {};
template <class T> inline int32_t PrimHash(T v) {
    if constexpr (std::is_floating_point<T>::value) { double d = (double)v; int64_t b; std::memcpy(&b, &d, 8); return (int32_t)b ^ (int32_t)(b >> 32); }
    else if constexpr (sizeof(T) == 8) { return (int32_t)v ^ (int32_t)((uint64_t)v >> 32); }
    else return (int32_t)v;
}
template <class T, class U> inline int32_t PrimCompare(T a, U b) { return a < b ? -1 : (a > b ? 1 : 0); }
template <class T, class U> inline bool PrimEquals(T a, U b) { return a == b; }
struct HashCode {
    template <class T> static int32_t Of_(const T& v) {
        if constexpr (std::is_pointer<T>::value) { if constexpr (std::is_convertible<T, Object*>::value) return v ? v->GetHashCode() : 0; else return (int32_t)(((uintptr_t)v) >> 3); }
        else if constexpr (std::is_arithmetic<T>::value || std::is_enum<T>::value) return PrimHash((typename std::conditional<std::is_enum<T>::value, int32_t, T>::type)v);
        else if constexpr (HasGetHash<T>::value) return const_cast<T&>(v).GetHashCode();
        else return 0;
    }
    template <class... A> static int32_t Combine(const A&... a) { uint32_t h = 17; ((h = h * 31u + (uint32_t)Of_(a)), ...); return (int32_t)h; }
};
}
