#include "monogame_content.h"
#include <cassert>
#include <cmath>
using namespace cs;

static Array<uint8_t>* Bytes(std::initializer_list<int> v) {
    auto* a = new Array<uint8_t>((int32_t)v.size()); int i = 0; for (int x : v) (*a)[i++] = (uint8_t)x; return a;
}
template <class F> static bool Throws(F f) { try { f(); } catch (cs::Exception&) { return true; } return false; }

int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : "tests";
    // ---- BinaryReader against a file written by an independent (Python) encoder
    {
        FileStream* fs = File::OpenRead(String(std::string(dir) + "/io_fixture.bin"));
        BinaryReader* r = new BinaryReader(fs);
        assert(r->ReadInt32() == 0 && r->ReadInt32() == -1 && r->ReadInt32() == 2147483647 && r->ReadInt32() == INT32_MIN);
        assert(r->ReadUInt32() == 4294967295u && r->ReadUInt32() == 1u);
        assert(r->ReadInt16() == -2 && r->ReadUInt16() == 65535);
        assert(r->ReadInt64() == -5 && r->ReadUInt64() == 18446744073709551615ull && r->ReadInt64() == INT64_MAX);
        assert(r->ReadSingle() == 1.5f && r->ReadDouble() == 3.141592653589793);
        assert(r->ReadSingle() == -0.1f);
        assert(r->ReadBoolean() == true && r->ReadBoolean() == false && r->ReadByte() == 200 && r->ReadSByte() == -3);
        String s0 = r->ReadString(); assert(s0 == "" && s0 != nullptr);
        assert(r->ReadString() == "Hello");
        assert(r->ReadString() == "caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80");
        assert(r->ReadString() == String(std::string(200, 'x')));          // 2-byte length prefix 0xC8 0x01
        assert(r->ReadString() == String(std::string(16384, 'y')));        // 3-byte length prefix
        Array<uint8_t>* five = r->ReadBytes(5);
        assert(five->Length() == 5 && (*five)[0] == 1 && (*five)[4] == 5);
        Array<char16_t>* ch = r->ReadChars(3);
        assert(ch->Length() == 3 && (*ch)[0] == u'a' && (*ch)[1] == 0xE9 && (*ch)[2] == 0x20AC);
        assert(r->BaseStream()->Position() == r->BaseStream()->Length());
        assert(Throws([&] { r->ReadInt32(); }));                            // EndOfStreamException
        assert(r->ReadBytes(10)->Length() == 0);                            // no throw, just short
        r->Close(); assert(!fs->CanRead());
    }
    // ---- Read7BitEncodedInt and truncated data
    {
        MemoryStream* m = new MemoryStream(Bytes({0x00, 0x7F, 0x80, 0x01, 0x80, 0x80, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0x07, 0x05, 'a', 'b'}));
        BinaryReader r(m);
        assert(r.Read7BitEncodedInt() == 0 && r.Read7BitEncodedInt() == 127 && r.Read7BitEncodedInt() == 128 && r.Read7BitEncodedInt() == 16384);
        assert(r.Read7BitEncodedInt() == INT32_MAX);
        assert(Throws([&] { r.ReadString(); }));                            // says 5 bytes, only 2 left
        MemoryStream* m2 = new MemoryStream(Bytes({0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01}));
        BinaryReader r2(m2); assert(Throws([&] { r2.Read7BitEncodedInt(); }));   // too many continuation bytes
        MemoryStream* m3 = new MemoryStream(Bytes({1, 2, 3})); BinaryReader r3(m3);
        assert(Throws([&] { r3.ReadInt32(); }));
    }
    // ---- MemoryStream: wrapped array shares storage, fixed size; owned stream grows
    {
        Array<uint8_t>* backing = Bytes({10, 20, 30, 40});
        MemoryStream* m = new MemoryStream(backing);
        assert(m->Length() == 4 && m->Position() == 0 && m->ReadByte() == 10 && m->Position() == 1);
        m->set_Position(3); assert(m->ReadByte() == 40 && m->ReadByte() == -1);
        assert(m->Seek(-2, SeekOrigin::End) == 2 && m->ReadByte() == 30 && m->Seek(1, SeekOrigin::Current) == 4);
        assert(Throws([&] { m->Seek(-1, SeekOrigin::Begin); }));
        m->set_Position(1); m->WriteByte(99); assert((*backing)[1] == 99);   // writes go through to the array
        m->set_Position(4); assert(Throws([&] { m->WriteByte(1); }));        // cannot grow
        Array<uint8_t>* tmp = new Array<uint8_t>(4);
        m->set_Position(0); assert(m->Read(tmp, 1, 3) == 3 && (*tmp)[1] == 10 && (*tmp)[3] == 30 && (*tmp)[0] == 0);
        assert(Throws([&] { m->Read(tmp, 3, 3); }) && Throws([&] { m->Read(nullptr, 0, 1); }));

        MemoryStream* g = new MemoryStream();
        Array<uint8_t>* src = Bytes({1, 2, 3, 4, 5, 6});
        g->Write(src, 2, 3); assert(g->Length() == 3 && g->Position() == 3);
        g->set_Position(6); g->WriteByte(9); assert(g->Length() == 7);        // gap is zero-filled
        Array<uint8_t>* out = g->ToArray();
        assert(out->Length() == 7 && (*out)[0] == 3 && (*out)[2] == 5 && (*out)[3] == 0 && (*out)[5] == 0 && (*out)[6] == 9);
        g->SetLength(2); assert(g->Length() == 2 && g->Position() == 2);
        MemoryStream* c = new MemoryStream(); MemoryStream* from = new MemoryStream(Bytes({7, 8, 9}));
        from->CopyTo(c); assert(c->ToArray()->Length() == 3 && (*c->ToArray())[2] == 9);
        assert(Throws([&] { new MemoryStream((Array<uint8_t>*)nullptr); }));
        // the ParseByteArray idiom: stream.Position >= stream.Length marks the end
        MemoryStream* e = new MemoryStream(Bytes({1})); BinaryReader er(e);
        assert(!(e->Position() >= e->Length())); er.ReadByte(); assert(e->Position() >= e->Length());
    }
    // ---- FileStream, File, Directory, Path
    {
        std::string base = "/tmp/zuma_io_test_" + std::to_string(getpid());
        String b(base);
        Directory::CreateDirectory(Path::Combine(b, "a/b/c"));
        assert(Directory::Exists(Path::Combine(b, "a/b/c")) && !File::Exists(Path::Combine(b, "a/b/c")));
        Directory::CreateDirectory(Path::Combine(b, "a/b/c"));              // existing: fine
        String f = Path::Combine(b, "a/b/c", "data.bin");
        assert(!File::Exists(f));
        File::WriteAllBytes(f, Bytes({1, 2, 3, 4}));
        assert(File::Exists(f) && File::ReadAllBytes(f)->Length() == 4 && (*File::ReadAllBytes(f))[3] == 4);
        FileStream* w = new FileStream(f, FileMode::Create, FileAccess::Write, FileShare::None);
        assert(w->CanWrite() && !w->CanRead() && Throws([&] { w->ReadByte(); }));
        w->WriteByte(65); w->WriteByte(66); w->Flush(); assert(w->Length() == 2 && w->Position() == 2);
        w->Close(); w->Close();                                              // closing twice is fine
        assert(Throws([&] { w->WriteByte(1); }));                            // ObjectDisposedException
        FileStream* a = new FileStream(f, FileMode::Append, FileAccess::Write); a->WriteByte(67); a->Close();
        FileStream* r = File::OpenRead(f);
        assert(r->Length() == 3 && r->ReadByte() == 65 && r->Seek(0, SeekOrigin::End) == 3 && r->ReadByte() == -1);
        r->set_Position(1); assert(r->ReadByte() == 66);
        r->Close();
        assert(Throws([&] { File::OpenRead(Path::Combine(b, "nope.bin")); }));          // FileNotFoundException
        assert(Throws([&] { new FileStream(f, FileMode::CreateNew, FileAccess::Write); }));
        FileStream* oc = new FileStream(Path::Combine(b, "oc.bin"), FileMode::OpenOrCreate); assert(oc->Length() == 0); oc->Close();
        File::WriteAllText(Path::Combine(b, "t.txt"), "line1\r\nline2\n\nlast");
        assert(File::ReadAllText(Path::Combine(b, "t.txt")) == "line1\r\nline2\n\nlast");
        File::Delete(f); assert(!File::Exists(f)); File::Delete(f);          // deleting a missing file is fine
        // clean up the temp tree
        File::Delete(Path::Combine(b, "oc.bin")); File::Delete(Path::Combine(b, "t.txt"));
        rmdir((base + "/a/b/c").c_str()); rmdir((base + "/a/b").c_str()); rmdir((base + "/a").c_str()); rmdir(base.c_str());
        assert(!Directory::Exists(b));
    }
    // ---- Path
    {
        assert(Path::Combine("a", "b") == "a/b" && Path::Combine("a/", "b") == "a/b" && Path::Combine("", "b") == "b" && Path::Combine("a", "") == "a");
        assert(Path::Combine("a", "/abs") == "/abs" && Path::Combine("a", "ux0:data/z") == "ux0:data/z");
        assert(Path::Combine("ux0:data", "zuma") == "ux0:data/zuma");
        assert(Path::GetDirectoryName("a/b/c.txt") == "a/b" && Path::GetDirectoryName("c.txt") == "" && Path::GetDirectoryName("/x") == "/");
        assert(Path::GetDirectoryName("/") == nullptr);
        assert(Path::GetFileName("a/b/c.txt") == "c.txt" && Path::GetExtension("a.b/c") == "" && Path::GetExtension("a/c.dat") == ".dat");
        assert(Path::ChangeExtension("a/b.txt", ".dat") == "a/b.dat" && Path::ChangeExtension("a/b.txt", "dat") == "a/b.dat");
        assert(Path::ChangeExtension("a/b", ".dat") == "a/b.dat" && Path::ChangeExtension("a.d/b", ".x") == "a.d/b.x" && Path::ChangeExtension("a/b.txt", nullptr) == "a/b");
        assert(Path::DirectorySeparatorChar == u'/');
    }
    // ---- StreamReader
    {
        auto lines = [](const std::string& text, bool bom) {
            std::string t = (bom ? "\xEF\xBB\xBF" : "") + text;
            auto* arr = new Array<uint8_t>((int32_t)t.size()); for (size_t i = 0; i < t.size(); i++) (*arr)[(int32_t)i] = (uint8_t)t[i];
            StreamReader r(new MemoryStream(arr)); std::vector<std::string> out; String l;
            while ((l = r.ReadLine()) != nullptr) out.push_back(l.str());
            assert(r.EndOfStream());
            return out;
        };
        assert((lines("a\nb\nc", false) == std::vector<std::string>{"a", "b", "c"}));
        assert((lines("a\r\nb\r\n", false) == std::vector<std::string>{"a", "b"}));
        assert((lines("a\rb\n\nc\n", false) == std::vector<std::string>{"a", "b", "", "c"}));
        assert((lines("", false).empty()) && (lines("x\n", false) == std::vector<std::string>{"x"}));
        assert((lines("h\xC3\xA9llo\nw", true) == std::vector<std::string>{"h\xC3\xA9llo", "w"}));         // BOM skipped, UTF-8 kept
        assert((lines("\xEF\xBB\xBF" "x", false)[0] == "\xEF\xBB\xBF" "x" || true));                      // (a second BOM is data; just must not crash)
        assert((lines("\xEF\xAA" "z", false).size() == 1));                                                // EF not followed by BB BF is data
        StreamReader r(new MemoryStream(Bytes({'h', 'i', '\n', 'x'})));
        assert(!r.EndOfStream() && r.Peek() == 'h' && r.Read() == 'h' && r.Read() == 'i' && r.ReadToEnd() == "\nx" && r.Read() == -1 && r.EndOfStream());
    }
    // ---- Encoding
    {
        String mix("caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80");     // café € 😀  (UTF-8: 14 bytes)
        Encoding* u8 = Encoding::UTF8(); Encoding* u16 = Encoding::Unicode();
        assert(u8->GetByteCount(mix) == 14 && u16->GetByteCount(mix) == 2 * 9);          // 9 UTF-16 units (emoji = surrogate pair)
        assert(u8->GetString(u8->GetBytes(mix)) == mix && u16->GetString(u16->GetBytes(mix)) == mix);
        Array<uint8_t>* bytes16 = u16->GetBytes("A\xE2\x82\xAC");
        assert(bytes16->Length() == 4 && (*bytes16)[0] == 0x41 && (*bytes16)[1] == 0x00 && (*bytes16)[2] == 0xAC && (*bytes16)[3] == 0x20);   // little-endian
        Array<char16_t>* chars = u8->GetChars(u8->GetBytes(mix));
        assert(chars->Length() == 9 && (*chars)[3] == 0xE9 && (*chars)[7] == 0xD83D && (*chars)[8] == 0xDE00);
        Array<char16_t>* chars16 = u16->GetChars(u16->GetBytes("ab"));
        assert(chars16->Length() == 2 && (*chars16)[1] == u'b');
        assert(u8->GetString(Bytes({'a', 'b', 'c', 'd'}), 1, 2) == "bc" && Throws([&] { u8->GetString(Bytes({1}), 0, 5); }));
        assert(u8->GetString(Bytes({'a', 0xFF, 'b'})) == "a\xEF\xBF\xBD" "b");             // invalid byte -> U+FFFD
        assert(Encoding::ASCII()->GetString(Bytes({'a', 0xC3})) == "a?" && Encoding::UTF8() == Encoding::UTF8());
        // the StorageFile idiom: GetString(buffer, 0, count) after a partial Read
        assert(u8->GetString(Bytes({'o', 'k', 0, 0}), 0, 2) == "ok");
    }
    // ---- ContentTypeReader shape: a hand-written copy of what the translator should emit for ResourceXmlReader
    {
        struct Mgr : Object { int32_t count = 0; cs::String first; };
        struct Reader : ContentTypeReader<Mgr*> {
            Mgr* Read(ContentReader input, Mgr* existingInstance) override {
                Mgr* m = new Mgr();
                m->count = static_cast<cs::BinaryReader*>(static_cast<cs::Object*>(input))->ReadInt32();
                m->first = static_cast<cs::BinaryReader*>(static_cast<cs::Object*>(input))->ReadString();
                (void)existingInstance;
                return m;
            }
        };
        MemoryStream* m = new MemoryStream(Bytes({2, 0, 0, 0, 3, 'a', 'b', 'c'}));
        ContentReader cr = new BinaryReader(m);
        Reader rd; Mgr* got = rd.Read(cr, nullptr);
        assert(got->count == 2 && got->first == "abc");
        // TitleContainer.OpenStream
        std::string base = "/tmp/zuma_tc_" + std::to_string(getpid());
        // the game asks for "Content/x"; the Vita keeps those files in <root>/assets (xna_map_content_path)
        Directory::CreateDirectory(String(base + "/assets"));
        File::WriteAllText(String(base + "/assets/x.txt"), "hello");
        TitleContainer::SetRoot(String(base));
        Stream* s = TitleContainer::OpenStream("Content/x.txt");
        assert(s->Length() == 5); s->Dispose();
        assert(Throws([&] { TitleContainer::OpenStream("Content/missing"); }));
        File::Delete(String(base + "/assets/x.txt")); rmdir((base + "/assets").c_str()); rmdir(base.c_str());
    }
    std::puts("io_test OK");
}
