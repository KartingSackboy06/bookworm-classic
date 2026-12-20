// cs_runtime.h - minimal C++ stand-ins for the .NET types the Zuma code uses.  v0.7
// Reference types (List, Dictionary, Array, user classes) are used through raw pointers, matching what the
// translator emits. Nothing is freed yet (see HANDOFF.md, open decisions). Needs C++17 and exceptions enabled.
#pragma once
#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <stdexcept>
#include <cctype>
#include <string>
#include <unordered_map>
#include <algorithm>
#include <typeinfo>
#include <functional>
#include <initializer_list>
#include <utility>
#include <type_traits>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <chrono>
#ifdef __vita__
int bookworm_local_utc_offset_seconds();   // platform/bookworm_native.cpp
#endif
#include <initializer_list>

namespace cs {

template <class T> struct Array;

// C# string with a real null state (null != ""). Concatenation and ToStr treat null as "".
// UTF-8 inside for now; revisit if the game needs real UTF-16 behavior.
class String {
    std::string s_;
    bool null_;
public:
    String() : null_(true) {}
    String(std::nullptr_t) : null_(true) {}
    String(const char* c) : s_(c ? c : ""), null_(c == nullptr) {}
    String(const std::string& s) : s_(s), null_(false) {}
    String(std::string&& s) : s_(std::move(s)), null_(false) {}
    String(char16_t c, int count) : null_(false) { for (int i = 0; i < count; i++) { if (c < 0x80) s_ += (char)c; else if (c < 0x800) { s_ += (char)(0xC0 | (c >> 6)); s_ += (char)(0x80 | (c & 0x3F)); } else { s_ += (char)(0xE0 | (c >> 12)); s_ += (char)(0x80 | ((c >> 6) & 0x3F)); s_ += (char)(0x80 | (c & 0x3F)); } } }
    String(Array<char16_t>* chars);                          // new string(char[])
    String(Array<char16_t>* chars, int start, int len);      // new string(char[], start, len)
    bool IsNull() const { return null_; }
    const std::string& str() const { return s_; }
    const char* c_str() const { return s_.c_str(); }
    int Length() const { return (int)s_.size(); }
    int length() const { return (int)s_.size(); }   // the game's own C++-style call
    char16_t operator[](int i) const { return (char16_t)(unsigned char)s_[i]; }
    String& operator+=(const String& o) { s_ += o.s_; null_ = false; return *this; }
    friend String operator+(const String& a, const String& b) { return String(a.s_ + b.s_); }
    friend bool operator==(const String& a, const String& b) { return a.null_ == b.null_ && a.s_ == b.s_; }
    friend bool operator!=(const String& a, const String& b) { return !(a == b); }
    friend bool operator==(const String& a, std::nullptr_t) { return a.null_; }
    friend bool operator!=(const String& a, std::nullptr_t) { return !a.null_; }
    friend bool operator<(const String& a, const String& b) { return a.s_ < b.s_; }
};

struct ReferenceEqualityComparer;
struct Object {
    virtual ~Object() {}
    virtual bool Equals(Object* o) { return this == o; }
    virtual int32_t GetHashCode() { return (int32_t)(((uintptr_t)this) >> 3); }
    virtual String ToString() { return String("Object"); }
};

// A boxed C# struct (object o = someStruct). Structs are plain C++ values, so boxing wraps a copy.
template <class T> struct Boxed : Object {
    T v;
    explicit Boxed(const T& x) : v(x) {}
    String ToString() override;
};
// Stack box for a call argument that is only used during the call (e.g. x.Equals(structValue)): no heap, no leak.
// The temporary lives until the end of the full expression.
template <class T> Boxed<T>* BoxTmp(Boxed<T>&& b) { return &b; }
// A pointer to a temporary struct, valid until the end of the full expression (struct passed for a user-interface parameter).
template <class T> T* TmpPtr(T&& t) { return &t; }
// 'o is T t' for a struct T
template <class T> bool UnboxTo(Object* o, T& out) {
    Boxed<T>* b = dynamic_cast<Boxed<T>*>(o);
    if (!b) return false;
    out = b->v;
    return true;
}

// Every C# exception type collapses to this one; catch clauses are emitted as catch (cs::Exception&).
struct Exception : Object {
    String Message_;
    Exception() {}
    explicit Exception(const String& m) : Message_(m) {}
    String Message() const { return Message_; }        // C# ex.Message (library properties are emitted as Name())
    Exception* operator->() { return this; }           // a catch variable is a value here; the translator writes ex->Message()
};

// C# 'new T()' where T is a generic parameter: a class instance (T is a pointer type) or a default-constructed struct/value.
template <class T> inline T NewT() {
    if constexpr (std::is_pointer<T>::value) return new typename std::remove_pointer<T>::type();
    else return T();
}

[[noreturn]] inline void Throw(const char* what) { throw Exception(String(what)); }

// '(T)o' where o is object and T is a struct
template <class T> T Unbox(Object* o) {
    Boxed<T>* b = dynamic_cast<Boxed<T>*>(o);
    if (!b) Throw("InvalidCastException");
    return b->v;
}

// '(S)iface' / 'iface is S s' where S is a struct deriving from a user interface I (boxed as 'new S(v)')
template <class T, class I> T Unbox(I* o) {
    T* p = dynamic_cast<T*>(o);
    if (!p) Throw("InvalidCastException");
    return *p;
}
template <class T, class I> bool UnboxTo(I* o, T& out) {
    T* p = dynamic_cast<T*>(o);
    if (!p) return false;
    out = *p;
    return true;
}

// C# 'event' field: a multicast list of delegates. '-=' removes nothing for lambdas (std::function cannot be compared).
template <class F> struct Event {
    std::vector<F> h;
    Event& operator+=(const F& f) { if (f) h.push_back(f); return *this; }
    Event& operator-=(const F&) { return *this; }
    template <class... A> void operator()(A&&... a) { auto c = h; for (auto& f : c) f(a...); }
    bool operator==(std::nullptr_t) const { return h.empty(); }
    bool operator!=(std::nullptr_t) const { return !h.empty(); }
    explicit operator bool() const { return !h.empty(); }
};

// using / using var: Dispose() when the object has one
template <class T> auto DisposeObj(T* p) -> decltype(p->Dispose(), void()) { if (p) p->Dispose(); }
template <class T> void DisposeObj(const T&) {}

// a ?? b for strings (b is evaluated eagerly; the translator only uses this for string operands)
inline String Coalesce(const String& a, const String& b) { return a.IsNull() ? b : a; }

// Emulates C# 'finally': the translator wraps the try in a block and declares one of these first.
struct Finally {
    std::function<void()> f;
    explicit Finally(std::function<void()> fn) : f(std::move(fn)) {}
    Finally(const Finally&) = delete;
    Finally& operator=(const Finally&) = delete;
    ~Finally() { if (f) f(); }
};

inline String ToStr(const String& s) { return s.IsNull() ? String("") : s; }
inline String ToStr(const char* s) { return String(s ? s : ""); }
inline String ToStr(bool v) { return String(v ? "True" : "False"); }
inline String ToStr(int32_t v) { return String(std::to_string(v)); }
inline String ToStr(uint32_t v) { return String(std::to_string(v)); }
inline String ToStr(int64_t v) { return String(std::to_string(v)); }
inline String ToStr(uint64_t v) { return String(std::to_string(v)); }
String FloatToStr(double v, bool isFloat);
inline String ToStr(float v) { return FloatToStr(v, true); }
inline String ToStr(double v) { return FloatToStr(v, false); }
inline String ToStr(char16_t c) { return String(std::string(1, (char)c)); }   // ASCII only for now
inline String ToStr(Object* o) { return o ? o->ToString() : String(""); }
// the other integer widths and enums (enum names via EnumTable)
template <class T, class = typename std::enable_if<std::is_integral<T>::value && !std::is_same<T, bool>::value>::type>
String ToStr(T v) { return ToStr((int64_t)v); }
// each translated enum header specializes EnumTable<E> with its member names; unknown values and undeclared tables print the number
template <class E> struct EnumTable { static const char* name(int64_t) { return nullptr; } };
template <class E, class = typename std::enable_if<std::is_enum<E>::value>::type, class = void>
String ToStr(E v) { const char* nm = EnumTable<E>::name((int64_t)v); return nm ? String(nm) : ToStr((int64_t)v); }

template <class T> String Boxed<T>::ToString() {
    if constexpr (std::is_arithmetic<T>::value || std::is_enum<T>::value || std::is_same<T, String>::value) return ToStr(v);
    else return String("Object");
}

template <class T> struct Array;
template <class T> struct List;
struct Str;   // defined in 'v0.6 additions', after the collections

namespace detail {
// std::vector<bool> hands out proxies, so every element lives in a Cell<T> and we hand out real T&.
// Out-of-range indexing: C# throws IndexOutOfRangeException (the game has catch blocks); an unchecked C++ index silently corrupts memory.
// The platform layer can install g_boundsHook to log the first failures (index, size, caller). Define ZUMA_NO_BOUNDS_CHECK to switch the checks off.
inline void (*g_boundsHook)(int, int, void*, const char*) = nullptr;   // (index, size, caller address, "Vec<T>::operator[]" with T spelled out)
[[noreturn]] __attribute__((noinline)) inline void BoundsFail(int i, int n, const char* fn)
{
    if (g_boundsHook) g_boundsHook(i, n, __builtin_return_address(0), fn);
    ::cs::Throw("IndexOutOfRangeException");
}
#ifdef ZUMA_NO_BOUNDS_CHECK
#define ZUMA_BOUNDS(i, n) ((void)0)
#else
#define ZUMA_BOUNDS(i, n) do { if ((unsigned)(i) >= (unsigned)(n)) ::cs::detail::BoundsFail((int)(i), (int)(n), __PRETTY_FUNCTION__); } while (0)
#endif
template <class T> struct Cell { T v; };

template <class T>
class Vec {
    static_assert(sizeof(Cell<T>) == sizeof(T), "Cell<T> must not add padding");
    std::vector<Cell<T>> d_;
public:
    Vec() {}
    explicit Vec(int n) : d_(n > 0 ? (size_t)n : 0) {}
    int size() const { return (int)d_.size(); }
    T& operator[](int i) { ZUMA_BOUNDS(i, d_.size()); return d_[i].v; }
    const T& operator[](int i) const { ZUMA_BOUNDS(i, d_.size()); return d_[i].v; }
    void push_back(const T& x) { d_.push_back(Cell<T>{x}); }
    void insert(int i, const T& x) { d_.insert(d_.begin() + i, Cell<T>{x}); }
    void erase(int i) { d_.erase(d_.begin() + i); }
    void clear() { d_.clear(); }
    void reserve(int n) { d_.reserve((size_t)n); }
    int capacity() const { return (int)d_.capacity(); }
    T* begin() { return d_.empty() ? nullptr : &d_[0].v; }
    T* end() { return begin() + d_.size(); }
    const T* begin() const { return d_.empty() ? nullptr : &d_[0].v; }
    const T* end() const { return begin() + d_.size(); }
};
} // namespace detail

// System.Collections.Generic.Comparer<T>: the game derives its sort helpers from it
template <class T> struct Comparer : Object { virtual int Compare(T x, T y) = 0; };

// Activator.CreateInstance<T>(): a new object for a class type, a default value otherwise
template <class T> T CreateInstance() {
    if constexpr (std::is_pointer<T>::value) return new typename std::remove_pointer<T>::type();
    else return T();
}

template <class T>
struct List {
    detail::Vec<T> v;
    List() {}
    explicit List(int capacity) { v.reserve(capacity > 0 ? capacity : 0); }
    explicit List(List<T>* other) { if (other) v = other->v; }
    template <class C, class = decltype(std::declval<C*>()->begin())> explicit List(C* other, int = 0) { if (other) for (auto x : *other) v.push_back(x); }   // new List<T>(hashSet / sortedSet)
    explicit List(Array<T>* other) { if (other) for (int i = 0; i < other->Length(); i++) v.push_back((*other)[i]); }   // new List<T>(T[])
    int Count() const { return v.size(); }
    T& operator[](int i) { return v[i]; }
    const T& operator[](int i) const { return v[i]; }
    void Add(const T& x) { v.push_back(x); }
    void Insert(int i, const T& x) { v.insert(i, x); }
    void RemoveAt(int i) { v.erase(i); }
    int IndexOf(const T& x) const {
        for (int i = 0; i < v.size(); i++) if (v[i] == x) return i;
        return -1;
    }
    bool Contains(const T& x) const { return IndexOf(x) >= 0; }
    bool Remove(const T& x) {
        int i = IndexOf(x);
        if (i < 0) return false;
        v.erase(i);
        return true;
    }
    void Clear() { v.clear(); }
    void Reverse() { std::reverse(v.begin(), v.end()); }
    T* begin() { return v.begin(); }
    T* end() { return v.end(); }
    void AddRange(List* o) { for (int i = 0; i < o->Count(); i++) Add((*o)[i]); }
    template <class A, class = decltype(std::declval<A*>()->Length())> void AddRange(A* o) { for (int i = 0; i < o->Length(); i++) Add((*o)[i]); }
    int Capacity() const { return v.capacity(); }
    void set_Capacity(int n) { v.reserve(n); }
    void CopyTo(Array<T>* a) const { for (int i = 0; i < v.size(); i++) (*a)[i] = v[i]; }
    List* GetRange(int index, int count) { auto* r = new List(); for (int i = 0; i < count; i++) r->Add((*this)[index + i]); return r; }
    List* ToList() const { auto* r = new List(); for (int i = 0; i < (int)v.size(); i++) r->Add(v[i]); return r; }
    template <class F> List* OrderBy(F f) { auto* r = ToList(); std::stable_sort(r->begin(), r->end(), [&](const T& a, const T& b) { return f(a) < f(b); }); return r; }
    int BinarySearch(const T& x) { int lo = 0, hi = (int)v.size() - 1; while (lo <= hi) { int mid = (lo + hi) / 2; if (v[mid] < x) lo = mid + 1; else if (x < v[mid]) hi = mid - 1; else return mid; } return ~lo; }
    void AddRange(const String& s) { for (char c : s.str()) Add((T)(unsigned char)c); }   // List<char>.AddRange(string)
    Array<T>* ToArray() const { Array<T>* a = new Array<T>(v.size()); for (int i = 0; i < v.size(); i++) (*a)[i] = v[i]; return a; }
    // the game's own extension methods (SexyFramework/Common.cs): size(), back(), front(), Reserve(), Resize()
    int size() const { return v.size(); }
    T& back() { return v[v.size() - 1]; }
    T& front() { return v[0]; }
    void Reserve(int n) { while (v.size() > n) v.erase(v.size() - 1); while (v.size() < n) v.push_back(T()); }
    void Resize(int n) { while (v.size() > n) v.erase(v.size() - 1); while (v.size() < n) v.push_back(CreateInstance<T>()); }
    void RemoveRange(int i, int n) { for (int k = 0; k < n; k++) v.erase(i); }
    void Sort() { std::stable_sort(v.begin(), v.end(), [](const T& a, const T& b) { return a < b; }); }
    void Sort(Comparer<T>* c) { std::stable_sort(v.begin(), v.end(), [c](const T& a, const T& b) { return c->Compare(a, b) < 0; }); }
    // LINQ-style instance calls
    T& First() { if (v.size() == 0) Throw("InvalidOperationException: Sequence contains no elements"); return v[0]; }
    T& Last() { if (v.size() == 0) Throw("InvalidOperationException: Sequence contains no elements"); return v[v.size() - 1]; }
    T& ElementAt(int i) { return v[i]; }
    bool Exists(std::function<bool(T)> p) { for (auto& x : v) if (p(x)) return true; return false; }
    int RemoveAll(std::function<bool(T)> p) { int n = 0; for (int i = (int)v.size() - 1; i >= 0; i--) if (p(v[i])) { v.erase(i); n++; } return n; }
    void RemoveLast() { if (v.size() > 0) v.erase((int)v.size() - 1); }
    T Find(std::function<bool(T)> p) { for (auto& x : v) if (p(x)) return x; return T(); }
    int FindIndex(std::function<bool(T)> p) { for (size_t i = 0; i < v.size(); i++) if (p(v[i])) return (int)i; return -1; }
    List<T>* FindAll(std::function<bool(T)> p) { auto* r = new List<T>(); for (auto& x : v) if (p(x)) r->v.push_back(x); return r; }
    bool TrueForAll(std::function<bool(T)> p) { for (auto& x : v) if (!p(x)) return false; return true; }
    void Sort(std::function<int(T, T)> c) { std::stable_sort(v.begin(), v.end(), [&](const T& a, const T& b) { return c(a, b) < 0; }); }
    struct Enumerator {
        List* l; int i;
        bool MoveNext() { return ++i < l->Count(); }
        T Current() { return (*l)[i]; }
    };
    Enumerator GetEnumerator() { return Enumerator{this, -1}; }
};

template <class T>
struct Array : Object {
    detail::Vec<T> v;
    explicit Array(int n) : v(n) {}
    int Length() const { return v.size(); }
    int Count() const { return v.size(); }
    T& operator[](int i) { return v[i]; }
    const T& operator[](int i) const { return v[i]; }
    T* begin() { return v.begin(); }
    T* end() { return v.end(); }
    void CopyTo(Array* dst, int index) const { for (int i = 0; i < v.size(); i++) (*dst)[index + i] = v[i]; }
    Array* Clone() const { Array* c = new Array(v.size()); for (int i = 0; i < v.size(); i++) (*c)[i] = v[i]; return c; }
};

// T[,]
template <class T>
struct Array2D {
    int n_, m_;
    detail::Vec<T> v;
    Array2D(int n, int m) : n_(n > 0 ? n : 0), m_(m > 0 ? m : 0), v((n > 0 && m > 0) ? n * m : 0) {}
    int Length() const { return n_ * m_; }
    int GetLength(int d) const { return d == 0 ? n_ : m_; }
    T& operator()(int i, int j) { return v[i * m_ + j]; }
    const T& operator()(int i, int j) const { return v[i * m_ + j]; }
};

// new T[] { a, b, c }
template <class T>
__attribute__((always_inline)) inline Array<T>* MakeArray(std::initializer_list<T> l) {   // always_inline: the profiler's addr2line then names the CALLER of the allocation
    Array<T>* a = new Array<T>((int)l.size());
    int i = 0;
    for (const T& x : l) (*a)[i++] = x;
    return a;
}

// new T[,] { { a, b }, { c, d } }
template <class T>
Array2D<T>* MakeArray2D(std::initializer_list<std::initializer_list<T>> rows) {
    int n = (int)rows.size(), m = n > 0 ? (int)rows.begin()->size() : 0;
    Array2D<T>* a = new Array2D<T>(n, m);
    int i = 0;
    for (const auto& r : rows) { int j = 0; for (const T& x : r) (*a)(i, j++) = x; i++; }
    return a;
}

// static System.Array members (the translator maps the type name Array to ArrayUtil)
struct ArrayUtil {
    template <class T> static Array<T>* Empty() { return new Array<T>(0); }
    // 'Array.Empty<string>()' whose generic argument the translator could not recover (receiver of unknown type): converts to any Array<T>*
    struct EmptyAny { template <class T> operator Array<T>*() const { return new Array<T>(0); } };
    static EmptyAny Empty() { return EmptyAny(); }
    template <class T> static void Sort(Array<T>* a) { std::sort(a->begin(), a->end()); }
    // Array.Sort(array, Comparison<T>): a lambda / std::function (a comparer object goes to the C* overload above)
    template <class T, class F> static auto Sort(Array<T>* a, F cmp) -> typename std::enable_if<!std::is_pointer<F>::value>::type { std::stable_sort(a->begin(), a->end(), [&](const T& x, const T& y) { return cmp(x, y) < 0; }); }
    template <class T, class C> static void Sort(Array<T>* a, C* cmp) { std::sort(a->begin(), a->end(), [&](const T& x, const T& y) { return cmp->Compare(x, y) < 0; }); }
    template <class T> static void Copy(Array<T>* s, Array<T>* d, int len) { for (int i = 0; i < len; i++) (*d)[i] = (*s)[i]; }
    template <class T> static void Copy(Array<T>* s, int si, Array<T>* d, int di, int len) {
        if (s == d && si < di) { for (int i = len - 1; i >= 0; i--) (*d)[di + i] = (*s)[si + i]; }
        else for (int i = 0; i < len; i++) (*d)[di + i] = (*s)[si + i];
    }
    template <class T> static void Clear(Array<T>* a) { for (int i = 0; i < a->Length(); i++) (*a)[i] = T(); }
    template <class T, class V> static int IndexOf(Array<T>* a, const V& x) { for (int i = 0; i < a->Length(); i++) if ((*a)[i] == x) return i; return -1; }
    template <class T, class V> static void Fill(Array<T>* a, const V& x) { for (int i = 0; i < a->Length(); i++) (*a)[i] = (T)x; }
    template <class T, class F> static auto ConvertAll(Array<T>* a, F f) -> Array<decltype(f(std::declval<T>()))>* {
        auto* r = new Array<decltype(f(std::declval<T>()))>(a->Length()); for (int i = 0; i < a->Length(); i++) (*r)[i] = f((*a)[i]); return r; }
    template <class T> static void Clear(Array<T>* a, int start, int len) { for (int i = 0; i < len; i++) (*a)[start + i] = T(); }
    template <class T> static void Resize(Array<T>*& a, int n) {     // Array.Resize(ref a, n)
        auto* r = new Array<T>(n);
        if (a != nullptr) for (int i = 0; i < n && i < a->Length(); i++) (*r)[i] = (*a)[i];
        delete a;   // the old array is orphaned by Array.Resize (the only caller, DataWriter, keeps no other reference)
        a = r;
    }
};

inline String::String(Array<char16_t>* a, int start, int len) : null_(false) {
    for (int i = start; i < start + len; i++) {
        uint32_t c = (*a)[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < start + len) { c = 0x10000 + ((c - 0xD800) << 10) + ((uint32_t)(*a)[i + 1] - 0xDC00); i++; }
        if (c < 0x80) s_ += (char)c;
        else if (c < 0x800) { s_ += (char)(0xC0 | (c >> 6)); s_ += (char)(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { s_ += (char)(0xE0 | (c >> 12)); s_ += (char)(0x80 | ((c >> 6) & 0x3F)); s_ += (char)(0x80 | (c & 0x3F)); }
        else { s_ += (char)(0xF0 | (c >> 18)); s_ += (char)(0x80 | ((c >> 12) & 0x3F)); s_ += (char)(0x80 | ((c >> 6) & 0x3F)); s_ += (char)(0x80 | (c & 0x3F)); }
    }
}
inline String::String(Array<char16_t>* a) : String(a, 0, a->Length()) {}

// System.Buffer
struct Buffer {
    template <class T> static void SetByte(Array<T>* a, int i, uint8_t v) { reinterpret_cast<uint8_t*>(a->begin())[i] = v; }
    template <class T> static uint8_t GetByte(Array<T>* a, int i) { return reinterpret_cast<uint8_t*>(a->begin())[i]; }
    template <class T, class U> static void BlockCopy(Array<T>* s, int so, Array<U>* d, int dof, int n) { memmove(reinterpret_cast<uint8_t*>(d->begin()) + dof, reinterpret_cast<uint8_t*>(s->begin()) + so, n); }
};

// Like .NET: transcendental functions take and return double, so a float argument is widened and the
// caller's (float) cast narrows the result. Min/Max/Abs follow C#'s overload promotion (int+float -> float).
struct Math {
    static double Sqrt(double x) { return std::sqrt(x); }
    static double Sin(double x) { return std::sin(x); }
    static double Cos(double x) { return std::cos(x); }
    static double Tan(double x) { return std::tan(x); }
    static double IEEERemainder(double a, double b) { return std::remainder(a, b); }
    static double Asin(double x) { return std::asin(x); }
    static double Acos(double x) { return std::acos(x); }
    static double Atan(double x) { return std::atan(x); }
    static double Atan2(double y, double x) { return std::atan2(y, x); }
    static double Pow(double a, double b) { return std::pow(a, b); }
    static double Exp(double x) { return std::exp(x); }
    static double Log(double x) { return std::log(x); }
    static double Floor(double x) { return std::floor(x); }
    static double Ceiling(double x) { return std::ceil(x); }
    static double Truncate(double x) { return std::trunc(x); }
    static double Round(double x) { return std::nearbyint(x); }   // banker's rounding, like .NET (default FP mode)
    template <class T> static T Abs(T x) { return x < T(0) ? -x : x; }
    template <class T> static int Sign(T x) { return x < T(0) ? -1 : (x > T(0) ? 1 : 0); }
    template <class A, class B>
    static typename std::common_type<A, B>::type Min(A a, B b) {
        typedef typename std::common_type<A, B>::type R;
        return (R)a < (R)b ? (R)a : (R)b;
    }
    template <class A, class B>
    static typename std::common_type<A, B>::type Max(A a, B b) {
        typedef typename std::common_type<A, B>::type R;
        return (R)a > (R)b ? (R)a : (R)b;
    }
    template <class T> static T Clamp(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }
    static constexpr double PI = 3.14159265358979323846;
};


// ---- v0.5 additions ----------------------------------------------------------------------------------------

// shortest round-trip float/double text, in .NET style ("1.5", "1E+20", "NaN", "-Infinity")
inline String FloatToStr(double v, bool isFloat) {
    if (std::isnan(v)) return String("NaN");
    if (std::isinf(v)) return String(v < 0 ? "-Infinity" : "Infinity");
    if (v == 0) return String(std::signbit(v) ? "-0" : "0");
    char buf[64];
    int maxp = isFloat ? 9 : 17;
    for (int p = 1; p <= maxp; p++) {
        snprintf(buf, sizeof buf, "%.*e", p - 1, v);
        bool ok = isFloat ? (strtof(buf, nullptr) == (float)v) : (strtod(buf, nullptr) == v);
        if (ok) break;
    }
    // buf is d.ddde+XX ; rebuild digits and exponent
    std::string t(buf), mant = t.substr(0, t.find('e'));
    int ex = atoi(t.c_str() + t.find('e') + 1);
    bool neg = mant[0] == '-';
    if (neg) mant = mant.substr(1);
    std::string digits;
    for (char c : mant) if (c != '.') digits += c;
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    std::string r;
    if (ex >= 15 || ex < -4) {
        r = digits.substr(0, 1);
        if (digits.size() > 1) r += "." + digits.substr(1);
        char eb[16]; snprintf(eb, sizeof eb, "E%c%02d", ex < 0 ? '-' : '+', ex < 0 ? -ex : ex);
        r += eb;
    } else if (ex >= 0) {
        if ((int)digits.size() <= ex + 1) r = digits + std::string(ex + 1 - digits.size(), '0');
        else r = digits.substr(0, ex + 1) + "." + digits.substr(ex + 1);
    } else {
        r = "0." + std::string(-ex - 1, '0') + digits;
    }
    return String((neg ? "-" : "") + r);
}

// x.ToString("D4") / "F2" / "N0" / "X" / "0.00" for the formats the game uses; anything else falls back to ToStr
inline String Fmt(double v, const String& fmt, bool integral = false) {
    const std::string& f = fmt.str();
    if (f.empty()) return ToStr(v);
    char c = f[0];
    int n = f.size() > 1 ? atoi(f.c_str() + 1) : -1;
    char buf[128];
    if ((c == 'F' || c == 'f') && (f.size() == 1 || isdigit((unsigned char)f[1]))) { snprintf(buf, sizeof buf, "%.*f", n < 0 ? 2 : n, v); return String(buf); }
    if ((c == 'N' || c == 'n') && (f.size() == 1 || isdigit((unsigned char)f[1]))) {
        snprintf(buf, sizeof buf, "%.*f", n < 0 ? 2 : n, std::fabs(v));
        std::string s(buf), ip = s.substr(0, s.find('.')), rest = s.substr(ip.size()), o;
        for (size_t i = 0; i < ip.size(); i++) { if (i && (ip.size() - i) % 3 == 0) o += ','; o += ip[i]; }
        return String((v < 0 ? "-" : "") + o + rest);
    }
    if ((c == 'D' || c == 'd') && (f.size() == 1 || isdigit((unsigned char)f[1]))) {
        snprintf(buf, sizeof buf, "%lld", (long long)std::fabs(v));
        std::string s(buf); while ((int)s.size() < n) s = "0" + s;
        return String((v < 0 ? "-" : "") + s);
    }
    if ((c == 'X' || c == 'x') && (f.size() == 1 || isdigit((unsigned char)f[1]))) {
        snprintf(buf, sizeof buf, c == 'X' ? "%llX" : "%llx", (unsigned long long)(long long)v);
        std::string s(buf); while ((int)s.size() < n) s = "0" + s;
        return String(s);
    }
    // custom: 0, 0.00, #.## (digits only, no grouping)
    size_t dot = f.find('.');
    if (f.find_first_not_of("0#.") == std::string::npos) {
        int dec = dot == std::string::npos ? 0 : (int)(f.size() - dot - 1);
        int minInt = 0; for (size_t i = 0; i < (dot == std::string::npos ? f.size() : dot); i++) if (f[i] == '0') minInt++;
        snprintf(buf, sizeof buf, "%.*f", dec, std::fabs(v));
        std::string s(buf), ip = s.substr(0, s.find('.')), fp = dot == std::string::npos ? "" : s.substr(s.find('.') + 1);
        while ((int)ip.size() < minInt) ip = "0" + ip;
        if (ip == "0" && minInt == 0) ip = "";
        for (int i = (int)fp.size() - 1; i >= 0 && f[dot + 1 + i] == '#' && fp[i] == '0'; i--) fp.pop_back();
        std::string r = ip + (fp.empty() ? "" : "." + fp);
        if (r.empty()) r = "0";
        return String((v < 0 && r.find_first_not_of("0.") != std::string::npos ? "-" : "") + r);
    }
    return ToStr(v);
}
inline String Fmt(int32_t v, const String& f) { return Fmt((double)v, f, true); }
inline String Fmt(uint32_t v, const String& f) { return Fmt((double)v, f, true); }
inline String Fmt(int64_t v, const String& f) { return Fmt((double)v, f, true); }
inline String Fmt(float v, const String& f) { return Fmt((double)v, f); }

// {x,5} / {x,-5} alignment in interpolated strings
inline String Align(const String& s, int w) {
    int len = s.Length(), a = w < 0 ? -w : w;
    if (len >= a) return s;
    std::string pad(a - len, ' ');
    return w < 0 ? String(s.str() + pad) : String(pad + s.str());
}

// switch (str) { case "a": ... } -> switch (StrSwitch(str, {"a","b"})) { case 0: ... case 1: ... } ; no match -> -1
inline int StrSwitch(const String& s, std::initializer_list<const char*> labels) {
    int i = 0;
    for (const char* l : labels) { if (!s.IsNull() && s.str() == l) return i; i++; }
    return -1;
}

struct StringComparer;
template <class K, class V>
struct KeyValuePair {
    K key; V value;
    KeyValuePair() : key(), value() {}
    KeyValuePair(const K& k, const V& v) : key(k), value(v) {}
    K Key() const { return key; }
    V Value() const { return value; }
    bool operator==(const KeyValuePair& o) const { return key == o.key && value == o.value; }
};

// .NET enumerates a Dictionary in insertion order (until removals); the game may depend on it, so keep it.
template <class K, class V>
struct DictionaryOrdered {
    struct Entry { K k; V v; bool alive; };
    std::vector<Entry> e;
    std::unordered_map<K, int> idx;
    int dead = 0;
    bool ic = false;   // StringComparer.OrdinalIgnoreCase (String keys only)
    KeyValuePair<K, V> First() { for (auto& x : e) if (x.alive) return KeyValuePair<K, V>(x.k, x.v); Throw("InvalidOperationException: empty"); }
    K nk(const K& k) const { if constexpr (std::is_same<K, String>::value) { if (ic) return lowerkey(k); } return k; }
    static String lowerkey(const String& k) { std::string t = k.IsNull() ? "" : k.str(); for (auto& c : t) c = (char)tolower((unsigned char)c); return String(t); }
    DictionaryOrdered() {}
    explicit DictionaryOrdered(int) {}
    explicit DictionaryOrdered(DictionaryOrdered* src) { if (src) for (auto& x : src->e) if (x.alive) this->Add(x.k, x.v); }
    explicit DictionaryOrdered(struct ReferenceEqualityComparer*) {}   // keys compare by reference: pointer keys already do
    explicit DictionaryOrdered(StringComparer* c);
    struct Enumerator {
        DictionaryOrdered* d; int i;
        bool MoveNext() { i++; while (i < (int)d->e.size() && !d->e[i].alive) i++; return i < (int)d->e.size(); }
        KeyValuePair<K, V> Current() { return KeyValuePair<K, V>(d->e[i].k, d->e[i].v); }
    };
    Enumerator GetEnumerator() { return Enumerator{this, -1}; }
    struct Iter {
        DictionaryOrdered* d; int i;
        void skip() { while (i < (int)d->e.size() && !d->e[i].alive) i++; }
        KeyValuePair<K, V> operator*() const { return KeyValuePair<K, V>(d->e[i].k, d->e[i].v); }
        Iter& operator++() { i++; skip(); return *this; }
        bool operator!=(const Iter& o) const { return i != o.i; }
    };
    Iter begin() { Iter it{this, 0}; it.skip(); return it; }
    Iter end() { return Iter{this, (int)e.size()}; }
    int Count() const { return (int)idx.size(); }
    bool ContainsKey(const K& k) const { return idx.find(nk(k)) != idx.end(); }
    bool TryGetValue(const K& k, V& out) const {
        auto it = idx.find(nk(k));
        if (it == idx.end()) return false;
        out = e[it->second].v;
        return true;
    }
    void Add(const K& k, const V& v) {
        if (idx.find(nk(k)) != idx.end()) Throw("Dictionary.Add: duplicate key");
        idx[nk(k)] = (int)e.size(); e.push_back(Entry{k, v, true});
    }
    bool Remove(const K& k) {
        auto it = idx.find(nk(k));
        if (it == idx.end()) return false;
        e[it->second].alive = false; e[it->second].v = V(); dead++;
        idx.erase(it);
        if (dead > 16 && dead * 2 > (int)e.size()) compact();
        return true;
    }
    void compact() {
        std::vector<Entry> n; n.reserve(idx.size());
        for (auto& x : e) if (x.alive) n.push_back(x);
        e.swap(n); dead = 0;
        for (int i = 0; i < (int)e.size(); i++) idx[nk(e[i].k)] = i;
    }
    void Clear() { e.clear(); idx.clear(); dead = 0; }
    List<K>* Keys() { List<K>* r = new List<K>(); for (auto& x : e) if (x.alive) r->Add(x.k); return r; }
    List<V>* Values() { List<V>* r = new List<V>(); for (auto& x : e) if (x.alive) r->Add(x.v); return r; }
    V& operator[](const K& k) {
        auto it = idx.find(nk(k));
        if (it != idx.end()) return e[it->second].v;
        idx[nk(k)] = (int)e.size(); e.push_back(Entry{k, V(), true});
        return e.back().v;
    }
};

template <class K, class V>
struct Dictionary : DictionaryOrdered<K, V> { using DictionaryOrdered<K, V>::DictionaryOrdered; };

template <class T>
struct LinkedListNode {
    T value; LinkedListNode* next = nullptr; LinkedListNode* prev = nullptr;
    LinkedListNode() : value() {}
    explicit LinkedListNode(const T& v) : value(v) {}
    T& Value() { return value; }
    LinkedListNode* Next() { return next; }
    LinkedListNode* Previous() { return prev; }
};

template <class T>
struct LinkedList {
    LinkedListNode<T>* head = nullptr; LinkedListNode<T>* tail = nullptr; int n = 0;
    struct Iter {
        LinkedListNode<T>* p;
        T& operator*() { return p->value; }
        Iter& operator++() { p = p->next; return *this; }
        bool operator!=(const Iter& o) const { return p != o.p; }
    };
    Iter begin() { return Iter{head}; }
    Iter end() { return Iter{nullptr}; }
    struct Enumerator {
        LinkedList* l; LinkedListNode<T>* cur; bool started;
        bool MoveNext() { cur = started ? (cur ? cur->next : nullptr) : l->head; started = true; return cur != nullptr; }
        T Current() { return cur->value; }
    };
    Enumerator GetEnumerator() { return Enumerator{this, nullptr, false}; }
    LinkedListNode<T>* Find(const T& v) { for (auto* p = head; p; p = p->next) if (p->value == v) return p; return nullptr; }
    int Count() const { return n; }
    LinkedListNode<T>* First() { return head; }
    LinkedListNode<T>* Last() { return tail; }
    LinkedListNode<T>* AddLast(const T& v) { return AddLast(new LinkedListNode<T>(v)); }
    LinkedListNode<T>* AddLast(LinkedListNode<T>* x) { x->prev = tail; x->next = nullptr; if (tail) tail->next = x; else head = x; tail = x; n++; return x; }
    LinkedListNode<T>* AddFirst(const T& v) { return AddFirst(new LinkedListNode<T>(v)); }
    LinkedListNode<T>* AddFirst(LinkedListNode<T>* x) { x->next = head; x->prev = nullptr; if (head) head->prev = x; else tail = x; head = x; n++; return x; }
    LinkedListNode<T>* AddAfter(LinkedListNode<T>* at, const T& v) {
        auto* x = new LinkedListNode<T>(v); x->prev = at; x->next = at->next;
        if (at->next) at->next->prev = x; else tail = x;
        at->next = x; n++; return x;
    }
    LinkedListNode<T>* AddBefore(LinkedListNode<T>* at, const T& v) {
        auto* x = new LinkedListNode<T>(v); x->next = at; x->prev = at->prev;
        if (at->prev) at->prev->next = x; else head = x;
        at->prev = x; n++; return x;
    }
    void Remove(LinkedListNode<T>* x) {
        if (x->prev) x->prev->next = x->next; else head = x->next;
        if (x->next) x->next->prev = x->prev; else tail = x->prev;
        n--;
    }
    bool Remove(const T& v) { for (auto* p = head; p; p = p->next) if (p->value == v) { Remove(p); return true; } return false; }
    void RemoveFirst() { if (head) Remove(head); }
    void RemoveLast() { if (tail) Remove(tail); }
    bool Contains(const T& v) { for (auto* p = head; p; p = p->next) if (p->value == v) return true; return false; }
    void Clear() { head = tail = nullptr; n = 0; }
};

template <class T>
struct Queue {
    std::vector<T> d; size_t h = 0;
    int Count() const { return (int)(d.size() - h); }
    void Enqueue(const T& x) { d.push_back(x); }
    T Last() { if (h >= d.size()) Throw("InvalidOperationException: Queue empty"); return d.back(); }
    template <class F> auto Average(F f) -> decltype(f(T())) {      // Enumerable.Average(selector)
        if (h >= d.size()) Throw("InvalidOperationException: Queue empty");
        decltype(f(T())) sum = 0; for (size_t i = h; i < d.size(); i++) sum += f(d[i]);
        return sum / (decltype(f(T())))(d.size() - h);
    }
    T Dequeue() {
        if (h >= d.size()) Throw("InvalidOperationException: Queue empty");
        T x = d[h++];
        if (h > 64 && h * 2 > d.size()) { d.erase(d.begin(), d.begin() + h); h = 0; }
        return x;
    }
    T Peek() { if (h >= d.size()) Throw("InvalidOperationException: Queue empty"); return d[h]; }
    T First() { return Peek(); }
    void Clear() { d.clear(); h = 0; }
    bool Contains(const T& x) const { for (size_t i = h; i < d.size(); i++) if (d[i] == x) return true; return false; }
    typename std::vector<T>::iterator begin() { return d.begin() + h; }
    typename std::vector<T>::iterator end() { return d.end(); }
    struct Enumerator {
        Queue* q; int i;
        bool MoveNext() { i++; return (size_t)i < q->d.size() - q->h; }
        T Current() { return q->d[q->h + (size_t)i]; }
    };
    Enumerator GetEnumerator() { return Enumerator{this, -1}; }
};

template <class T>
struct Stack {
    std::vector<T> d;
    Stack() {}
    explicit Stack(int capacity) { d.reserve(capacity > 0 ? capacity : 0); }
    int Count() const { return (int)d.size(); }
    void Push(const T& x) { d.push_back(x); }
    T Pop() { if (d.empty()) Throw("InvalidOperationException: Stack empty"); T x = d.back(); d.pop_back(); return x; }
    T Peek() { if (d.empty()) Throw("InvalidOperationException: Stack empty"); return d.back(); }
    void Clear() { d.clear(); }
    bool Contains(const T& x) const { for (auto& y : d) if (y == x) return true; return false; }
    // the game's own extension methods (CollectionExtensions.cs) called as members
    bool empty() const { return d.empty(); }
    void push_back(const T& x) { d.push_back(x); }
    T back() { return Peek(); }
    void pop_back() { Pop(); }
    // enumerates top to bottom, like .NET
    struct Enumerator {
        Stack* s; int i;
        bool MoveNext() { i++; return (size_t)i < s->d.size(); }
        T Current() { return s->d[s->d.size() - 1 - (size_t)i]; }
    };
    Enumerator GetEnumerator() { return Enumerator{this, -1}; }
    typename std::vector<T>::reverse_iterator begin() { return d.rbegin(); }
    typename std::vector<T>::reverse_iterator end() { return d.rend(); }
};

// ---- v0.6 additions ----------------------------------------------------------------------------------------
// numeric limits / parse helpers (the translator spells them cs::Int32::MaxValue etc.)
struct Int32 {
    static constexpr int32_t MaxValue = 2147483647;
    static constexpr int32_t MinValue = (-2147483647 - 1);
    static bool TryParse(const String& s, int32_t& out) {
        if (s.IsNull() || s.str().empty()) return false;
        char* end; long long v = strtoll(s.c_str(), &end, 10);
        if (*end != 0) return false;
        out = (int32_t)v; return true;
    }
    static int32_t Parse(const String& s) { int32_t v; if (!TryParse(s, v)) Throw("FormatException"); return v; }
    template <class C> static int32_t Parse(const String& s, C* /*culture*/) { return Parse(s); }
    // NumberStyles.HexNumber (AllowHexSpecifier = 0x200) arrives as an int
    template <class N> static bool IsHex_(N style) { return (((int)style) & 0x200) != 0; }
    static bool TryParseHex_(const String& s, int32_t& out) {
        const std::string& t = s.str(); if (s.IsNull() || t.empty()) return false;
        size_t a = 0, b = t.size(); while (a < b && t[a] == ' ') a++; while (b > a && t[b - 1] == ' ') b--;
        if (a == b || b - a > 8) return false;
        uint32_t v = 0; for (size_t i = a; i < b; i++) { char c = t[i]; int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; if (d < 0) return false; v = v * 16 + (uint32_t)d; }
        out = (int32_t)v; return true;
    }
    template <class N, class C> static int32_t Parse(const String& s, N st, C) { if (IsHex_(st)) { int32_t v; if (!TryParseHex_(s, v)) Throw("FormatException"); return v; } return Parse(s); }
    template <class N, class C> static bool TryParse(const String& s, N st, C, int32_t& out) { if (IsHex_(st)) return TryParseHex_(s, out); return TryParse(s, out); }
};
struct UInt32 {
    static constexpr uint32_t MaxValue = 0xFFFFFFFFu; static constexpr uint32_t MinValue = 0;
    static bool TryParse(const String& s, uint32_t& out) { if (s.IsNull() || s.str().empty()) return false; char* e; errno = 0; unsigned long long v = strtoull(s.c_str(), &e, 10); if (*e || errno || v > 0xFFFFFFFFull) return false; out = (uint32_t)v; return true; }
    template <class N, class C> static bool TryParse(const String& s, N st, C, uint32_t& out) {
        if ((((int)st) & 0x200) == 0) return TryParse(s, out);
        if (s.IsNull() || s.str().empty() || s.str().size() > 8) return false;
        uint32_t v = 0; for (char c : s.str()) { int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; if (d < 0) return false; v = v * 16 + (uint32_t)d; }
        out = v; return true;
    }
};
struct UInt64 { static constexpr uint64_t MaxValue = 0xFFFFFFFFFFFFFFFFull; };
struct Int64 {
    static constexpr int64_t MaxValue = 0x7FFFFFFFFFFFFFFFll; static constexpr int64_t MinValue = (-0x7FFFFFFFFFFFFFFFll - 1);
    static bool TryParse(const String& s, int64_t& out) {
        if (s.IsNull() || s.Length() == 0) { out = 0; return false; }
        char* e = nullptr; errno = 0; long long v = strtoll(s.c_str(), &e, 10);
        if (*e != 0 || e == s.c_str() || errno != 0) { out = 0; return false; }
        out = (int64_t)v; return true;
    }
    static int64_t Parse(const String& s) { int64_t v; if (!TryParse(s, v)) Throw("FormatException"); return v; }
    template <class N, class C> static int64_t Parse(const String& s, N, C) { return Parse(s); }
    template <class N, class C> static bool TryParse(const String& s, N, C, int64_t& out) { return TryParse(s, out); }
};
struct Byte { static constexpr uint8_t MaxValue = 255; static constexpr uint8_t MinValue = 0; };
struct Single {
    static constexpr float MaxValue = 3.40282347e+38f;
    static constexpr float MinValue = -3.40282347e+38f;
    static constexpr float Epsilon = 1.401298464e-45f;
    static bool IsNaN(float v) { return std::isnan(v); }
    static bool TryParse(const String& s, float& out) {
        if (s.IsNull() || s.str().empty()) return false;
        char* end; float v = strtof(s.c_str(), &end);
        if (*end != 0) return false;
        out = v; return true;
    }
    static float Parse(const String& s) { float v; if (!TryParse(s, v)) Throw("FormatException"); return v; }
    template <class C> static float Parse(const String& s, C* /*culture*/) { return Parse(s); }
    template <class N, class C> static float Parse(const String& s, N, C) { return Parse(s); }
    template <class N, class C> static bool TryParse(const String& s, N, C, float& out) { return TryParse(s, out); }
};
struct Double {
    static constexpr double MaxValue = 1.7976931348623157e+308;
    static constexpr double MinValue = -1.7976931348623157e+308;
    static bool IsNaN(double v) { return std::isnan(v); }
    static bool TryParse(const String& s, double& out) {
        if (s.IsNull() || s.str().empty()) return false;
        char* end; double v = strtod(s.c_str(), &end);
        if (*end != 0) return false;
        out = v; return true;
    }
    template <class N> static bool TryParse(const String& s, N, void*, double& out) { return TryParse(s, out); }
    static double Parse(const String& s) { double v; if (!TryParse(s, v)) Throw("FormatException"); return v; }
    template <class C> static double Parse(const String& s, C* /*culture*/) { return Parse(s); }
    template <class N, class C> static double Parse(const String& s, N, C) { return Parse(s); }
};
struct Boolean {
    static bool Parse(const String& s) {
        std::string t = s.IsNull() ? "" : s.str();
        for (auto& c : t) c = (char)tolower((unsigned char)c);
        if (t == "true") return true;
        if (t == "false") return false;
        Throw("FormatException");
    }
};
struct Char {
    static String ConvertFromUtf32(int cp) {
        std::string o;
        if (cp < 0x80) o += (char)cp;
        else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
        else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 0x3F)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
        return String(o);
    }
    static char16_t ToUpper(char16_t c) { return c < 128 ? (char16_t)toupper((int)c) : c; }
    static char16_t ToLower(char16_t c) { return c < 128 ? (char16_t)tolower((int)c) : c; }
    static bool IsWhiteSpace(char16_t c) { return c == ' ' || (c >= 9 && c <= 13) || c == 0x85 || c == 0xA0; }
    static bool IsNumber(char16_t c) { return c >= '0' && c <= '9'; }
    static bool IsDigit(char16_t c) { return c >= '0' && c <= '9'; }
    static bool IsLetter(char16_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c > 127; }
    static bool IsLetterOrDigit(char16_t c) { return IsLetter(c) || IsDigit(c); }
    static char16_t ToLowerInvariant(char16_t c) { return ToLower(c); }
    static char16_t ToUpperInvariant(char16_t c) { return ToUpper(c); }
};
struct ReferenceEqualityComparer : Object { static ReferenceEqualityComparer* Instance() { static ReferenceEqualityComparer c; return &c; } };
struct StringComparison {
    static constexpr int CurrentCulture = 0, CurrentCultureIgnoreCase = 1, InvariantCulture = 2,
                         InvariantCultureIgnoreCase = 3, Ordinal = 4, OrdinalIgnoreCase = 5;
};
struct StringComparer : Object {
    bool ignoreCase;
    explicit StringComparer(bool ic) : ignoreCase(ic) {}
    // library static properties are emitted as Name() calls
    static StringComparer* OrdinalIgnoreCase() { static StringComparer* c = new StringComparer(true); return c; }
    static StringComparer* Ordinal() { static StringComparer* c = new StringComparer(false); return c; }
    static StringComparer* InvariantCultureIgnoreCase() { static StringComparer* c = new StringComparer(true); return c; }
    static StringComparer* CurrentCultureIgnoreCase() { static StringComparer* c = new StringComparer(true); return c; }
};
template <class K, class V> DictionaryOrdered<K, V>::DictionaryOrdered(StringComparer* c) : ic(c != nullptr && c->ignoreCase) {}
struct EventArgs : Object { static EventArgs* Empty; };
inline EventArgs* EventArgs::Empty = new EventArgs();
struct IDisposable { virtual ~IDisposable() {} virtual void Dispose() = 0; };
struct IAsyncResult {
    virtual ~IAsyncResult() {}
    virtual Object* AsyncState() { return nullptr; }
    virtual bool IsCompleted() { return true; }
    virtual bool CompletedSynchronously() { return true; }
};
// T? for value types
template <class T>
struct Nullable {
    bool has = false;
    T val{};
    Nullable() {}
    Nullable(std::nullptr_t) {}
    Nullable(const T& v) : has(true), val(v) {}
    bool HasValue() const { return has; }
    T& Value() { return val; }
    const T& Value() const { return val; }
    T GetValueOrDefault() const { return val; }
    operator T() const { return val; }
    bool operator==(std::nullptr_t) const { return !has; }
    bool operator!=(std::nullptr_t) const { return has; }
};
struct IServiceProvider { virtual ~IServiceProvider() {} };
// System.Tuple<A,B> (reference type in C#)
template <class A, class B>
struct Tuple : Object {
    A item1; B item2;
    Tuple(A a, B b) : item1(a), item2(b) {}
    A Item1() { return item1; }
    B Item2() { return item2; }
    template <class A2, class B2> static Tuple<A2, B2>* Create(A2 a, B2 b) { return new Tuple<A2, B2>(a, b); }
};
// Tuple.Create(a, b): the translator emits cs::TupleCreate(a, b)
template <class A, class B> Tuple<A, B>* TupleCreate(A a, B b) { return new Tuple<A, B>(a, b); }
// x->m where x is an expression of unknown kind (built from an unresolved MonoGame member): works for a pointer, an lvalue and an rvalue
template <class T> struct ArrowTmp { T v; T* operator->() { return &v; } };
template <class T> auto Arrow(T&& v) {
    using U = std::remove_reference_t<T>;
    if constexpr (std::is_pointer<U>::value) return v;
    else if constexpr (std::is_lvalue_reference<T>::value) return &v;
    else return ArrowTmp<std::decay_t<T>>{std::move(v)};
}
// Assembly.GetCallingAssembly().FullName (used to read the version number)
struct Assembly : Object {
    static Assembly* GetCallingAssembly() { static Assembly* a = new Assembly(); return a; }
    String FullName() { return String("ZumasRevenge, Version=1.0.0.0, Culture=neutral, PublicKeyToken=null"); }
};
struct OperatingSystem {   // the Vita is none of these
#ifdef __vita__
    static bool IsAndroid() { return true; }   // the Vita is a touch device: the game's "mobile" path (touch aiming, no PC controls) is the right one
#else
    static bool IsAndroid() { return false; }
#endif
    static bool IsWindows() { return false; }
    static bool IsIOS() { return false; }
    static bool IsLinux() { return false; }
    static bool IsBrowser() { return false; }
    static bool IsTvOS() { return false; }
    static bool IsMacOS() { return false; }
};
struct TimeSpan {
    int64_t ticks = 0;
    static TimeSpan FromTicks(int64_t t) { TimeSpan r; r.ticks = t; return r; }
    static TimeSpan FromMilliseconds(double ms) { return FromTicks((int64_t)(ms * 10000.0)); }
    static TimeSpan FromSeconds(double s) { return FromTicks((int64_t)(s * 10000000.0)); }
    double TotalMilliseconds() const { return (double)ticks / 10000.0; }
    double TotalSeconds() const { return (double)ticks / 10000000.0; }
    int64_t Ticks() const { return ticks; }
    int Milliseconds() const { return (int)((ticks / 10000) % 1000); }
    int Seconds() const { return (int)((ticks / 10000000) % 60); }
    int Minutes() const { return (int)((ticks / 600000000ll) % 60); }
    int Hours() const { return (int)((ticks / 36000000000ll) % 24); }
    int Days() const { return (int)(ticks / 864000000000ll); }
    double TotalMinutes() const { return (double)ticks / 600000000.0; }
    double TotalHours() const { return (double)ticks / 36000000000.0; }
    TimeSpan operator+(const TimeSpan& o) const { return FromTicks(ticks + o.ticks); }
    TimeSpan operator-(const TimeSpan& o) const { return FromTicks(ticks - o.ticks); }
    bool operator==(const TimeSpan& o) const { return ticks == o.ticks; }
    bool operator!=(const TimeSpan& o) const { return ticks != o.ticks; }
    bool operator<(const TimeSpan& o) const { return ticks < o.ticks; }
    bool operator>(const TimeSpan& o) const { return ticks > o.ticks; }
    bool operator<=(const TimeSpan& o) const { return ticks <= o.ticks; }
    bool operator>=(const TimeSpan& o) const { return ticks >= o.ticks; }
    static const TimeSpan Zero;
};
inline const TimeSpan TimeSpan::Zero = TimeSpan();
struct DateTime {
    int64_t ticks = 0;   // 100ns since 0001-01-01 like .NET
    DateTime() {}
    // days since 1970-01-01 <-> civil date (Howard Hinnant's algorithms)
    static int64_t DaysFromCivil_(int64_t y, int m, int d) {
        y -= m <= 2; int64_t era = (y >= 0 ? y : y - 399) / 400; int64_t yoe = y - era * 400;
        int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097 + doe - 719468;
    }
    static void CivilFromDays_(int64_t z, int& y, int& m, int& d) {
        z += 719468; int64_t era = (z >= 0 ? z : z - 146096) / 146097; int64_t doe = z - era * 146097;
        int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; int64_t yy = yoe + era * 400;
        int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100); int64_t mp = (5 * doy + 2) / 153;
        d = (int)(doy - (153 * mp + 2) / 5 + 1); m = (int)(mp < 10 ? mp + 3 : mp - 9); y = (int)(yy + (m <= 2));
    }
    DateTime(int y, int mo, int d, int h = 0, int mi = 0, int s = 0, int ms = 0, int /*kind*/ = 0) {
        ticks = (DaysFromCivil_(y, mo, d) + 719162) * 864000000000ll + (((int64_t)h * 60 + mi) * 60 + s) * 10000000ll + (int64_t)ms * 10000;
    }
    void Civil_(int& y, int& m, int& d) const { CivilFromDays_(ticks / 864000000000ll - 719162, y, m, d); }
    int Year() const { int y, m, d; Civil_(y, m, d); return y; }
    int Month() const { int y, m, d; Civil_(y, m, d); return m; }
    int Day() const { int y, m, d; Civil_(y, m, d); return d; }
    int Hour() const { return (int)((ticks / 36000000000ll) % 24); }
    int Minute() const { return (int)((ticks / 600000000ll) % 60); }
    int DayOfYear() const { int y, m, d; Civil_(y, m, d); return (int)((ticks / 864000000000ll - 719162) - DaysFromCivil_(y, 1, 1)) + 1; }
    int Second() const { return (int)((ticks / 10000000ll) % 60); }
    int64_t ToFileTime() const { return ticks - 504911232000000000ll; }
    DateTime ToUniversalTime() const { return *this; }
    DateTime ToLocalTime() const { return *this; }
    static DateTime UtcNow() {
        auto d = std::chrono::system_clock::now().time_since_epoch();
        DateTime r; r.ticks = 621355968000000000ll + (int64_t)(std::chrono::duration_cast<std::chrono::microseconds>(d).count()) * 10; return r;
    }
    // Now() is LOCAL time. The Vita's libc clock is UTC, so the platform supplies the system time-zone offset (platform/bookworm_native.cpp).
    static DateTime Now() {
        DateTime r = UtcNow();
#ifdef __vita__
        r.ticks += (int64_t)bookworm_local_utc_offset_seconds() * 10000000ll;
#endif
        return r;
    }
    int64_t Ticks() const { return ticks; }
    int Millisecond() const { return (int)((ticks / 10000) % 1000); }
    TimeSpan TimeOfDay() const { return TimeSpan::FromTicks(ticks % 864000000000ll); }
    TimeSpan operator-(const DateTime& o) const { return TimeSpan::FromTicks(ticks - o.ticks); }
};
struct DateTimeOffset {
    DateTime dt;
    DateTimeOffset() {}
    explicit DateTimeOffset(const DateTime& d) : dt(d) {}
    static DateTimeOffset FromUnixTimeSeconds(int64_t s) { DateTimeOffset r; r.dt.ticks = 621355968000000000ll + s * 10000000ll; return r; }
    DateTime LocalDateTime() const { return dt; }
    static DateTimeOffset UtcNow() { DateTimeOffset r; r.dt = DateTime::UtcNow(); return r; }
    static DateTimeOffset Now() { return UtcNow(); }
    int64_t ToUnixTimeSeconds() const { return (dt.ticks - 621355968000000000ll) / 10000000ll; }
    int64_t ToUnixTimeMilliseconds() const { return (dt.ticks - 621355968000000000ll) / 10000ll; }
};
struct Stopwatch {
    static constexpr int64_t Frequency = 1000000000ll;
    static int64_t GetTimestamp() { return (int64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
};
struct GC {
    static void Collect() {} static void Collect(int) {}
    template <class T> static void SuppressFinalize(T*) {}
    static int CollectionCount(int) { return 0; }
    static int64_t GetTotalAllocatedBytes(bool = false) { return 0; }
    static int64_t GetTotalMemory(bool = false) { return 0; }
};
// Fmt(DateTime, "yyyy-MM-dd HH:mm:ss"): the custom-format letters the game uses
inline String Fmt(const DateTime& v, const String& f) {
    const std::string& fs = f.str(); std::string out; char buf[16];
    for (size_t i = 0; i < fs.size();) {
        char c = fs[i]; size_t j = i; while (j < fs.size() && fs[j] == c) j++; int n = (int)(j - i);
        int val = -1;
        if (c == 'd' && n >= 3) { static const char* dn[] = {"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"}; int dow = (int)(((v.ticks / 864000000000ll) + 1) % 7); out += (n == 3 ? std::string(dn[dow]).substr(0, 3) : std::string(dn[dow])); i = j; continue; }
        if (c == 'M' && n >= 3) { static const char* mn[] = {"January","February","March","April","May","June","July","August","September","October","November","December"}; std::string m = mn[v.Month() - 1]; out += (n == 3 ? m.substr(0, 3) : m); i = j; continue; }
        if (c == 't') { out += (v.Hour() < 12 ? (n == 1 ? "A" : "AM") : (n == 1 ? "P" : "PM")); i = j; continue; }
        if (c == 'h') { int h = v.Hour() % 12; if (h == 0) h = 12; snprintf(buf, sizeof buf, "%0*d", n == 2 ? 2 : 1, h); out += buf; i = j; continue; }
        switch (c) { case 'y': val = v.Year(); break; case 'M': val = v.Month(); break; case 'd': val = v.Day(); break; case 'H': val = v.Hour(); break;
                     case 'm': val = v.Minute(); break; case 's': val = v.Second(); break; case 'f': val = v.Millisecond(); break; default: break; }
        if (val < 0) { out.append(fs, i, j - i); }
        else { if (c == 'y' && n == 2) val %= 100; snprintf(buf, sizeof buf, "%0*d", (c == 'y' && n == 2) ? 2 : n, val); out += buf; }
        i = j;
    }
    return String(out);
}
struct Console {
#ifdef __vita__
    #ifdef ZUMA_RELEASE   // release build: game Console.WriteLine diagnostics are dropped (ZUMA_DEBUG=ON sh vita/build.sh keeps them)
    static void WriteLine(const String&) {}
    static void WriteLine() {}
#else
    static void WriteLine(const String& s) { fprintf(stderr, "%s\n", s.IsNull() ? "" : s.c_str()); }   // stderr is the log.txt stream on the Vita
    static void WriteLine() { fprintf(stderr, "\n"); }
#endif
#else
    static void WriteLine(const String& s) { printf("%s\n", s.IsNull() ? "" : s.c_str()); }
    static void WriteLine() { printf("\n"); }
#endif
    template <class... A> static void WriteLine(const String& fmt, const A&... a);
    static void Write(const String& s) { printf("%s", s.IsNull() ? "" : s.c_str()); }
    // Console.Error.WriteLine(...): the same stream the Vita logs to (stderr)
    struct ErrorWriter : Object {
        void WriteLine(const String& s) { fprintf(stderr, "%s\n", s.IsNull() ? "" : s.c_str()); }
        void WriteLine() { fprintf(stderr, "\n"); }
    };
    static ErrorWriter* Error() { static ErrorWriter* w = new ErrorWriter(); return w; }
};

struct Random : Object {
    uint64_t state;
    Random() : state(0x9E3779B97F4A7C15ull ^ (uint64_t)(uintptr_t)this) {}
    explicit Random(int32_t seed) : state((uint64_t)(uint32_t)seed * 6364136223846793005ull + 1442695040888963407ull) {}
    uint32_t next32() { state ^= state << 13; state ^= state >> 7; state ^= state << 17; return (uint32_t)(state >> 11); }
    int32_t Next() { return (int32_t)(next32() & 0x7FFFFFFF); }
    int32_t Next(int32_t max) { return max <= 0 ? 0 : (int32_t)(next32() % (uint32_t)max); }
    int32_t Next(int32_t min, int32_t max) { return max <= min ? min : min + (int32_t)(next32() % (uint32_t)(max - min)); }
    double NextDouble() { return (double)(next32() & 0x7FFFFFFF) / 2147483648.0; }
};

// -- strings -----------------------------------------------------------------------------------------------
namespace detail {
inline std::string lower(std::string t) { for (auto& c : t) c = (char)tolower((unsigned char)c); return t; }
inline std::string upper(std::string t) { for (auto& c : t) c = (char)toupper((unsigned char)c); return t; }
inline const std::string& S(const String& s) { static const std::string e; return s.IsNull() ? e : s.str(); }
}
// Enum.Parse(typeof(E), s, ignoreCase) using a generated name table
template <class E>
E EnumParseTbl(const std::vector<std::pair<const char*, int>>& t, const String& s, bool ignoreCase) {
    const std::string& v = detail::S(s);
    for (const auto& f : t) {
        const char* a = f.first; const char* b = v.c_str();
        bool eq = true;
        for (; *a || *b; ++a, ++b) {
            char x = *a, y = *b;
            if (ignoreCase) { x = (char)tolower((unsigned char)x); y = (char)tolower((unsigned char)y); }
            if (x != y) { eq = false; break; }
        }
        if (eq) return (E)f.second;
    }
    throw std::runtime_error("Requested value '" + v + "' was not found.");
}
namespace detail {
}

struct Str {
    static inline const String Empty = String("");
    static int Length(const String& s) { return s.Length(); }
    static bool IsNullOrEmpty(const String& s) { return s.IsNull() || s.Length() == 0; }
    static bool IsNullOrWhiteSpace(const String& s) {
        for (char c : detail::S(s)) if (!Char::IsWhiteSpace((char16_t)(unsigned char)c)) return false;
        return true;
    }
    static String Substring(const String& s, int start, int len) {
        const std::string& t = detail::S(s);
        if (start < 0 || len < 0 || start + len > (int)t.size()) Throw("ArgumentOutOfRangeException");
        return String(t.substr((size_t)start, (size_t)len));
    }
    static String Substring(const String& s, int start) { return Substring(s, start, (int)detail::S(s).size() - start); }
    static int IndexOf(const String& s, char16_t c) { size_t p = detail::S(s).find((char)c); return p == std::string::npos ? -1 : (int)p; }
    static int IndexOf(const String& s, char16_t c, int start) { size_t p = detail::S(s).find((char)c, (size_t)start); return p == std::string::npos ? -1 : (int)p; }
    static int IndexOf(const String& s, const String& x) { size_t p = detail::S(s).find(detail::S(x)); return p == std::string::npos ? -1 : (int)p; }
    static int IndexOf(const String& s, const String& x, int start) { size_t p = detail::S(s).find(detail::S(x), (size_t)start); return p == std::string::npos ? -1 : (int)p; }
    static int IndexOf(const String& s, const String& x, int start, int) { return IndexOf(s, x, start); }
    static int LastIndexOf(const String& s, char16_t c) { size_t p = detail::S(s).rfind((char)c); return p == std::string::npos ? -1 : (int)p; }
    static int LastIndexOf(const String& s, const String& x) { size_t p = detail::S(s).rfind(detail::S(x)); return p == std::string::npos ? -1 : (int)p; }
    static bool Contains(const String& s, const String& x) { return detail::S(s).find(detail::S(x)) != std::string::npos; }
    static bool Contains(const String& s, char16_t c) { return IndexOf(s, c) >= 0; }
    static bool StartsWith(const String& s, const String& x) { return detail::S(s).compare(0, detail::S(x).size(), detail::S(x)) == 0; }
    static bool StartsWith(const String& s, const String& x, int cmp) {
        if (cmp == StringComparison::OrdinalIgnoreCase || cmp == StringComparison::CurrentCultureIgnoreCase || cmp == StringComparison::InvariantCultureIgnoreCase) return StartsWith(String(detail::lower(detail::S(s))), String(detail::lower(detail::S(x))));
        return StartsWith(s, x);
    }
    static bool StartsWith(const String& s, char16_t c) { return !detail::S(s).empty() && detail::S(s)[0] == (char)c; }
    static bool EndsWith(const String& s, const String& x) {
        const std::string &a = detail::S(s), &b = detail::S(x);
        return a.size() >= b.size() && a.compare(a.size() - b.size(), b.size(), b) == 0;
    }
    static bool EndsWith(const String& s, const String& x, int cmp) {
        if (cmp == 1 || cmp == 3 || cmp == 5) return EndsWith(String(detail::lower(detail::S(s))), String(detail::lower(detail::S(x))));
        return EndsWith(s, x);
    }
    static String Trim(const String& s, Array<char16_t>* chars) {
        const std::string& t = detail::S(s); size_t a = 0, b = t.size();
        auto isc = [&](char c) { for (int i = 0; chars && i < chars->Length(); i++) if ((char)(*chars)[i] == c) return true; return false; };
        while (a < b && isc(t[a])) a++;
        while (b > a && isc(t[b - 1])) b--;
        return String(t.substr(a, b - a));
    }
    static String Trim(const String& s, char16_t c) { const std::string& t = detail::S(s); size_t a = 0, b = t.size(); while (a < b && t[a] == (char)c) a++; while (b > a && t[b - 1] == (char)c) b--; return String(t.substr(a, b - a)); }
    // Trim/TrimStart/TrimEnd(params char[]) called with two or more chars (the translator passes them as separate arguments)
    static String TrimSet_(const String& s, const char16_t* cs, int n, bool front, bool back) {
        const std::string& t = detail::S(s); size_t a = 0, b = t.size();
        auto isc = [&](char c) { for (int i = 0; i < n; i++) if ((char)cs[i] == c) return true; return false; };
        if (front) while (a < b && isc(t[a])) a++;
        if (back) while (b > a && isc(t[b - 1])) b--;
        return String(t.substr(a, b - a));
    }
    template <class... C> static String Trim(const String& s, char16_t c1, char16_t c2, C... rest) { char16_t cs[] = {c1, c2, (char16_t)rest...}; return TrimSet_(s, cs, (int)(sizeof(cs) / sizeof(cs[0])), true, true); }
    template <class... C> static String TrimStart(const String& s, char16_t c1, char16_t c2, C... rest) { char16_t cs[] = {c1, c2, (char16_t)rest...}; return TrimSet_(s, cs, (int)(sizeof(cs) / sizeof(cs[0])), true, false); }
    template <class... C> static String TrimEnd(const String& s, char16_t c1, char16_t c2, C... rest) { char16_t cs[] = {c1, c2, (char16_t)rest...}; return TrimSet_(s, cs, (int)(sizeof(cs) / sizeof(cs[0])), false, true); }
    // string.Split(..., StringSplitOptions): 1 = RemoveEmptyEntries, 2 = TrimEntries
    static Array<String>* SplitOpts_(Array<String>* in, int opts) {
        std::vector<String> out;
        for (int i = 0; i < in->Length(); i++) { String e = (*in)[i]; if (opts & 2) e = Trim(e); if ((opts & 1) && e.Length() == 0) continue; out.push_back(e); }
        auto* a = new Array<String>((int)out.size()); for (size_t i = 0; i < out.size(); i++) (*a)[(int)i] = out[i]; return a;
    }
    static Array<String>* Split(const String& s, char16_t sep, int opts) { return SplitOpts_(Split(s, sep), opts); }
    static Array<String>* Split(const String& s, Array<char16_t>* seps, int opts) { return SplitOpts_(Split(s, seps), opts); }
    static int LastIndexOfAny(const String& s, Array<char16_t>* chars) {
        const std::string& t = detail::S(s);
        for (int i = (int)t.size() - 1; i >= 0; i--) for (int k = 0; k < chars->Length(); k++) if ((char)(*chars)[k] == t[i]) return i;
        return -1;
    }
    static int CompareOrdinal(const String& a, int ia, const String& b, int ib, int len) { return Compare(a, ia, b, ib, len); }
    static String Join(const String& sep, List<String>* l) { std::string o; for (int i = 0; i < l->Count(); i++) { if (i) o += detail::S(sep); o += detail::S((*l)[i]); } return String(o); }
    static String Join(const String& sep, Array<String>* l) { std::string o; for (int i = 0; i < l->Length(); i++) { if (i) o += detail::S(sep); o += detail::S((*l)[i]); } return String(o); }
    static bool EndsWith(const String& s, char16_t c) { const std::string& a = detail::S(s); return !a.empty() && a.back() == (char)c; }
    static String ToLower(const String& s) { return s.IsNull() ? s : String(detail::lower(s.str())); }
    static String ToUpper(const String& s) { return s.IsNull() ? s : String(detail::upper(s.str())); }
    static String ToLowerInvariant(const String& s) { return ToLower(s); }
    static String ToUpperInvariant(const String& s) { return ToUpper(s); }
    static String ToString(const String& s) { return s; }
    static String Trim(const String& s) {
        const std::string& t = detail::S(s);
        size_t a = 0, b = t.size();
        while (a < b && Char::IsWhiteSpace((char16_t)(unsigned char)t[a])) a++;
        while (b > a && Char::IsWhiteSpace((char16_t)(unsigned char)t[b - 1])) b--;
        return String(t.substr(a, b - a));
    }
    static String TrimStart(const String& s, char16_t c) { const std::string& t = detail::S(s); size_t a = 0; while (a < t.size() && t[a] == (char)c) a++; return String(t.substr(a)); }
    static String TrimStart(const String& s, Array<char16_t>* cs);
    static String TrimStart(const String& s) { const std::string& t = detail::S(s); size_t a = 0; while (a < t.size() && Char::IsWhiteSpace((char16_t)(unsigned char)t[a])) a++; return String(t.substr(a)); }
    static String TrimEnd(const String& s, char16_t c) { const std::string& t = detail::S(s); size_t b = t.size(); while (b > 0 && t[b - 1] == (char)c) b--; return String(t.substr(0, b)); }
    static String TrimEnd(const String& s, Array<char16_t>* cs);
    static String TrimEnd(const String& s) { const std::string& t = detail::S(s); size_t b = t.size(); while (b > 0 && Char::IsWhiteSpace((char16_t)(unsigned char)t[b - 1])) b--; return String(t.substr(0, b)); }
    static String Replace(const String& s, char16_t a, char16_t b) { std::string t = detail::S(s); for (auto& c : t) if (c == (char)a) c = (char)b; return String(t); }
    static String Replace(const String& s, const String& a, const String& b) {
        std::string t = detail::S(s); const std::string &x = detail::S(a), &y = detail::S(b);
        if (x.empty()) Throw("ArgumentException");
        size_t p = 0; while ((p = t.find(x, p)) != std::string::npos) { t.replace(p, x.size(), y); p += y.size(); }
        return String(t);
    }
    static String Remove(const String& s, int start) { return Substring(s, 0, start); }
    static String Remove(const String& s, int start, int count) { std::string t = detail::S(s); t.erase((size_t)start, (size_t)count); return String(t); }
    static String Insert(const String& s, int at, const String& x) { std::string t = detail::S(s); t.insert((size_t)at, detail::S(x)); return String(t); }
    static String PadLeft(const String& s, int w, char16_t c = ' ') { std::string t = detail::S(s); if ((int)t.size() < w) t.insert(0, (size_t)(w - (int)t.size()), (char)c); return String(t); }
    static String PadRight(const String& s, int w, char16_t c = ' ') { std::string t = detail::S(s); if ((int)t.size() < w) t.append((size_t)(w - (int)t.size()), (char)c); return String(t); }
    static bool Equals(const String& a, const String& b) { return a == b; }
    static bool Equals(const String& a, const String& b, int cmp) {
        if (cmp == StringComparison::OrdinalIgnoreCase || cmp == StringComparison::CurrentCultureIgnoreCase || cmp == StringComparison::InvariantCultureIgnoreCase)
            return a.IsNull() == b.IsNull() && detail::lower(detail::S(a)) == detail::lower(detail::S(b));
        return a == b;
    }
    static int Compare(const String& a, const String& b) { int c = detail::S(a).compare(detail::S(b)); return c < 0 ? -1 : (c > 0 ? 1 : 0); }
    static int Compare(const String& a, const String& b, int cmp) {
        if (cmp == StringComparison::OrdinalIgnoreCase || cmp == StringComparison::CurrentCultureIgnoreCase || cmp == StringComparison::InvariantCultureIgnoreCase)
            return Compare(String(detail::lower(detail::S(a))), String(detail::lower(detail::S(b))));
        return Compare(a, b);
    }
    static int Compare(const String& a, int ia, const String& b, int ib, int len) { return Compare(String(detail::S(a).substr(ia, len)), String(detail::S(b).substr(ib, len))); }
    static int Compare(const String& a, int ia, const String& b, int ib, int len, int cmp) { return Compare(String(detail::S(a).substr(ia, len)), String(detail::S(b).substr(ib, len)), cmp); }
    static int Compare(const String& a, const String& b, bool ignoreCase) { return Compare(a, b, ignoreCase ? (int)StringComparison::OrdinalIgnoreCase : (int)StringComparison::Ordinal); }
    static int CompareOrdinal(const String& a, const String& b) { return Compare(a, b); }
    static Array<String>* Split(const String& s, char16_t sep);
    static Array<String>* Split(const String& s, Array<char16_t>* seps);
    static Array<char16_t>* ToCharArray(const String& s);
    static std::vector<char16_t> CharsTmp(const String& s);   // foreach (char c in str): a temporary, freed at the end of the loop (ToCharArray leaked one array per loop)
    template <class... A> static String Format(const String& fmt, const A&... a);
    static String Format(const String& fmt, Array<Object*>* args);
    static String Concat(Array<Object*>* a) { String r(""); for (int i = 0; i < a->Length(); i++) r += ToStr((*a)[i]); return r; }
    template <class... A> static String Concat(const A&... a) { String r(""); (void)std::initializer_list<int>{ (r += ToStr(a), 0)... }; return r; }
};

// String.Format("{0} {1:D3}", a, b): arguments are boxed into FmtArg so any mix of types works
struct FmtArg {
    std::function<String(const String&)> f;
    template <class T> FmtArg(const T& v) : f([v](const String& spec) -> String {
        if constexpr (std::is_arithmetic<T>::value && !std::is_same<T, bool>::value && !std::is_same<T, char16_t>::value) { if (spec.Length() > 0) return Fmt((double)v, spec); }
        return ToStr(v);
    }) {}
};
inline String FormatImpl(const String& fmt, const FmtArg* argv, size_t argc) {
    const std::string& f = detail::S(fmt);
    std::string out;
    for (size_t i = 0; i < f.size(); i++) {
        char c = f[i];
        if (c == '{') {
            if (i + 1 < f.size() && f[i + 1] == '{') { out += '{'; i++; continue; }
            size_t e = f.find('}', i);
            if (e == std::string::npos) Throw("FormatException");
            std::string item = f.substr(i + 1, e - i - 1), spec;
            size_t colon = item.find(':');
            if (colon != std::string::npos) { spec = item.substr(colon + 1); item = item.substr(0, colon); }
            int width = 0; size_t comma = item.find(',');
            if (comma != std::string::npos) { width = atoi(item.c_str() + comma + 1); item = item.substr(0, comma); }
            int idx = atoi(item.c_str());
            if (idx < 0 || idx >= (int)argc) Throw("FormatException");
            String piece = argv[idx].f(String(spec));
            if (width != 0) piece = Align(piece, width);
            out += piece.str();
            i = e;
        } else if (c == '}' && i + 1 < f.size() && f[i + 1] == '}') { out += '}'; i++; }
        else out += c;
    }
    return String(out);
}
template <class... A> String FormatStr(const String& fmt, const A&... a) { FmtArg arr[] = { FmtArg(a)..., FmtArg(0) }; return FormatImpl(fmt, arr, sizeof...(A)); }
inline String Str::Format(const String& fmt, Array<Object*>* args) {
    std::vector<FmtArg> v; for (int i = 0; i < args->Length(); i++) v.push_back(FmtArg((*args)[i]));
    return FormatImpl(fmt, v.data(), v.size());
}

template <class... A> String Str::Format(const String& fmt, const A&... a) { return FormatStr(fmt, a...); }
template <class... A> void Console::WriteLine(const String& fmt, const A&... a) { WriteLine(Str::Format(fmt, a...)); }

// StringBuilder
struct StringBuilder : Object {
    std::string b;
    StringBuilder() {}
    explicit StringBuilder(const String& s) : b(detail::S(s)) {}
    explicit StringBuilder(int capacity) { b.reserve(capacity > 0 ? (size_t)capacity : 0); }
    StringBuilder(const String& s, int) : b(detail::S(s)) {}
    StringBuilder* Append(const String& s) { b += detail::S(s); return this; }
    StringBuilder* Append(const char* s) { b += s; return this; }
    StringBuilder* Append(char16_t c) { b += (char)c; return this; }
    StringBuilder* Append(char16_t c, int n) { b.append((size_t)n, (char)c); return this; }
    StringBuilder* Append(const String& s, int start, int n) { b += detail::S(s).substr((size_t)start, (size_t)n); return this; }
    StringBuilder* Append(Object* o) { b += ToStr(o).str(); return this; }
    StringBuilder* Append(StringBuilder* o) { b += o->b; return this; }
    template <class T, class = typename std::enable_if<std::is_arithmetic<T>::value && !std::is_same<T, char16_t>::value>::type>
    StringBuilder* Append(T v) { b += ToStr(v).str(); return this; }
    StringBuilder* AppendLine() { b += "\n"; return this; }
    StringBuilder* AppendLine(const String& s) { b += detail::S(s); b += "\n"; return this; }
    StringBuilder* Clear() { b.clear(); return this; }
    StringBuilder* Replace(const String& a, const String& c) { String r = Str::Replace(String(b), a, c); b = r.str(); return this; }
    StringBuilder* Replace(char16_t a, char16_t c) { for (auto& x : b) if (x == (char)a) x = (char)c; return this; }
    StringBuilder* Remove(int start, int n) { b.erase((size_t)start, (size_t)n); return this; }
    StringBuilder* Insert(int at, const String& s) { b.insert((size_t)at, detail::S(s)); return this; }
    int Length() const { return (int)b.size(); }
    void set_Length(int n) { b.resize((size_t)n, '\0'); }
    int Capacity() const { return (int)b.capacity(); }
    char16_t operator[](int i) const { return (char16_t)(unsigned char)b[(size_t)i]; }
    String ToString() override { return String(b); }
    String ToString(int start, int n) { return String(b.substr((size_t)start, (size_t)n)); }
};

// Array-taking Str members
inline std::vector<char16_t> Str::CharsTmp(const String& s) {
    const std::string& t = detail::S(s); std::vector<char16_t> u;
    u.reserve(t.size());
    for (size_t i = 0; i < t.size();) {
        unsigned char c = (unsigned char)t[i]; uint32_t cp; int n;
        if (c < 0x80) { cp = c; n = 1; } else if ((c >> 5) == 6) { cp = c & 0x1F; n = 2; } else if ((c >> 4) == 14) { cp = c & 0x0F; n = 3; } else { cp = c & 0x07; n = 4; }
        for (int k = 1; k < n && i + k < t.size(); k++) cp = (cp << 6) | ((unsigned char)t[i + k] & 0x3F);
        i += n;
        if (cp >= 0x10000) { cp -= 0x10000; u.push_back((char16_t)(0xD800 + (cp >> 10))); u.push_back((char16_t)(0xDC00 + (cp & 0x3FF))); } else u.push_back((char16_t)cp);
    }
    return u;
}
inline Array<char16_t>* Str::ToCharArray(const String& s) {
    const std::string& t = detail::S(s); std::vector<char16_t> u;
    for (size_t i = 0; i < t.size();) {
        unsigned char c = (unsigned char)t[i]; uint32_t cp; int n;
        if (c < 0x80) { cp = c; n = 1; } else if ((c >> 5) == 6) { cp = c & 0x1F; n = 2; } else if ((c >> 4) == 14) { cp = c & 0x0F; n = 3; } else { cp = c & 0x07; n = 4; }
        for (int k = 1; k < n && i + k < t.size(); k++) cp = (cp << 6) | ((unsigned char)t[i + k] & 0x3F);
        i += n;
        if (cp >= 0x10000) { cp -= 0x10000; u.push_back((char16_t)(0xD800 + (cp >> 10))); u.push_back((char16_t)(0xDC00 + (cp & 0x3FF))); } else u.push_back((char16_t)cp);
    }
    Array<char16_t>* a = new Array<char16_t>((int)u.size()); for (size_t i = 0; i < u.size(); i++) (*a)[(int)i] = u[i]; return a;
}
inline Array<String>* Str::Split(const String& s, Array<char16_t>* seps) {
    const std::string& t = detail::S(s);
    std::vector<std::string> parts; std::string cur;
    // string.Split((char[])null) / Split() splits at white space; a null array used to be dereferenced here (crash on reading the saved histogram).
    const bool white = seps == nullptr || seps->Length() == 0;
    for (char c : t) {
        bool sep = false;
        if (white) sep = (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f');
        else for (int i = 0; i < seps->Length(); i++) if ((*seps)[i] == (char16_t)(unsigned char)c) { sep = true; break; }
        if (sep) { parts.push_back(cur); cur.clear(); } else cur += c;
    }
    parts.push_back(cur);
    Array<String>* r = new Array<String>((int)parts.size());
    for (size_t i = 0; i < parts.size(); i++) (*r)[(int)i] = String(parts[i]);
    return r;
}
inline Array<String>* Str::Split(const String& s, char16_t sep) { Array<char16_t>* a = new Array<char16_t>(1); (*a)[0] = sep; Array<String>* r = Split(s, a); delete a; return r; }
inline String Str::TrimStart(const String& s, Array<char16_t>* cs) {
    const std::string& t = detail::S(s); size_t a = 0;
    for (; a < t.size(); a++) { bool m = false; for (int i = 0; i < cs->Length(); i++) if ((*cs)[i] == (char16_t)(unsigned char)t[a]) m = true; if (!m) break; }
    return String(t.substr(a));
}
inline String Str::TrimEnd(const String& s, Array<char16_t>* cs) {
    const std::string& t = detail::S(s); size_t b = t.size();
    for (; b > 0; b--) { bool m = false; for (int i = 0; i < cs->Length(); i++) if ((*cs)[i] == (char16_t)(unsigned char)t[b - 1]) m = true; if (!m) break; }
    return String(t.substr(0, b));
}

// BitConverter / Convert
struct BitConverter {
    static constexpr bool IsLittleEndian = true;
    static double Int64BitsToDouble(int64_t b) { double d; memcpy(&d, &b, 8); return d; }
    static float Int32BitsToSingle(int32_t b) { float f; memcpy(&f, &b, 4); return f; }
    static int32_t SingleToInt32Bits(float f) { int32_t b; memcpy(&b, &f, 4); return b; }
    static int64_t DoubleToInt64Bits(double d) { int64_t b; memcpy(&b, &d, 8); return b; }
    template <class T> static T rd(Array<uint8_t>* a, int i) { T v; if (i < 0 || i + (int)sizeof(T) > a->Length()) Throw("ArgumentOutOfRangeException"); memcpy(&v, &(*a)[i], sizeof(T)); return v; }
    static int16_t ToInt16(Array<uint8_t>* a, int i) { return rd<int16_t>(a, i); }
    static uint16_t ToUInt16(Array<uint8_t>* a, int i) { return rd<uint16_t>(a, i); }
    static int32_t ToInt32(Array<uint8_t>* a, int i) { return rd<int32_t>(a, i); }
    static uint32_t ToUInt32(Array<uint8_t>* a, int i) { return rd<uint32_t>(a, i); }
    static int64_t ToInt64(Array<uint8_t>* a, int i) { return rd<int64_t>(a, i); }
    static uint64_t ToUInt64(Array<uint8_t>* a, int i) { return rd<uint64_t>(a, i); }
    static float ToSingle(Array<uint8_t>* a, int i) { return rd<float>(a, i); }
    static double ToDouble(Array<uint8_t>* a, int i) { return rd<double>(a, i); }
    static bool ToBoolean(Array<uint8_t>* a, int i) { return (*a)[i] != 0; }
    template <class T> static Array<uint8_t>* GetBytes(T v) { Array<uint8_t>* a = new Array<uint8_t>((int)sizeof(T)); memcpy(&(*a)[0], &v, sizeof(T)); return a; }
};
inline double ObjToDouble(Object* o) {
    if (!o) Throw("NullReferenceException");
    if (auto* b = dynamic_cast<Boxed<float>*>(o)) return b->v;
    if (auto* b = dynamic_cast<Boxed<double>*>(o)) return b->v;
    if (auto* b = dynamic_cast<Boxed<int32_t>*>(o)) return b->v;
    if (auto* b = dynamic_cast<Boxed<uint32_t>*>(o)) return b->v;
    if (auto* b = dynamic_cast<Boxed<int64_t>*>(o)) return (double)b->v;
    if (auto* b = dynamic_cast<Boxed<String>*>(o)) { double d; if (!Double::TryParse(b->v, d)) Throw("FormatException"); return d; }
    Throw("InvalidCastException");
}
struct Convert {
    static String ToBase64String(Array<uint8_t>* a) {
        static const char* tb = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; std::string o; int n = a->Length();
        for (int i = 0; i < n; i += 3) { uint32_t v = (uint32_t)(*a)[i] << 16 | (i + 1 < n ? (uint32_t)(*a)[i + 1] << 8 : 0) | (i + 2 < n ? (uint32_t)(*a)[i + 2] : 0);
            o += tb[(v >> 18) & 63]; o += tb[(v >> 12) & 63]; o += i + 1 < n ? tb[(v >> 6) & 63] : '='; o += i + 2 < n ? tb[v & 63] : '='; }
        return String(o);
    }
    static Array<uint8_t>* FromBase64String(const String& s) {
        std::vector<uint8_t> o; uint32_t acc = 0; int bits = 0;
        for (char c : s.str()) { int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1; if (d < 0) continue; acc = acc << 6 | (uint32_t)d; bits += 6; if (bits >= 8) { bits -= 8; o.push_back((uint8_t)(acc >> bits)); acc &= (1u << bits) - 1; } }
        auto* r = new Array<uint8_t>((int)o.size()); for (size_t i = 0; i < o.size(); i++) (*r)[(int)i] = o[i]; return r;
    }
    static float ToSingle(Object* o) { return (float)ObjToDouble(o); }
    static double ToDouble(Object* o) { return ObjToDouble(o); }
    template <class C> static double ToDouble(Object* o, C*) { return ObjToDouble(o); }
    static int32_t ToInt32(Object* o) { return (int32_t)std::nearbyint(ObjToDouble(o)); }
    static bool ToBoolean(Object* o) {
        if (auto* b = dynamic_cast<Boxed<bool>*>(o)) return b->v;
        if (auto* b = dynamic_cast<Boxed<String>*>(o)) return Boolean::Parse(b->v);
        return ObjToDouble(o) != 0;
    }
    static int32_t ToInt32(const String& s) { return Int32::Parse(s); }
    static int32_t ToInt32(const String& s, int base) { char* e; long v = strtol(detail::S(s).c_str(), &e, base); if (*e) Throw("FormatException"); return (int32_t)v; }
    static int32_t ToInt32(double v) { return (int32_t)std::nearbyint(v); }
    static int32_t ToInt32(float v) { return (int32_t)std::nearbyint(v); }
    static int32_t ToInt32(int32_t v) { return v; }
    static int32_t ToInt32(bool v) { return v ? 1 : 0; }
    static int32_t ToInt32(char16_t v) { return (int32_t)v; }
    static float ToSingle(const String& s) { return Single::Parse(s); }
    static float ToSingle(double v) { return (float)v; }
    static float ToSingle(int32_t v) { return (float)v; }
    static double ToDouble(const String& s) { return Double::Parse(s); }
    static double ToDouble(double v) { return v; }
    static bool ToBoolean(const String& s) { return Boolean::Parse(s); }
    static bool ToBoolean(int32_t v) { return v != 0; }
    static bool ToBoolean(bool v) { return v; }
    static uint8_t ToByte(int32_t v) { return (uint8_t)v; }
    static String ToString(int32_t v) { return ToStr(v); }
    static String ToString(const String& s) { return s; }
    static int64_t ToInt64(Object* o) { return (int64_t)std::llround(ObjToDouble(o)); }
    template <class P> static int64_t ToInt64(Object* o, P*) { return ToInt64(o); }
    static int64_t ToInt64(int32_t v) { return v; }
    static int64_t ToInt64(const String& s) { return Int64::Parse(s); }
};

// System.Linq on the collections the game uses
struct Enumerable {
    template <class T> static int Count(List<T>* l) { return l->Count(); }
    template <class T> static int Count(Array<T>* a) { return a->Length(); }
    template <class T> static int Count(LinkedList<T>* l) { return l->Count(); }
    template <class T> static int Count(Queue<T>* q) { return q->Count(); }
    template <class T> static int Count(Stack<T>* q) { return q->Count(); }
    template <class K, class V> static int Count(Dictionary<K, V>* d) { return d->Count(); }
    template <class T, class P> static int Count(List<T>* l, P pred) { int n = 0; for (int i = 0; i < l->Count(); i++) if (pred((*l)[i])) n++; return n; }
    template <class T> static T First(List<T>* l) { if (l->Count() == 0) Throw("InvalidOperationException: Sequence contains no elements"); return (*l)[0]; }
    template <class T> static T Last(List<T>* l) { if (l->Count() == 0) Throw("InvalidOperationException: Sequence contains no elements"); return (*l)[l->Count() - 1]; }
    template <class T> static T ElementAt(List<T>* l, int i) { return (*l)[i]; }
    template <class T> static T First(Array<T>* l) { return (*l)[0]; }
    template <class T> static T Last(Array<T>* l) { return (*l)[l->Length() - 1]; }
    template <class T> static Array<T>* ToArray(List<T>* l) { return l->ToArray(); }
};

template <class T> using IList = List<T>;

} // namespace cs

namespace std {
template <class K, class V> struct hash<cs::KeyValuePair<K, V>> {
    size_t operator()(const cs::KeyValuePair<K, V>& p) const { return hash<K>()(p.key) * 31u + hash<V>()(p.value); }
};
template <> struct hash<cs::String> {
    size_t operator()(const cs::String& s) const { return hash<string>()(s.str()); }
};
}

#include "cs_sets.h"   // HashSet, SortedSet, SortedDictionary, IComparer (Bookworm)
