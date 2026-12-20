// Hand-written C++ in the exact SHAPES that Cs2Cpp v0.2 emits for the constructs that earlier review found broken.
// It is not translator output (nobody has run the translator yet); it proves the shapes compile against the runtime.
#include "../runtime/cs_runtime.h"
#include <cassert>

enum class Kind : int32_t { None, Red = 1, Blue = 4 };
inline constexpr Kind operator|(Kind a, Kind b) { return (Kind)((int32_t)a | (int32_t)b); }
inline constexpr Kind operator&(Kind a, Kind b) { return (Kind)((int32_t)a & (int32_t)b); }
inline constexpr Kind operator~(Kind a) { return (Kind)(~(int32_t)a); }
inline Kind& operator|=(Kind& a, Kind b) { return a = a | b; }
inline constexpr bool operator==(Kind a, int b) { return (int)a == b; }
inline constexpr bool operator!=(Kind a, int b) { return (int)a != b; }

struct Pt                       // struct: free operators, no override on Equals/ToString
{
    float X; float Y;
    Pt() = default;
    Pt(float x, float y) : X(x), Y(y) {}
    bool Equals(cs::Object* o);
    cs::String ToString();
};
bool Pt::Equals(cs::Object*) { return false; }
cs::String Pt::ToString() { return "pt"; }
Pt operator+(Pt a, Pt b) { return Pt(a.X + b.X, a.Y + b.Y); }

struct Base : public cs::Object // root class derives cs::Object so 'override' below is legal
{
    int32_t Id = 1;
    virtual int32_t Score();
    cs::String ToString() override;
    int32_t GetHashCode() override;
    bool Equals(cs::Object* obj) override;
    static bool op_Equality(Base* a, Base* b);       // class operator== becomes a static method
    static bool op_Inequality(Base* a, Base* b);
};
int32_t Base::Score() { return Id; }
cs::String Base::ToString() { return "Base"; }
int32_t Base::GetHashCode() { return Id; }
bool Base::Equals(cs::Object* obj) { return this == obj; }
bool Base::op_Equality(Base* a, Base* b) { return a->Id == b->Id; }
bool Base::op_Inequality(Base* a, Base* b) { return !(a->Id == b->Id); }

struct Holder;                  // header initializer needs the full type: translator now includes its header
struct Part : public cs::Object { int32_t n = 3; };
struct Holder : public Base
{
    Part* part = new Part();                          // = new Part()  (Part is complete here)
    cs::List<bool>* flags = new cs::List<bool>();
    cs::Array<bool>* seen = new cs::Array<bool>(4);
    cs::String Name;                                  // C# default null
    static int32_t Count;
    static void cctor();                              // static constructor, run by cs_run_static_ctors()
    int32_t Score() override;
    int32_t Risky(int32_t i);
};
int32_t Holder::Count;
void Holder::cctor() { Count = 100; }
int32_t Holder::Score()
{
    return (Base::Score() + 1);                       // base.Score() -> Base::Score()
}
int32_t Holder::Risky(int32_t i)
{
    int32_t r = 0;
    {
        cs::Finally fin_0([&]()
        {
            r += 1000;
        });
        try
        {
            if ((i < 0)) cs::Throw("throw");
            r = i;
        }
        catch (cs::Exception& e)
        {
            r = -1;
        }
    }
    return r;
}
void cs_run_static_ctors() { Holder::cctor(); }

int main()
{
    cs_run_static_ctors();
    assert(Holder::Count == 100);
    auto* a = new Holder(); auto* b = new Holder();
    assert(Base::op_Equality(a, b) && !Base::op_Inequality(a, b));      // (a == b) on classes
    assert(a->Score() == 2 && a->ToString() == "Base" && a->Equals(a));
    assert(a->flags->Count() == 0 && a->seen->Length() == 4 && a->part->n == 3);
    assert(a->Name == nullptr);                                         // (Name == null)
    cs::String s = nullptr; assert(s == nullptr);
    assert(a->Risky(5) == 1005 && a->Risky(-1) == 999);                 // catch + finally both ran
    Kind k = Kind::Red; k |= Kind::Blue;
    assert((k & Kind::Blue) != 0 && (k & ~Kind::Red) == Kind::Blue);    // (flags & X) != 0, ~X
    float f = (float)cs::Math::Sin(1.0f) + (float)cs::Math::Max(2, 3.5f);
    assert(f > 4.3f);
    Pt p = Pt(1, 2) + Pt(3, 4); assert(p.X == 4);
    std::puts("pattern_test OK");
}
