// HashSet / SortedSet / SortedDictionary / IComparer checks (Bookworm runtime additions)
#include "cs_runtime.h"
#include <cstdio>
using namespace cs;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

struct Peg : Object { int id; explicit Peg(int i) : id(i) {} };
struct Pos { int y; int CompareTo(Pos o) { return y < o.y ? -1 : (y > o.y ? 1 : 0); } };
struct PegCmp : IComparer<Peg*> { int Compare(Peg* a, Peg* b) override { return b->id - a->id; } };   // descending

int main() {
    // HashSet: insertion order, removal, RemoveWhere, ignore-case strings
    HashSet<Peg*>* hs = new HashSet<Peg*>();
    Peg* a = new Peg(1); Peg* b = new Peg(2); Peg* c = new Peg(3);
    CHECK(hs->Add(a)); CHECK(hs->Add(b)); CHECK(hs->Add(c)); CHECK(!hs->Add(b));
    CHECK(hs->Count() == 3);
    int order = 0; for (Peg* p : *hs) order = order * 10 + p->id; CHECK(order == 123);
    CHECK(hs->Remove(b)); CHECK(!hs->Contains(b)); CHECK(hs->Count() == 2);
    CHECK(hs->RemoveWhere([&](Peg* p) { return p != c; }) == 1); CHECK(hs->Count() == 1 && hs->Contains(c));
    HashSet<String>* hi = new HashSet<String>(StringComparer::OrdinalIgnoreCase());
    CHECK(hi->Add(String("Hello"))); CHECK(!hi->Add(String("HELLO"))); CHECK(hi->Contains(String("hello")));
    auto en = hi->GetEnumerator(); CHECK(en.MoveNext()); CHECK(en.Current() == String("Hello")); CHECK(!en.MoveNext());

    // SortedSet<int>, Min/Max, Reverse, copy, RemoveWhere
    SortedSet<int>* ss = new SortedSet<int>();
    ss->Add(5); ss->Add(1); ss->Add(3); CHECK(!ss->Add(3));
    CHECK(ss->Min() == 1 && ss->Max() == 5 && ss->Count() == 3);
    int s = 0; for (int x : *ss) s = s * 10 + x; CHECK(s == 135);
    List<int>* rev = ss->Reverse(); CHECK(rev->Count() == 3 && (*rev)[0] == 5 && (*rev)[2] == 1);
    SortedSet<int>* cp = new SortedSet<int>(ss); CHECK(cp->Count() == 3); CHECK(cp->Remove(1)); CHECK(ss->Contains(1));
    CHECK(ss->RemoveWhere([](int x) { return x > 2; }) == 2 && ss->Count() == 1);
    List<int>* asList = new List<int>(cp); CHECK(asList->Count() == 2);
    // SortedSet<String> ignore case / ordinal
    SortedSet<String>* si = new SortedSet<String>(StringComparer::OrdinalIgnoreCase());
    si->Add(String("b")); si->Add(String("A")); si->Add(String("B")); CHECK(si->Count() == 2);
    std::string first = (*si->begin()).str(); CHECK(first == "A");
    // IComparer-driven + CompareTo-driven
    SortedSet<Peg*>* sp = new SortedSet<Peg*>(new PegCmp());
    sp->Add(a); sp->Add(b); sp->Add(c); CHECK(sp->Min() == c && sp->Max() == a);
    SortedSet<Pos>* sv = new SortedSet<Pos>(); sv->Add(Pos{9}); sv->Add(Pos{2}); CHECK(sv->Min().y == 2);

    // SortedDictionary
    SortedDictionary<String, int>* sd = new SortedDictionary<String, int>(StringComparer::OrdinalIgnoreCase());
    sd->Add(String("beta"), 2); (*sd)[String("Alpha")] = 1; (*sd)[String("BETA")] = 22;
    CHECK(sd->Count() == 2); int v = 0; CHECK(sd->TryGetValue(String("beta"), v) && v == 22);
    std::string keys; for (auto kv : *sd) keys += kv.Key().str() + ","; CHECK(keys == "Alpha,beta,");
    CHECK(sd->Keys()->Count() == 2 && (*sd->Values())[0] == 1);
    CHECK(sd->Remove(String("ALPHA")) && !sd->ContainsKey(String("alpha")));
    SortedDictionary<int, int>* si2 = new SortedDictionary<int, int>(); (*si2)[3] = 30; (*si2)[1] = 10;
    SortedDictionary<int, int>* si3 = new SortedDictionary<int, int>(si2); CHECK(si3->Count() == 2);
    auto e2 = si3->GetEnumerator(); CHECK(e2.MoveNext() && e2.Current().Key() == 1);
    if (!fails) printf("sets_test OK\n");
    return fails;
}
