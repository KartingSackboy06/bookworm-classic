#include "cs_runtime.h"
#include "cs_resources.h"
#include <cassert>
struct IM { virtual ~IM() {} };
struct S : IM { int x = 0; S() {} S(int v) : x(v) {} };
int main() {
    cs::Event<std::function<void(int)>> ev;
    assert(ev == nullptr);
    int sum = 0;
    ev += [&](int a) { sum += a; };
    assert(ev != nullptr);
    ev(5); ev(6);
    assert(sum == 11);
    IM* i = new S(7);
    S s = cs::Unbox<S>(i);
    assert(s.x == 7);
    S t; assert(cs::UnboxTo(i, t) && t.x == 7);
    cs::Object* o = new cs::Boxed<int>(3);
    assert(cs::Unbox<int>(o) == 3);
    assert(cs::Single::Parse(cs::String("1.5"), 0, 0) == 1.5f);
    assert(cs::Int32::Parse(cs::String("42"), 0, 0) == 42);
    int ran = 0;
    cs::Thread th([&] { ran = 1; }); th.Start();
    assert(ran == 1);
    cs::ManualResetEvent m(true); assert(m.state);
    cs::Uri u(cs::String("http://x")); (void)u;
    puts("v08 ok");
}
// appended checks
struct V09 { V09() { cs::List<int> l; cs::Array<int> a(2); a[0]=1; a[1]=2; l.AddRange(&a); if (l.Count()!=2) abort();
  cs::Console::WriteLine(cs::String("x {0}"), 5); } } v09_;
struct D1 : cs::IDisposable { int* c; D1(int* x):c(x){} void Dispose() override { (*c)++; } };
struct V10 { V10() {
  int n = 0; D1* d = new D1(&n); { cs::Finally f([&]{ cs::DisposeObj(d); }); } if (n != 1) abort();
  int z = 3; { cs::Finally f([&]{ cs::DisposeObj(z); }); }
  cs::Queue<int> q; q.Enqueue(4); if (q.First() != 4) abort();
  cs::Dictionary<cs::String,int> dd; dd.Add(cs::String("a"), 1); if (dd.First().Value() != 1) abort();
  cs::IList<int>* il = new cs::List<int>(); (void)il;
  cs::Array<int> ar(3); if (ar.Count() != 3) abort();
} } v10_;
struct V11 { V11() {
  cs::Array<char16_t> a(3); a[0]=u'a'; a[1]=u'b'; a[2]=0x00e9; cs::String s(&a); if (s.Length()<3) abort();
  cs::Dictionary<cs::KeyValuePair<cs::String,cs::String>,int> d; d.Add(cs::KeyValuePair<cs::String,cs::String>(cs::String("a"),cs::String("b")),1);
  if (!d.ContainsKey(cs::KeyValuePair<cs::String,cs::String>(cs::String("a"),cs::String("b")))) abort();
  if (cs::Str::Compare(cs::String("xabc"),1,cs::String("abc"),0,3)!=0) abort();
  cs::Object* o = new cs::Array<int>(2); (void)o;
  cs::Array<int> q(3); q[0]=3;q[1]=1;q[2]=2; cs::ArrayUtil::Sort(&q); if(q[0]!=1) abort();
  cs::Buffer::SetByte(&q,0,9);
  cs::Thread th2(std::function<void(cs::Object*)>([](cs::Object*){})); th2.Start(cs::String("g"));
} } v11_;
struct V12 { V12() { cs::Array<char16_t>* ca = cs::Str::ToCharArray(cs::String("h\xc3\xa9y")); if (ca->Length()!=3 || (*ca)[1]!=0xe9) abort(); cs::String back(ca); if (!(back == cs::String("h\xc3\xa9y"))) abort(); int n=0; for (char16_t c : (*ca)) { (void)c; n++; } if(n!=3) abort(); } } v12_;
