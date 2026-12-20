#include "cs_runtime.h"
#include "cs_io.h"
#include "cs_resources.h"
#include <cassert>
using namespace cs;
struct Cmp { static Cmp* Instance; int Compare(int a, int b) { return b - a; } };
Cmp* Cmp::Instance = new Cmp();
int main() {
    Stack<int>* st = new Stack<int>(); st->push_back(3); assert(!st->empty() && st->back() == 3); st->pop_back(); assert(st->empty());
    DateTime dt(2024, 2, 29, 13, 5, 9, 0, 0);
    assert(dt.Year() == 2024 && dt.Month() == 2 && dt.Day() == 29 && dt.Hour() == 13 && dt.Minute() == 5 && dt.Second() == 9);
    assert(Fmt(dt, String("yyyy-MM-dd HH:mm:ss")).str() == "2024-02-29 13:05:09");
    assert(DateTimeOffset::UtcNow().ToUnixTimeSeconds() > 1700000000);
    assert(Stopwatch::GetTimestamp() > 0 && GC::CollectionCount(0) == 0);
    assert(Str::EndsWith(String("a.LPROJ"), String(".lproj"), 5));
    auto* ch = MakeArray<char16_t>({u' ', u'x'});
    assert(Str::Trim(String(" xhix "), ch).str() == "hi");
    auto* sp = Str::Split(String("a;;b: c"), u';', 3); assert(sp->Length() == 2);
    assert(Str::LastIndexOfAny(String("a/b\\c"), MakeArray<char16_t>({u'/', u'\\'})) == 3);
    assert(Str::CompareOrdinal(String("xxabc"), 2, String("abcd"), 0, 3) == 0);
    auto* l = new List<String>(); l->Add(String("a")); l->Add(String("b")); l->Add(String("c"));
    assert(Str::Join(String("-"), l->GetRange(1, 2)).str() == "b-c");
    auto* li = new List<int>(); li->Add(1); li->Add(5); li->Add(9);
    assert(li->BinarySearch(5) == 1 && li->BinarySearch(6) == ~2);
    auto* ob = li->OrderBy([](int x) { return -x; }); assert((*ob)[0] == 9);
    auto* lc = new List<char16_t>(); lc->AddRange(String("hey")); assert(lc->Count() == 3);
    auto* arr = MakeArray<int>({4, 5, 6}); assert(ArrayUtil::IndexOf(arr, 5) == 1); ArrayUtil::Fill(arr, 7); assert((*arr)[2] == 7); ArrayUtil::Clear(arr); assert((*arr)[0] == 0);
    auto* cv = ArrayUtil::ConvertAll(Str::Split(String("1,2"), u','), [=](auto&&... a_) { return Int32::Parse(std::forward<decltype(a_)>(a_)...); }); assert((*cv)[1] == 2);
    assert(String(u' ', 3).str() == "   ");
    assert(BitConverter::Int64BitsToDouble(BitConverter::DoubleToInt64Bits(1.5)) == 1.5);
    auto* d = new Dictionary<int, int>(); d->Add(1, 2); auto* d2 = new Dictionary<int, int>(d); assert(d2->ContainsKey(1));
    auto* ss = new SortedSet<int>(Cmp::Instance); ss->Add(1); ss->Add(2); assert(*ss->begin() == 2);
    auto* sd = new SortedDictionary<int, int>(Cmp::Instance); sd->Add(1, 1); sd->Add(2, 2);
    MemoryStream* ms = new MemoryStream(); ms->Seek(0ll, 0); assert(ms->GetBuffer()->Length() == 0);
    FileStream* fs = new FileStream(String("/tmp/r8_x.bin"), 2, 2); fs->Close();
    assert(Path::GetFileNameWithoutExtension(String("/a/b.txt")).str() == "b");
    assert(File::GetLastWriteTime(String("/tmp/r8_x.bin")).ToFileTime() > 0);
    assert(Directory::GetCurrentDirectory().Length() > 0 && !OperatingSystem::IsBrowser());
    assert(((Object*)new Boxed<double>(0.0)) != nullptr);
    assert(Int32::Parse(String("ff"), 515, nullptr) == 255 && Int32::Parse(String("12"), 7, nullptr) == 12);
    int64_t lv; assert(Int64::TryParse(String("5"), 7, nullptr, lv) && lv == 5);
    assert(Convert::ToDouble((Object*)new Boxed<double>(2.5), (void*)nullptr) == 2.5);
    { auto* l2 = new List<int>(); for (int i = 0; i < 6; i++) l2->Add(i); assert(l2->RemoveAll([](int x) { return x % 2 == 0; }) == 3 && l2->Count() == 3); l2->RemoveLast(); assert(l2->Count() == 2); }
    { auto* a1 = MakeArray<int>({1, 2}); auto* a2 = MakeArray<int>({0, 0, 0}); a1->CopyTo(a2, 1); assert((*a2)[2] == 2); }
    assert(String("abc").length() == 3 && Int32::Parse(String("7"), (void*)nullptr) == 7 && Single::Parse(String("1.5"), (void*)nullptr) == 1.5f);
    uint32_t uv; assert(UInt32::TryParse(String("ff"), 515, nullptr, uv) && uv == 255);
    assert(Char::ConvertFromUtf32(65).str() == "A"); GC::SuppressFinalize(l);
    DateTimeOffset dto = DateTimeOffset::FromUnixTimeSeconds(1700000000); assert(dto.dt.Year() == 2023 && dto.ToUnixTimeSeconds() == 1700000000 && dto.dt.DayOfYear() == 318);
    assert(Fmt(dto.LocalDateTime(), String("dddd MMMM dd, yyyy hh:mmtt")).str() == "Tuesday November 14, 2023 10:13PM");
    assert(Convert::FromBase64String(Convert::ToBase64String(MakeArray<uint8_t>({1, 2, 3, 4})))->Length() == 4);
    { auto* ss2 = new SortedSet<int>(); for (int i = 0; i < 10; i++) ss2->Add(i); assert(ss2->GetViewBetween(3, 5)->Count() == 3); }
    { Thread* th = new Thread([=](auto&&... a_) { return 1; }); (void)th; }
    File::WriteAllText(String("/tmp/r8_l.txt"), String("a\r\nb\n"), (void*)nullptr); assert(File::ReadAllLines(String("/tmp/r8_l.txt"))->Length() == 2);
    puts("r8 ok"); return 0;
}
