// Hand-written C++ in the shapes Cs2Cpp v0.4 is meant to emit for the new constructs. Not translator output.
#include "../runtime/cs_runtime.h"
#include <cassert>
#include <cstdio>

struct Pt { int32_t X = 0, Y = 0; };
enum class Mode : int32_t { A, B };
using Handler = std::function<void(int32_t, cs::String)>;        // forward.h: using Handler = std::function<...>;
using Counter_Cb = std::function<int32_t(Pt)>;                   // nested delegate -> Outer_Name

struct Thing : cs::Object {
    int32_t mHits = 0;
    float mAlpha_ = 1.0f;
    float get_Alpha() { return mAlpha_; }
    void set_Alpha(float v) { mAlpha_ = v; }
    Handler mHandler;
    int32_t last = 0;
    void OnEvent(int32_t a, cs::String) { last = a; }
    void Draw(int32_t x, bool gray = false, bool dim = false, int32_t z = 7) { last = x + (gray ? 100 : 0) + (dim ? 10 : 0) + z; }
    void Wire() { mHandler = [=](auto&&... a_) { return OnEvent(std::forward<decltype(a_)>(a_)...); }; }
};

int main()
{
    // arrays
    cs::Array<int32_t>* a = cs::MakeArray<int32_t>({ static_cast<int32_t>(1), static_cast<int32_t>(2), static_cast<int32_t>(3) });
    assert(a->Length() == 3 && (*a)[2] == 3);
    cs::Array<cs::Array<float>*>* jag = new cs::Array<cs::Array<float>*>(3);          // new float[3][]
    assert((*jag)[0] == nullptr);
    (*jag)[1] = new cs::Array<float>(4);
    cs::Array2D<int32_t>* g = new cs::Array2D<int32_t>(2, 3);                          // new int[2, 3]
    (*g)(1, 2) = 9;
    assert((*g)(1, 2) == 9 && g->GetLength(0) == 2 && g->GetLength(1) == 3 && g->Length() == 6);
    cs::Array2D<float>* m = cs::MakeArray2D<float>({ { 1.0f, 2.0f }, { 3.0f, 4.0f } });
    assert((*m)(1, 0) == 3.0f);
    cs::Array<bool>* flags = cs::MakeArray<bool>({ true, false });
    assert((*flags)[0] && !(*flags)[1]);
    cs::Array<int32_t>* c = a->Clone(); (*c)[0] = 42; assert((*a)[0] == 1);
    cs::ArrayUtil::Copy(a, 0, c, 1, 2); assert((*c)[1] == 1 && (*c)[2] == 2);

    // default literal
    Pt p = Pt{}; cs::String s = cs::String(nullptr); Thing* t0 = nullptr; Mode md = Mode{};
    assert(p.X == 0 && s.IsNull() && t0 == nullptr && md == Mode::A);

    // named arguments: Draw(5, dim: true)  ->  Draw(5, false, true)
    Thing* t = new Thing();
    t->Draw(5, false, true);  assert(t->last == 5 + 10 + 7);
    t->Draw(5, true, false, 1); assert(t->last == 5 + 100 + 1);

    // property compound assignment and ++
    t->set_Alpha(t->get_Alpha() + 2.0f); assert(t->get_Alpha() == 3.0f);
    t->set_Alpha(t->get_Alpha() - 1);    assert(t->get_Alpha() == 2.0f);

    // delegates: alias, method group -> lambda, Invoke -> call, null check
    assert(t->mHandler == nullptr);
    t->Wire();
    assert(t->mHandler != nullptr);
    t->mHandler(77, cs::String("x"));
    assert(t->last == 77);
    Counter_Cb cb = [](Pt q) { return q.X * 2; };
    assert(cb(Pt{ 4, 0 }) == 8);

    // collection / object initializers (immediately-invoked lambdas)
    cs::List<int32_t>* list = ([&]() { auto init0_ = new cs::List<int32_t>(); init0_->Add(1); init0_->Add(2); return init0_; }());
    assert(list->Count() == 2);
    cs::Dictionary<int32_t, cs::String>* dict = ([&]() { auto init1_ = new cs::Dictionary<int32_t, cs::String>(); init1_->Add(1, cs::String("one")); init1_->Add(2, cs::String("two")); return init1_; }());
    cs::String got = cs::String(nullptr);
    bool ok = dict->TryGetValue(2, got);                               // out var got  ->  hoisted: cs::String got{};
    assert(ok && got == cs::String("two"));
    Thing* t2 = ([&]() { auto init2_ = new Thing(); init2_->mHits = 3; init2_->set_Alpha(0.5f); return init2_; }());
    assert(t2->mHits == 3 && t2->get_Alpha() == 0.5f);
    Pt ps = ([&]() { auto init3_ = Pt(); init3_.X = 7; return init3_; }());
    assert(ps.X == 7);

    // ref local: ref Pt r = ref arr[i];
    cs::Array<Pt>* pts = new cs::Array<Pt>(2);
    Pt& r = (*pts)[1]; r.Y = 5;
    assert((*pts)[1].Y == 5);

    // interpolated strings and ToStr overloads
    int16_t sh = 12; uint8_t by = 3; Mode mm = Mode::B; char16_t ch = u'z';
    cs::String str = (cs::String("") + cs::String("hp ") + cs::ToStr(sh) + cs::String("/") + cs::ToStr(by) + cs::String(" ") + cs::ToStr(mm) + cs::ToStr(ch) + cs::ToStr(t));
    assert(str == cs::String("hp 12/3 1zObject"));
    cs::String ns = cs::Coalesce(cs::String(nullptr), cs::String("dflt")); assert(ns == cs::String("dflt"));

    printf("v0.4 shapes ok\n");
    return 0;
}
