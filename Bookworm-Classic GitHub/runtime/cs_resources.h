// cs_resources.h - CultureInfo, Thread (the bits the game touches) and ResourceManager.  v0.2
// ResourceManager.GetString(name, culture) is the game's FALLBACK string table (865 calls in the report): TextManager.getString(id)
// reads the language's text/text_XX.txt kit first and only falls back to this for ids the kit does not have. The data comes from
// the .resx files via tools/gen_resources.py, which emits a table per culture and registers it here.
// Lookup follows .NET: exact culture ("fr-FR"), then its parent ("fr"), then the neutral table; a missing name gives null.
#pragma once
#include <cstdio>
#include <chrono>
#include "cs_runtime.h"
#include <thread>
#include <chrono>
#include <cstring>

namespace cs {

struct CultureInfo : Object {
    String name_;
    CultureInfo() : name_("") {}
    explicit CultureInfo(const String& name) : name_(name) {}
    String Name() const { return name_; }
    String TwoLetterISOLanguageName() const {
        const std::string& s = name_.str();
        size_t dash = s.find('-');
        return String(dash == std::string::npos ? s : s.substr(0, dash));
    }
    String ToString() override { return name_; }
    static CultureInfo* InvariantCulture() { static CultureInfo c(""); return &c; }
    // the UI culture of the (single) game thread; defaults to en-US, changed with SetCurrentUICulture
    static CultureInfo*& CurrentUICultureRef() { static CultureInfo def("en-US"); static CultureInfo* cur = &def; return cur; }
    static CultureInfo* CurrentUICulture() { return CurrentUICultureRef(); }
    static void SetCurrentUICulture(CultureInfo* c) { CurrentUICultureRef() = c; }
    // number/date formatting culture; nothing in the shims uses it yet, but the game assigns it
    static CultureInfo*& CurrentCultureRef() { static CultureInfo def("en-US"); static CultureInfo* cur = &def; return cur; }
};

// Thread.CurrentThread.CurrentUICulture and Thread.Sleep. Real threads (Start, background loader) belong to the platform layer.
struct Thread : Object {
    static Thread* CurrentThread() { static Thread t; return &t; }
    CultureInfo* CurrentUICulture() const { return CultureInfo::CurrentUICulture(); }
    CultureInfo* CurrentCulture() const { return CultureInfo::CurrentCultureRef(); }
    // property setters use the set_X(value) convention (same as the translator's user-property setters).
    // TextManager does: Thread.CurrentThread.CurrentCulture = c; Thread.CurrentThread.CurrentUICulture = c;
    void set_CurrentUICulture(CultureInfo* c) { CultureInfo::SetCurrentUICulture(c); }
    void set_CurrentCulture(CultureInfo* c) { CultureInfo::CurrentCultureRef() = c; }
    static void Sleep(int32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
    // new Thread(proc).Start(): runs the proc synchronously (the Vita loader can be made async later).
    std::function<void()> proc;
    std::function<void(Object*)> procP;
    Thread() {}
    // a generic lambda converts to both std::function types, so the ctor is chosen by invocability
    template <class F, std::enable_if_t<std::is_invocable<F>::value, int> = 0> Thread(F f) : proc(std::move(f)) {}
    template <class F, std::enable_if_t<!std::is_invocable<F>::value && std::is_invocable<F, Object*>::value, int> = 0> Thread(F f) : procP(std::move(f)) {}
    // Logged: the proc runs inline, so the caller does not continue until the whole "thread" has finished.
    void RunLogged(Object* arg, bool hasArg)
    {
        static int n = 0; int id = ++n;
        auto t0 = std::chrono::steady_clock::now();
#ifndef ZUMA_RELEASE
        std::fprintf(stderr, "[thread] #%d Start (runs synchronously)\n", id);
#endif
        if (hasArg) { if (procP) procP(arg); else if (proc) proc(); }
        else { if (proc) proc(); else if (procP) procP(nullptr); }
#ifndef ZUMA_RELEASE
        std::fprintf(stderr, "[thread] #%d returned after %lld ms\n", id, (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
#endif
    }
    // The platform layer may install a spawner (Vita: a real thread for the resource loader). It is used only for threads marked IsBackground.
    typedef bool (*SpawnFn)(std::function<void()>* job);   // takes ownership of job when it returns true
    static SpawnFn& SpawnHook() { static SpawnFn f = nullptr; return f; }
    void Start()
    {
        if (IsBackground && proc && SpawnHook()) {
            std::function<void()>* job = new std::function<void()>(proc);
            if (SpawnHook()(job)) return;
            delete job;
        }
        RunLogged(nullptr, false);
    }
    void Start(Object* arg) { RunLogged(arg, true); }
    void Start(const String& arg) { Start(new Boxed<String>(arg)); }
    void Join() {}
    bool IsBackground = false;
    void set_IsBackground(bool b) { IsBackground = b; }
};

struct Uri : Object {
    String s;
    Uri() {}
    explicit Uri(const String& u) : s(u) {}
    static bool IsHexDigit(char16_t c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
    String ToString() override { return s; }
};

struct WaitHandle : Object {
    virtual void WaitOne() {}
    virtual bool WaitOne(int32_t) { return true; }
};
struct ManualResetEvent : WaitHandle {
    bool state;
    ManualResetEvent() : state(false) {}
    explicit ManualResetEvent(bool initial) : state(initial) {}
    bool Set() { state = true; return true; }
    bool Reset() { state = false; return true; }
};

struct ResEntry { const char* name; const char* value; };   // tables are sorted by name (bytewise)

struct ResourceManager : Object {
    struct Table { String culture; const ResEntry* entries; size_t count; };
    std::vector<Table> tables;

    ResourceManager() {}
    // culture "" is the neutral table
    void AddTable(const String& culture, const ResEntry* entries, size_t count) { tables.push_back(Table{culture, entries, count}); }

    String GetString(const String& name, CultureInfo* culture) {
        if (culture == nullptr) culture = CultureInfo::CurrentUICulture();
        const std::string c = culture->Name().str();   // copy: Name() returns a temporary
        if (!c.empty()) {
            if (const char* v = Find(c, name)) return String(v);
            size_t dash = c.find('-');
            if (dash != std::string::npos)
                if (const char* v = Find(c.substr(0, dash), name)) return String(v);
        }
        if (const char* v = Find("", name)) return String(v);
        return String();   // null, like .NET
    }
    String GetString(const String& name) { return GetString(name, nullptr); }

private:
    const char* Find(const std::string& culture, const String& name) const {
        for (const Table& t : tables) {
            if (t.culture.str() != culture) continue;
            size_t lo = 0, hi = t.count;
            while (lo < hi) {
                size_t mid = (lo + hi) / 2;
                int cmp = std::strcmp(t.entries[mid].name, name.c_str());
                if (cmp == 0) return t.entries[mid].value;
                if (cmp < 0) lo = mid + 1; else hi = mid;
            }
        }
        return nullptr;
    }
};

} // namespace cs
