// cs_sets.h - HashSet<T>, SortedSet<T>, SortedDictionary<K,V>, IComparer/IComparable/IEquatable markers.
// Included at the end of cs_runtime.h (Bookworm needs these; the Zuma runtime had none of them).
//  * HashSet iterates in insertion order (removed slots are skipped), like Dictionary in this runtime.
//  * SortedSet / SortedDictionary keep their elements sorted by the comparer given at construction:
//    a StringComparer, an IComparer<T>/Comparer<T>, or the default (String: ordinal; classes/structs: T::CompareTo; numbers: <).
//  * A class C# object is a pointer (cs::SortedSet<T>*), exactly like cs::List.
#pragma once
#include <map>
#include <functional>
#include <algorithm>
#include <type_traits>

namespace cs {

// System.Collections.Generic.IComparer<T>: user comparers derive from it (the game: CollisionPairComparer, SoundDescComparer)
template <class T> struct IComparer : Object { virtual int Compare(T x, T y) = 0; };
// marker bases (the game's classes list them; the members they require are ordinary methods of the class)
template <class T> struct IComparable { };
template <class T> struct IEquatable { };

namespace setdetail {
template <class T, class = void> struct HasCompareTo : std::false_type {};
template <class T> struct HasCompareTo<T, std::void_t<decltype(std::declval<T>()->CompareTo(std::declval<T>()))>> : std::true_type {};
template <class T, class = void> struct HasCompareToV : std::false_type {};
template <class T> struct HasCompareToV<T, std::void_t<decltype(std::declval<T&>().CompareTo(std::declval<T>()))>> : std::true_type {};

inline std::string lowered(const std::string& s) { std::string t = s; for (auto& c : t) c = (char)tolower((unsigned char)c); return t; }

template <class T> int DefaultCompare(const T& a, const T& b) {
    if constexpr (std::is_same<T, String>::value) { int c = a.str().compare(b.str()); return c < 0 ? -1 : (c > 0 ? 1 : 0); }
    else if constexpr (std::is_pointer<T>::value) { static_assert(HasCompareTo<T>::value, "SortedSet/SortedDictionary key class needs CompareTo"); return a->CompareTo(b); }
    else if constexpr (HasCompareToV<T>::value) { T t = a; return t.CompareTo(b); }
    else return a < b ? -1 : (b < a ? 1 : 0);
}
template <class T> std::function<int(const T&, const T&)> MakeCmp(StringComparer* c) {
    if constexpr (std::is_same<T, String>::value) {
        if (c != nullptr && c->ignoreCase)
            return [](const T& a, const T& b) { int r = lowered(a.str()).compare(lowered(b.str())); return r < 0 ? -1 : (r > 0 ? 1 : 0); };
    }
    (void)c;
    return &DefaultCompare<T>;
}
template <class T, class C> std::function<int(const T&, const T&)> MakeCmpI(C* c) {
    return [c](const T& a, const T& b) { return c->Compare(a, b); };
}
} // namespace setdetail

// ---------------------------------------------------------------- HashSet
template <class T>
struct HashSet {
    struct Entry { T v; bool alive; };
    std::vector<Entry> e;
    std::unordered_map<T, int> idx;
    int dead = 0;
    bool ic = false;   // StringComparer.OrdinalIgnoreCase (String elements only)

    HashSet() {}
    explicit HashSet(StringComparer* c) : ic(c != nullptr && c->ignoreCase) {}
    template <class C, class = decltype(std::declval<C*>()->begin())> explicit HashSet(C* src) { if (src) for (auto x : *src) Add(x); }
    template <class C, class = decltype(std::declval<C*>()->begin())> HashSet(C* src, StringComparer* c) : ic(c != nullptr && c->ignoreCase) { if (src) for (auto x : *src) Add(x); }

