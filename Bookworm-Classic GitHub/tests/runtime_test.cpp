#include "../runtime/cs_runtime.h"
#include <cassert>
#include <type_traits>
int main() {
    // List / Dictionary / Array basics
    auto* l = new cs::List<int>();
    l->Add(3); l->Add(5); l->Insert(1, 4);
    assert(l->Count() == 3 && (*l)[1] == 4);
    assert(l->IndexOf(5) == 2 && l->Contains(3) && !l->Contains(9));
    l->RemoveAt(0); assert((*l)[0] == 4);
    assert(l->Remove(5) && !l->Remove(5));
    int sum = 0; for (int e : *l) sum += e; assert(sum == 4);
    auto* d = new cs::Dictionary<cs::String, int>();
    d->Add("a", 1); (*d)["b"] = 2;
    int out = 0;
    assert(d->TryGetValue("b", out) && out == 2 && d->ContainsKey("a") && d->Count() == 2);
    auto* a = new cs::Array<float>(4);
    (*a)[2] = 1.5f; assert(a->Length() == 4 && (*a)[2] == 1.5f);

    // bool containers (std::vector<bool> would not compile here)
    auto* lb = new cs::List<bool>();
    lb->Add(true); lb->Add(false); (*lb)[1] = true;
    bool& ref = (*lb)[0]; ref = false;
    assert(lb->Count() == 2 && !(*lb)[0] && (*lb)[1]);
    int trues = 0; for (bool b : *lb) if (b) trues++; assert(trues == 1);
    auto* ab = new cs::Array<bool>(3);
    assert(!(*ab)[0]); (*ab)[2] = true; assert((*ab)[2] && ab->Length() == 3);
    auto* empty = new cs::List<bool>(); int n = 0; for (bool b : *empty) { (void)b; n++; } assert(n == 0);

    // Math: mixed argument types, double-only transcendental functions
    static_assert(std::is_same<decltype(cs::Math::Max(1, 2.5f)), float>::value, "int,float -> float");
    static_assert(std::is_same<decltype(cs::Math::Min(1, 2L)), long>::value, "int,long -> long");
    static_assert(std::is_same<decltype(cs::Math::Sin(1.0f)), double>::value, "Sin returns double like .NET");
    assert(cs::Math::Max(1, 2.5f) == 2.5f && cs::Math::Min(3, 2.5f) == 2.5f);
    assert(cs::Math::Abs(-2) == 2 && cs::Math::Abs(-2.5f) == 2.5f && cs::Math::Max(1, 7) == 7);
    assert(cs::Math::Round(2.5) == 2.0 && cs::Math::Round(3.5) == 4.0);
    assert(std::fabs(cs::Math::Sin(0.5) - std::sin(0.5)) < 1e-15);

    // String: real null state
    cs::String ns; assert(ns == nullptr && ns.IsNull());
    cs::String e(""); assert(e != nullptr && !(ns == e));
    cs::String x = nullptr; x += "ab"; assert(x == "ab" && x != nullptr);
    assert(cs::ToStr(42) == "42" && cs::ToStr(true) == "True" && cs::ToStr(ns) == "");
    assert((ns + "q") == "q" && cs::Str::Length("abc") == 3 && cs::Str::IsNullOrEmpty(ns));

    // Object virtuals, exceptions, finally
    struct Foo : cs::Object { int v = 7; cs::String ToString() override { return "Foo"; } };
    cs::Object* o = new Foo(); assert(o->ToString() == "Foo" && o->Equals(o));
    std::string order;
    try {
        cs::Finally fin([&]() { order += "F"; });
        try { cs::Throw("boom"); order += "X"; } catch (cs::Exception& ex) { order += "C"; assert(ex.Message == "boom"); }
        order += "A";
    } catch (...) { order += "!"; }
    assert(order == "CAF");
    std::puts("runtime_test OK");
}