    T nk(const T& k) const {
        if constexpr (std::is_same<T, String>::value) { if (ic) return String(setdetail::lowered(k.str())); }
        return k;
    }
    int Count() const { return (int)idx.size(); }
    bool Contains(const T& k) const { return idx.find(nk(k)) != idx.end(); }
    bool Add(const T& k) {
        if (idx.find(nk(k)) != idx.end()) return false;
        idx[nk(k)] = (int)e.size(); e.push_back(Entry{k, true});
        return true;
    }
    bool Remove(const T& k) {
        auto it = idx.find(nk(k));
        if (it == idx.end()) return false;
        e[it->second].alive = false; e[it->second].v = T(); dead++;
        idx.erase(it);
        if (dead > 16 && dead * 2 > (int)e.size()) compact();
        return true;
    }
    void compact() {
        std::vector<Entry> n; n.reserve(idx.size());
        for (auto& x : e) if (x.alive) n.push_back(x);
        e.swap(n); dead = 0;
        for (int i = 0; i < (int)e.size(); i++) idx[nk(e[i].v)] = i;
    }
    void Clear() { e.clear(); idx.clear(); dead = 0; }
    int RemoveWhere(std::function<bool(T)> pred) {
        std::vector<T> gone;
        for (auto& x : e) if (x.alive && pred(x.v)) gone.push_back(x.v);
        for (auto& g : gone) Remove(g);
        return (int)gone.size();
    }
    void CopyTo(Array<T>* a) { int i = 0; for (auto& x : e) if (x.alive) (*a)[i++] = x.v; }
    void UnionWith(HashSet<T>* o) { if (o) for (auto x : *o) Add(x); }
    void ExceptWith(HashSet<T>* o) { if (o) { std::vector<T> t; for (auto x : *o) t.push_back(x); for (auto& x : t) Remove(x); } }

    struct Iter {
        HashSet* d; int i;
        void skip() { while (i < (int)d->e.size() && !d->e[i].alive) i++; }
        const T& operator*() const { return d->e[i].v; }
        Iter& operator++() { i++; skip(); return *this; }
        bool operator!=(const Iter& o) const { return i != o.i; }
    };
    Iter begin() { Iter it{this, 0}; it.skip(); return it; }
    Iter end() { return Iter{this, (int)e.size()}; }
    struct Enumerator {
        HashSet* d; int i;
        bool MoveNext() { i++; while (i < (int)d->e.size() && !d->e[i].alive) i++; return i < (int)d->e.size(); }
        T Current() { return d->e[i].v; }
    };
    Enumerator GetEnumerator() { return Enumerator{this, -1}; }
};

// ---------------------------------------------------------------- SortedSet
template <class T>
struct SortedSet {
    std::vector<T> v;
    std::function<int(const T&, const T&)> cmp;

    struct NoCmp {};
    explicit SortedSet(NoCmp) {}
    SortedSet() : cmp(setdetail::MakeCmp<T>(nullptr)) {}
    explicit SortedSet(StringComparer* c) : cmp(setdetail::MakeCmp<T>(c)) {}
    explicit SortedSet(IComparer<T>* c) : cmp(setdetail::MakeCmpI<T>(c)) {}
    explicit SortedSet(Comparer<T>* c) : cmp(setdetail::MakeCmpI<T>(c)) {}
    // a user comparer class (translated IComparer<T> implementer) whatever its base
    template <class C, class = decltype(std::declval<C*>()->Compare(std::declval<T>(), std::declval<T>())), class = std::enable_if_t<!std::is_convertible<C*, IComparer<T>*>::value && !std::is_convertible<C*, Comparer<T>*>::value>> explicit SortedSet(C* c, int = 0) : cmp(setdetail::MakeCmpI<T>(c)) {}
    template <class C, class = decltype(std::declval<C*>()->begin())> explicit SortedSet(C* src) : SortedSet() { if (src) for (auto x : *src) Add(x); }
    template <class C, class = decltype(std::declval<C*>()->begin())> SortedSet(C* src, StringComparer* c) : SortedSet(c) { if (src) for (auto x : *src) Add(x); }

    typename std::vector<T>::iterator lb(const T& k) { return std::lower_bound(v.begin(), v.end(), k, [this](const T& a, const T& b) { return cmp(a, b) < 0; }); }
    int Count() const { return (int)v.size(); }
    bool Contains(const T& k) { auto it = lb(k); return it != v.end() && cmp(*it, k) == 0; }
    bool Add(const T& k) {
        auto it = lb(k);
        if (it != v.end() && cmp(*it, k) == 0) return false;
        v.insert(it, k);
        return true;
    }
    bool Remove(const T& k) {
        auto it = lb(k);
        if (it == v.end() || cmp(*it, k) != 0) return false;
        v.erase(it);
        return true;
    }
    void Clear() { v.clear(); }
    int RemoveWhere(std::function<bool(T)> pred) {
        int n = 0;
        for (size_t i = 0; i < v.size();) { if (pred(v[i])) { v.erase(v.begin() + i); n++; } else i++; }
        return n;
    }
    T Min() { return v.empty() ? T() : v.front(); }
    T Max() { return v.empty() ? T() : v.back(); }
    List<T>* Reverse() { List<T>* r = new List<T>(); for (size_t i = v.size(); i > 0; i--) r->Add(v[i - 1]); return r; }
    SortedSet* GetViewBetween(const T& lo, const T& hi) { auto* r = new SortedSet(NoCmp{}); r->cmp = cmp; for (auto& x : v) if (cmp(x, lo) >= 0 && cmp(x, hi) <= 0) r->v.push_back(x); return r; }   // a snapshot, not a live view
    void UnionWith(SortedSet<T>* o) { if (o) for (auto x : o->v) Add(x); }
    void CopyTo(Array<T>* a) { for (size_t i = 0; i < v.size(); i++) (*a)[(int)i] = v[i]; }

    typename std::vector<T>::iterator begin() { return v.begin(); }
    typename std::vector<T>::iterator end() { return v.end(); }
    struct Enumerator {
        SortedSet* d; int i;
        bool MoveNext() { i++; return i < (int)d->v.size(); }
        T Current() { return d->v[i]; }
    };
    Enumerator GetEnumerator() { return Enumerator{this, -1}; }
};

// ---------------------------------------------------------------- SortedDictionary
template <class K, class V>
struct SortedDictionary {
    using CmpFn = std::function<int(const K&, const K&)>;
    struct Less { CmpFn c; bool operator()(const K& a, const K& b) const { return c(a, b) < 0; } };
    std::map<K, V, Less> m;

    SortedDictionary() : m(Less{setdetail::MakeCmp<K>(nullptr)}) {}
    explicit SortedDictionary(StringComparer* c) : m(Less{setdetail::MakeCmp<K>(c)}) {}
    explicit SortedDictionary(IComparer<K>* c) : m(Less{setdetail::MakeCmpI<K>(c)}) {}
    explicit SortedDictionary(Comparer<K>* c) : m(Less{setdetail::MakeCmpI<K>(c)}) {}
    template <class C, class = decltype(std::declval<C*>()->Compare(std::declval<K>(), std::declval<K>())), class = std::enable_if_t<!std::is_convertible<C*, IComparer<K>*>::value && !std::is_convertible<C*, Comparer<K>*>::value>> explicit SortedDictionary(C* c, int = 0) : m(Less{setdetail::MakeCmpI<K>(c)}) {}
    explicit SortedDictionary(SortedDictionary<K, V>* other) : m(other ? other->m : std::map<K, V, Less>(Less{setdetail::MakeCmp<K>(nullptr)})) {}

    int Count() const { return (int)m.size(); }
    bool ContainsKey(const K& k) const { return m.find(k) != m.end(); }
    bool TryGetValue(const K& k, V& out) const {
        auto it = m.find(k);
        if (it == m.end()) return false;
        out = it->second;
        return true;
    }
    void Add(const K& k, const V& val) {
        if (m.find(k) != m.end()) Throw("SortedDictionary.Add: duplicate key");
        m.emplace(k, val);
    }
    bool Remove(const K& k) { return m.erase(k) > 0; }
    void Clear() { m.clear(); }
    V& operator[](const K& k) { return m[k]; }
    List<K>* Keys() { List<K>* r = new List<K>(); for (auto& x : m) r->Add(x.first); return r; }
    List<V>* Values() { List<V>* r = new List<V>(); for (auto& x : m) r->Add(x.second); return r; }

    struct Iter {
        typename std::map<K, V, Less>::iterator it;
        KeyValuePair<K, V> operator*() const { return KeyValuePair<K, V>(it->first, it->second); }
        Iter& operator++() { ++it; return *this; }
        bool operator!=(const Iter& o) const { return it != o.it; }
    };
    Iter begin() { return Iter{m.begin()}; }
    Iter end() { return Iter{m.end()}; }
    struct Enumerator {
        SortedDictionary* d; typename std::map<K, V, Less>::iterator it; bool started;
        bool MoveNext() { if (!started) { started = true; it = d->m.begin(); } else ++it; return it != d->m.end(); }
        KeyValuePair<K, V> Current() { return KeyValuePair<K, V>(it->first, it->second); }
    };
    Enumerator GetEnumerator() { return Enumerator{this, m.begin(), false}; }
};

} // namespace cs
