#!/usr/bin/env python3
"""prep_bookworm_src.py <bookworm-enhanced repo folder> <out folder, e.g. work_src>

The input is a clone of https://github.com/aidrum/bookworm-enhanced (it holds the folders Bookworm/ and SexyFramework/).
Copies the two C# projects into <out>/BookwormGame_src and <out>/SexyFramework_src (no Content/, no obj/bin, no csproj) and applies
the Vita patches: text replacements, each of which must match EXACTLY once (or the stated count). The repo clone is never modified.
Run with python3 (standard library only). Prints 'applied' / 'NOT APPLIED' per patch and ends with 'Patches not applied: N'.

Every change to game code is a patch in this file, appended before the final summary, with a comment saying why.
Never edit the generated C++ by hand.

Unlike Peggle (ILSpy output, tab indented), Bookworm's source is the original C# (4-space indent, some files tab indented), so
patches here use regexes that tolerate whitespace, or exact text copied from the repo.

Left out on purpose: Bookworm.Android / .Desktop / .iOS (host projects, replaced by the Vita main.cpp),
SdlWindow.cs (desktop SDL P/Invoke), VorbisMusicPlayer.cs (NVorbis + Threads + DynamicSoundEffectInstance; the Vita uses a native stb_vorbis player).
"""
import os, re, shutil, sys

src_root, out_root = sys.argv[1], sys.argv[2]
KEEP = {"Bookworm": "BookwormGame_src", "SexyFramework": "SexyFramework_src"}
DROP_FILES = {"VorbisMusicPlayer.cs", "SdlWindow.cs"}
failed = 0

if os.path.exists(out_root):
    shutil.rmtree(out_root)
for d, name in KEEP.items():
    s = os.path.join(src_root, d)
    if not os.path.isdir(s):
        sys.exit(f"missing folder: {s}")
    shutil.copytree(s, os.path.join(out_root, name),
                    ignore=shutil.ignore_patterns("obj", "bin", "*.csproj", "Properties", "*.resx", "Content"))
for dp, _, fns in os.walk(out_root):
    for fn in fns:
        if fn in DROP_FILES:
            os.remove(os.path.join(dp, fn))
            print("dropped", fn)


def find(fn):
    hits = [os.path.join(dp, fn) for dp, _, fns in os.walk(out_root) if fn in fns]
    if len(hits) != 1:
        sys.exit(f"expected exactly one {fn}, found {len(hits)}")
    return hits[0]


def read(p):
    with open(p, encoding="utf-8-sig", newline="") as f:
        return f.read().replace("\r\n", "\n")


def write(p, t):
    with open(p, "w", encoding="utf-8", newline="") as f:
        f.write(t)


def replace_once(fn, old, new, label):
    global failed
    p = find(fn)
    t = read(p)
    if t.count(old) != 1:
        print(f"NOT APPLIED ({t.count(old)} matches) {fn}: {label}")
        failed += 1
        return
    write(p, t.replace(old, new))
    print(f"applied {fn}: {label}")


def regex_all(fn, pattern, repl, label, expect=None, flags=0):
    global failed
    p = find(fn)
    t = read(p)
    t2, n = re.subn(pattern, repl, t, flags=flags)
    if n == 0 or (expect is not None and n != expect):
        print(f"NOT APPLIED ({n} matches) {fn}: {label}")
        failed += 1
        return
    write(p, t2)
    print(f"applied {fn}: {label} ({n}x)")


def rename_everywhere(pattern, repl, label):
    n = 0
    for dp, _, fns in os.walk(out_root):
        for fn in fns:
            if fn.endswith(".cs"):
                p = os.path.join(dp, fn)
                t = read(p)
                t2, k = re.subn(pattern, repl, t)
                if k:
                    write(p, t2)
                    n += k
    print(f"applied (all files): {label} ({n}x)")


def remove_method(fn, header, label):
    """Delete a whole method (header text up to its matching closing brace, plus the blank line after)."""
    global failed
    p = find(fn)
    t = read(p)
    i = t.find(header)
    if i < 0 or t.count(header) != 1:
        print(f"NOT APPLIED (header) {fn}: {label}")
        failed += 1
        return
    i = t.rfind("\n", 0, i) + 1
    b = t.index("{", i)
    depth, j = 0, b
    while True:
        if t[j] == "{":
            depth += 1
        elif t[j] == "}":
            depth -= 1
            if depth == 0:
                break
        j += 1
    end = j + 1
    while t[end:end + 1] == "\n":
        end += 1
    write(p, t[:i] + t[end:])
    print(f"applied {fn}: {label}")


def deyield(fn, header_old, header_new, elem_type, label):
    """Turn a simple iterator method (only 'yield return X;' / 'yield break;') into one returning a List<elem_type>."""
    global failed
    p = find(fn)
    t = read(p)
    i = t.find(header_old)
    if i < 0 or t.count(header_old) != 1:
        print(f"NOT APPLIED (header) {fn}: {label}")
        failed += 1
        return
    b = t.index("{", i)
    depth, j = 0, b
    while True:
        if t[j] == "{":
            depth += 1
        elif t[j] == "}":
            depth -= 1
            if depth == 0:
                break
        j += 1
    body = t[b + 1:j]
    body = re.sub(r"yield return (.+?);", r"__r.Add(\1);", body)
    body = re.sub(r"yield break;", "return __r;", body)
    if "yield" in body:
        print(f"NOT APPLIED (complex iterator) {fn}: {label}")
        failed += 1
        return
    body = f"\n\t\tList<{elem_type}> __r = new List<{elem_type}>();" + body.rstrip() + "\n\t\treturn __r;\n\t"
    t = t[:i] + header_new + t[i + len(header_old):b + 1] + body + t[j:]
    write(p, t)
    print(f"applied {fn}: {label}")


def hoist_enum(class_file, enum_name, new_name, label):
    """Nested enum -> its own top-level file (a nested enum used in a base class signature makes headers include each other: C++ include cycles)."""
    global failed
    p = find(class_file)
    t = read(p)
    m = re.search(r"\n([ \t]*)public enum " + enum_name + r"\n\1\{.*?\n\1\}\n", t, re.S)
    if not m:
        print(f"NOT APPLIED (enum not found) {class_file}: {label}")
        failed += 1
        return
    indent = m.group(1)
    lines = m.group(0).strip("\n").split("\n")
    body = "\n".join(l[len(indent):] if l.startswith(indent) else l for l in lines)
    t = t[:m.start()] + "\n" + t[m.end():]
    write(p, t)
    write(os.path.join(os.path.dirname(p), new_name + ".cs"),
          "namespace Sexy;\n\n" + body.replace("enum " + enum_name, "enum " + new_name, 1) + "\n")
    print(f"applied {class_file}: hoisted enum {enum_name} -> {new_name}")


# =====================================================================================================================
# 1. Music: the platform player (native stb_vorbis) is injected by the Vita main.cpp; there is no managed fallback.
#    (VorbisMusicPlayer.cs is dropped above.)
replace_once("StreamMusicInterface.cs", "mPlayer = PlatformPlayer ?? new VorbisMusicPlayer();", "mPlayer = PlatformPlayer;",
             "no managed Vorbis fallback")

# 2. Iterators -> Lists (the C++ translation has no yield).
replace_once("ContentFS.cs", "public abstract IEnumerable<string> EnumerateFiles();", "public abstract List<string> EnumerateFiles();",
             "ContentSource.EnumerateFiles returns List")
deyield("ContentFS.cs", "public override IEnumerable<string> EnumerateFiles()", "public override List<string> EnumerateFiles()", "string",
        "FileContentSource.EnumerateFiles iterator -> List")

# 3. SexyAppBase: the 'after works' iterator yields exactly once and nothing overrides it: the first MoveNext() returned true, the second
#    false (=> finish loading). Same behaviour with a counter.
replace_once("SexyAppBase.cs", "private IEnumerable<bool> mLoadingThreadAfterWorksSteps;", "private int mLoadingThreadAfterWorksCalls;", "after-works field 1")
replace_once("SexyAppBase.cs", "private IEnumerator<bool> mLoadingThreadAfterWorksEnumerator;", "", "after-works field 2")
regex_all("SexyAppBase.cs",
          r"if \(mLoadingThreadAfterWorksSteps == null\)\s*\{.*?\}\s*if \(!mLoadingThreadAfterWorksEnumerator\.MoveNext\(\)\)",
          "mLoadingThreadAfterWorksCalls++;\n                if (mLoadingThreadAfterWorksCalls > 1)", "after-works consumer", expect=1, flags=re.S)
regex_all("SexyAppBase.cs",
          r"\n[ \t]*public virtual IEnumerable<bool> LoadingThreadAfterWorks\(\)\s*\{\s*yield return true;\s*\}\n", "\n",
          "remove LoadingThreadAfterWorks iterator", expect=1)

# 4. Loader: r1 runs the resource loader on the main thread, once, from StartLoadingThread (no System.Threading.Thread in the runtime yet).
#    The loading screen does not animate during the load. Replace with a per-frame step / native thread like Peggle's LoadingThreadStep later.
regex_all("SexyAppBase.cs",
          r"new Thread\(new ThreadStart\(LoadingThreadProcStub\)\)\s*\{\s*IsBackground = true\s*\}\.Start\(\);",
          "LoadingThreadProcStub();", "StartLoadingThread: run the loader synchronously", expect=1)

# 5. No network on the Vita: UpdateChecker (HttpClient + async + System.Text.Json) becomes a stub with the same API that never finds an update.
write(find("UpdateChecker.cs"), """using System;

namespace Sexy
{
    // Vita: the GitHub release check (HttpClient, async, System.Text.Json, Assembly version) is removed. Same API, never reports an update.
    public static class UpdateChecker
    {
        public const string RELEASES_PAGE_URL = "https://github.com/aidrum/bookworm-enhanced/releases/latest";

        public static bool HasUpdate
        {
            get { return false; }
        }

        public static void Start()
        {
        }

        public static bool TakeUpdate(out string theNewVersion, out string theUrl)
        {
            theNewVersion = "";
            theUrl = RELEASES_PAGE_URL;
            return false;
        }
    }
}
""")
print("replaced UpdateChecker.cs with offline stub")

# 6. More Games: the catalog download (HttpClient, async, Task, lock, ReadOnlySpan) is removed. MoreGamesEntry / MoreGamesCatalog stay (the
#    MoreGamesWidget screen still compiles; whether that screen is removed from the menu is a later decision), MoreGamesContent becomes a stub.
_p = find("MoreGamesContent.cs")
_t = read(_p)
_m = re.search(r"\n[ \t]*public sealed class MoreGamesContent : IDisposable", _t)
if not _m:
    print("NOT APPLIED MoreGamesContent.cs: stub MoreGamesContent")
    failed += 1
else:
    write(_p, _t[:_m.start()] + """
    public sealed class MoreGamesContent : IDisposable
    {
        /// <summary>Vita: the folder with the player's more_games.xml and its banners (set by VitaHost.Run).</summary>
        public static string Root;

        public MoreGamesCatalog Current
        {
            get { return null; }
        }

        public MoreGamesContent(string theStorageDirectory)
        {
        }

        public void StartAsync()
        {
        }

        public void Dispose()
        {
        }
    }
}
""")
    print("applied MoreGamesContent.cs: stub MoreGamesContent (no downloads)")
replace_once("BookWormApp.cs", "_ = mMoreGames.StartAsync();", "mMoreGames.StartAsync();", "StartAsync returns void")
replace_once("BookWormApp.cs", 'if (Environment.GetEnvironmentVariable("SEXY_DEBUG_SCRIPT") == null)', "if (true)", "no debug-script env var on the Vita")

# 7. Version string: the Assembly reflection is not translatable; the Vita build reports the port's own version.
regex_all("BookWormApp.cs", r"System\.Reflection\.Assembly anAssembly = typeof\(BookWormApp\)\.Assembly;.*?return aPlus >= 0 \? aVersion\.Substring\(0, aPlus\) : aVersion;",
          'return "1.2.0";', "GetBuildVersion: constant (Directory.Build.props Version)", expect=1, flags=re.S)

# =====================================================================================================================
# Generic syntax-level patches carried over from Peggle (each re-verified to match Bookworm's framework source exactly)

# C++ has no double.NegativeInfinity literal in the generated code
replace_once("Main.cs", "double mLastTapTime = double.NegativeInfinity;", "double mLastTapTime = -1.7976931348623157E+308;", "-infinity literal")
# NativeScreenSize is a Nullable<Point>; the translator loses the type arguments of unresolved XNA types
regex_all("Main.cs", r"NativeScreenSize\?\.X \?\? Constants\.DefaultWindowWidth",
          "(NativeScreenSize.HasValue ? NativeScreenSize.Value.X : Constants.DefaultWindowWidth)", "NativeScreenSize?.X", expect=1)
# ConfigParser: ?. on a call result
regex_all("ConfigParser.cs", r"(?:System\.IO\.)?Path\.GetDirectoryName\((\w+)\)\?\.Replace\('\\\\', '/'\) \?\? \"\"",
          lambda m: '(System.IO.Path.GetDirectoryName(' + m.group(1) + ') ?? "").Replace(\'\\\\\', \'/\')', "?. on GetDirectoryName", expect=2)
# MyTypedKeyCollection derives from KeyedCollection<int, TypedKey<T>>, which the C++ runtime does not have: plain class, same behaviour
# (insertion-ordered list; Contains/Remove look an item up by KeyIdentifier; the int indexer is a POSITION, as it is in KeyedCollection<int, ...>
# where an int argument binds to the index overload; the translator does not map this[int] on a generic class, so it is At()).
# Same replacement as the Peggle build's, with At() in place of the indexer.
write(find("MyTypedKeyCollection.cs"), """using System.Collections.Generic;

namespace Sexy;

internal class MyTypedKeyCollection<T> where T : struct
{
    public List<TypedKey<T>> Items = new List<TypedKey<T>>();

    private List<int> keys = new List<int>(50);

    public int Count
    {
        get { return Items.Count; }
    }

    // Keys are looked up by their KeyIdentifier (the animation tick), which is what KeyInterpolator* pass in; only when none matches is the
    // argument taken as a list position. (r8: the position-only version threw IndexOutOfRange at tick 50 and froze the menu.)
    public TypedKey<T> At(int index)
    {
        for (int i = 0; i < Items.Count; i++)
        {
            if (Items[i].KeyIdentifier == index)
            {
                return Items[i];
            }
        }
        return Items[index];
    }

    public void Add(TypedKey<T> item)
    {
        Items.Add(item);
        keys.Add(item.KeyIdentifier);
        keys.Sort();
    }

    public void Clear()
    {
        Items.Clear();
        keys.Clear();
    }

    public bool Contains(int key)
    {
        for (int i = 0; i < Items.Count; i++)
        {
            if (Items[i].KeyIdentifier == key)
            {
                return true;
            }
        }
        return false;
    }

    public bool Remove(int key)
    {
        for (int i = 0; i < Items.Count; i++)
        {
            if (Items[i].KeyIdentifier == key)
            {
                Items.RemoveAt(i);
                keys.Remove(key);
                return true;
            }
        }
        return false;
    }

    public int GetKeyAfter(int key)
    {
        int num = GetLastKey();
        int aBest = num;
        for (int i = 0; i < Items.Count; i++)
        {
            int aTick = Items[i].tick;
            if (aTick > key && aTick < aBest)
            {
                aBest = aTick;
            }
        }
        return aBest;
    }

    public int GetKeyBefore(int key)
    {
        int num = GetFirstKey();
        for (int i = 0; i < Items.Count; i++)
        {
            int aTick = Items[i].tick;
            if (aTick < key && aTick > num)
            {
                num = aTick;
            }
        }
        return num;
    }

    public int GetFirstKey()
    {
        if (keys.Count > 0)
        {
            return keys[0];
        }
        return 0;
    }

    public int GetLastKey()
    {
        return keys[keys.Count - 1];
    }

    public bool empty()
    {
        return Count == 0;
    }
}
""")
print("replaced MyTypedKeyCollection.cs")
replace_once("KeyInterpolator.cs", "foreach (TypedKey<T> item in rhs.mKeys)", "foreach (TypedKey<T> item in rhs.mKeys.Items)", "iterate the Items list")
for _kf in ("KeyInterpolatorGeneric.cs", "KeyInterpolatorFloat.cs", "KeyInterpolatorInt.cs", "KeyInterpolatorTPoint.cs"):
    regex_all(_kf, r"mKeys\[([^\[\]]+)\]", r"mKeys.At(\1)", "mKeys[i] -> mKeys.At(i)", expect=8)
# delegate type InterpolatorMethod -> System.Func
regex_all("KeyInterpolatorGeneric.cs", r"[ ]*public delegate T InterpolatorMethod\(float f, T a, T b\);\n", "", "drop the InterpolatorMethod delegate declaration (r2 renamed it into invalid C#)", expect=1)
regex_all("KeyInterpolatorGeneric.cs", r"KeyInterpolatorGeneric<T>\.InterpolatorMethod\b", "InterpolatorMethod", "drop the class qualifier before the rename", expect=2)
regex_all("KeyInterpolatorGeneric.cs", r"\bInterpolatorMethod\b", "System.Func<float, T, T, T>", "InterpolatorMethod -> Func", expect=2)
# nested enums hoisted to top-level files, then every use renamed
hoist_enum("ButtonWidget.cs", "ColorType", "ButtonWidget_ColorType", "ButtonWidget.ColorType")
hoist_enum("Dialog.cs", "DialogColour", "Dialog_DialogColour", "Dialog.DialogColour")
hoist_enum("Graphics.cs", "DrawMode", "Graphics_DrawMode", "Graphics.DrawMode")
rename_everywhere(r"\bButtonWidget\.ColorType\b", "ButtonWidget_ColorType", "ButtonWidget.ColorType uses")
rename_everywhere(r"\bDialog\.DialogColour\b", "Dialog_DialogColour", "Dialog.DialogColour uses")
rename_everywhere(r"\bGraphics\.DrawMode\b", "Graphics_DrawMode", "Graphics.DrawMode uses")
# Buffer: multi-dimensional array read/write helpers (never called)
for _h in ("public void WriteBoolean2DArray(bool[,] theBool)", "public void WriteLong2DArray(int[,] theLong)", "public void WriteLong3DArray(int[,,] theLong)",
           "public bool[,] ReadBoolean2DArray()", "public int[,] ReadLong2DArray()", "public int[,,] ReadLong3DArray()"):
    remove_method("Buffer.cs", _h, "unused: " + _h)
# {x.GetType()} inside interpolated log strings
for _nf in ("Widget.cs", "SexyAppBase.cs"):
    regex_all(_nf, r"\{(?:\w+\.)?GetType\(\)\}", "type", "GetType() in log strings " + _nf)
# MonoGame EffectPass collection indexer
regex_all("PrimitiveBatch.cs", r"\.Passes\[0\]", ".Passes.Get(0)", "Passes[0] -> Get(0)", expect=2)

# 10. Desktop debug aids read environment variables (SEXY_LAYOUT, SEXY_DEBUG_SCRIPT, SEXY_PERF). The Vita has none, and the SEXY_LAYOUT
#     string switch has 'case null:' which crashed the translator in r1 (non-constant string label). Removed; layout is picked by PickLayout.
regex_all("Constants.cs",
          r"string aForced = System\.Environment\.GetEnvironmentVariable\(\"SEXY_LAYOUT\"\);.*?\n            \}\n(?=        \}\n\n        private static void Force)",
          "LayoutForced = false;\n", "ChooseLayoutCore: no SEXY_LAYOUT override", expect=1, flags=re.S)
regex_all("DebugScript.cs",
          r"[ ]*string script = Environment\.GetEnvironmentVariable\(\"SEXY_DEBUG_SCRIPT\"\);.*?sSteps\.Add\(new Step \{[^\n]*\}\);\n            \}\n",
          "", "DebugScript.Init: no SEXY_DEBUG_SCRIPT", expect=1, flags=re.S)
replace_once("Main.cs", 'private static readonly bool gPerf = Environment.GetEnvironmentVariable("SEXY_PERF") == "1";',
             "private static readonly bool gPerf = false;", "no SEXY_PERF env var")

# 11. PARTIAL CLASSES. The translator emits one header/source per C# file, so 'partial class' parts in several files give
#     redefinitions and missing members (the biggest source of the r2 clang errors). Merge every part of a partial class into its
#     primary file (the one named after the class, else the first) and delete part files that end up with no types.
def _skip_lex(t, i):
    """If a comment / string / char literal starts at t[i], return the index just past it, else None."""
    n = len(t)
    c = t[i]
    if c == '/' and i + 1 < n and t[i + 1] == '/':
        j = t.find('\n', i)
        return n if j < 0 else j
    if c == '/' and i + 1 < n and t[i + 1] == '*':
        j = t.find('*/', i + 2)
        return n if j < 0 else j + 2
    if c == '"':
        verbatim = i > 0 and t[i - 1] == '@' or (i > 1 and t[i - 2:i] in ('$@', '@$'))
        j = i + 1
        while j < n:
            if verbatim:
                if t[j] == '"':
                    if j + 1 < n and t[j + 1] == '"':
                        j += 2
                        continue
                    return j + 1
            else:
                if t[j] == '\\':
                    j += 2
                    continue
                if t[j] == '"':
                    return j + 1
            j += 1
        return n
    if c == "'":
        j = i + 1
        while j < n:
            if t[j] == '\\':
                j += 2
                continue
            if t[j] == "'":
                return j + 1
            j += 1
        return n
    return None


def _match_brace(t, i):
    """t[i] == '{' -> index of the matching '}'."""
    depth = 0
    n = len(t)
    while i < n:
        j = _skip_lex(t, i)
        if j is not None:
            i = j
            continue
        if t[i] == '{':
            depth += 1
        elif t[i] == '}':
            depth -= 1
            if depth == 0:
                return i
        i += 1
    raise ValueError("unbalanced braces")


def _find_class(t, name):
    """Locate 'partial class|struct NAME' outside comments. Returns (decl_start_of_line, open_brace, close_brace) or None."""
    for m in re.finditer(r"^[ \t]*(?:[\w/*]+[ \t]+)*?partial[ \t]+(?:class|struct)[ \t]+" + re.escape(name) + r"\b[^{;]*\{", t, re.M):
        # make sure the match is not inside a comment line
        line = t[t.rfind('\n', 0, m.start()) + 1:m.start()]
        if line.strip().startswith(("//", "*", "///")):
            continue
        ob = m.end() - 1
        return m.start(), ob, _match_brace(t, ob)
    return None


def merge_partials(classes):
    global failed
    for cls, primary_fn in classes:
        files = []
        for dp, _, fns in os.walk(out_root):
            for fn in fns:
                if fn.endswith(".cs"):
                    p = os.path.join(dp, fn)
                    if _find_class(read(p), cls):
                        files.append(p)
        prim = [p for p in files if os.path.basename(p) == primary_fn]
        if len(files) < 2 or len(prim) != 1:
            print(f"NOT APPLIED partial merge {cls}: parts={[os.path.basename(p) for p in files]} primary={primary_fn}")
            failed += 1
            continue
        prim = prim[0]
        bodies, extra_usings = [], []
        for p in files:
            if p == prim:
                continue
            t = read(p)
            ds, ob, cb = _find_class(t, cls)
            bodies.append(t[ob + 1:cb].strip("\n"))
            extra_usings += re.findall(r"^using [^\n;=]+;[ \t]*$", t, re.M)
            # cut the class out, keep the rest of the file (other types)
            t2 = t[:ds] + t[cb + 1:]
            rest = re.sub(r"^using [^\n]*$|^namespace [\w.]+|[{};\s]|//[^\n]*|/\*.*?\*/", "", t2, flags=re.M | re.S)
            if rest.strip() == "":
                os.remove(p)
                print(f"  merged+deleted {os.path.basename(p)} into {cls}")
            else:
                write(p, t2)
                print(f"  merged {cls} part out of {os.path.basename(p)} (file keeps other types)")
        t = read(prim)
        ds, ob, cb = _find_class(t, cls)
        t = t[:cb] + "\n" + "\n\n".join(bodies) + "\n    " + t[cb:]
        have = set(re.findall(r"^using [^\n;=]+;[ \t]*$", t, re.M))
        add = []
        for u in extra_usings:
            u = u.strip()
            if u not in have and u not in add:
                add.append(u)
        if add:
            t = "\n".join(add) + "\n" + t
        write(prim, t)
        print(f"applied partial merge {cls} -> {os.path.basename(prim)} ({len(bodies)} parts)")


merge_partials([("Board", "Board.cs"), ("AtlasResourceBase", "AtlasResources.cs"), ("Localization", "Localization.cs"),
                ("ScreenPos", "ScreenPos.cs"), ("Graphics", "Graphics.cs"), ("SexyAppBase", "SexyAppBase.cs")])


# =====================================================================================================================
# r3 patches: the translator's blocking TODO sites and runtime gaps (see r3-notes.md). Run after the partial merge, so the
# merged file names (Board.cs, SexyAppBase.cs, ...) are the ones that exist.

def replace_body(fn, header_regex, new_body, label):
    """Replace the { ... } body of the method whose header matches header_regex with new_body."""
    global failed
    p = find(fn)
    t = read(p)
    ms = list(re.finditer(header_regex + r"\s*\{", t))
    if len(ms) != 1:
        print(f"NOT APPLIED ({len(ms)} matches) {fn}: {label}")
        failed += 1
        return
    ob = ms[0].end() - 1
    cb = _match_brace(t, ob)
    write(p, t[:ob + 1] + "\n" + new_body.rstrip("\n") + "\n        " + t[cb:])
    print(f"applied {fn}: {label}")


def regex_everywhere(pattern, repl, label, flags=0):
    n = 0
    for dp, _, fns in os.walk(out_root):
        for fn in fns:
            if fn.endswith(".cs"):
                p = os.path.join(dp, fn)
                t = read(p)
                t2, k = re.subn(pattern, repl, t, flags=flags)
                if k:
                    write(p, t2)
                    n += k
    print(f"applied (all files): {label} ({n}x)")


# --- exception filters: the translator has no 'catch ... when'; every one is a plain catch (Exception) here.
regex_everywhere(r"(catch \([\w.]+ \w+\)) when \([^\n]*\)\n", r"\1\n", "strip catch-when filters")

# --- null-conditional on a call / member
replace_once("BWGameSelector.cs", "theText?.Split('\\n')", "(theText != null ? theText.Split('\\n') : null)", "?.Split (1)") if read(find("BWGameSelector.cs")).count("theText?.Split('\\n')") == 1 else \
    regex_all("BWGameSelector.cs", r"theText\?\.Split\('\\n'\)", lambda m: "(theText != null ? theText.Split('\\n') : null)", "?.Split", expect=2)
regex_all("Graphics.cs", r"theSrcRect\?\.mWidth \?\? ", "(theSrcRect.HasValue ? theSrcRect.Value.mWidth : ", "theSrcRect?.mWidth (open)", expect=1)
replace_once("Graphics.cs", "(theSrcRect.HasValue ? theSrcRect.Value.mWidth : theImage.GetCelWidth();",
             "(theSrcRect.HasValue ? theSrcRect.Value.mWidth : theImage.GetCelWidth());", "theSrcRect?.mWidth (close)")
regex_all("Graphics.cs", r"theSrcRect\?\.mHeight \?\? ", "(theSrcRect.HasValue ? theSrcRect.Value.mHeight : ", "theSrcRect?.mHeight (open)", expect=1)
replace_once("Graphics.cs", "(theSrcRect.HasValue ? theSrcRect.Value.mHeight : theImage.GetCelHeight();",
             "(theSrcRect.HasValue ? theSrcRect.Value.mHeight : theImage.GetCelHeight());", "theSrcRect?.mHeight (close)")
replace_once("Main.cs", "NativeScreenSize?.Y ?? Constants.DefaultWindowHeight;",
             "(NativeScreenSize.HasValue ? NativeScreenSize.Value.Y : Constants.DefaultWindowHeight);", "NativeScreenSize?.Y")

# --- unchecked((int)0xFF000000) is a constant
replace_once("SexyAppBase.cs", "unchecked((int)0xFF000000)", "-16777216", "unchecked int constant")

# --- foreach over the 2D piece grid
regex_all("Board.cs", r"foreach \(Piece (\w+) in mGrid\)(\s*)\{",
          r"for (int aGridRow = 0; aGridRow < ROWS; aGridRow++)\2for (int aGridCol = 0; aGridCol < COLS; aGridCol++)\2{\2    Piece \1 = mGrid[aGridRow, aGridCol];",
          "foreach over mGrid -> nested for", expect=2)

# --- Board save/load used reflection over every field (FieldInfo/typeof/BinaryWriter): not translatable. For now a game in
#     progress is neither saved nor resumed; collections and personal bests still save (their own code).
replace_body("Board.cs", r"private static int GetFieldKind\(Type theType\)", "            return 0;", "GetFieldKind stub") if False else None

# --- Timeline<T>: nested generic types -> top-level generic types
def hoist_timeline():
    global failed
    p = find("Timeline.cs")
    t = read(p)
    pieces = []
    for hdr, new in (("public abstract class Channel", "TimelineChannel"), ("public class PointChannel : Channel", "TimelinePointChannel"),
                     ("public class IntChannel : Channel", "TimelineIntChannel"), ("public class FloatChannel : Channel", "TimelineFloatChannel"),
                     ("private struct Event", "TimelineEvent")):
        i = t.find(hdr)
        if i < 0:
            print(f"NOT APPLIED Timeline.cs: hoist {hdr}")
            failed += 1
            return
        ob = t.find("{", i)
        cb = _match_brace(t, ob)
        # take the leading doc comment (if any) with it
        ls = t.rfind("\n", 0, i) + 1
        block = t[ls:cb + 1]
        t = t[:ls] + t[cb + 1:].lstrip("\n")
        pieces.append((hdr, new, block))
    names = {"Channel": "TimelineChannel<T>", "PointChannel": "TimelinePointChannel<T>", "IntChannel": "TimelineIntChannel<T>",
             "FloatChannel": "TimelineFloatChannel<T>", "Event": "TimelineEvent<T>"}
    def fix(s):
        for k, v in names.items():
            s = re.sub(r"(?<![\w.])" + k + r"\b(?!<)", v, s)
        return s
    # rename inside the Timeline<T> class text (outside strings/comments is not needed: whole words only)
    t = fix(t)
    out = []
    for hdr, new, block in pieces:
        b = block
        b = b.replace("public abstract class Channel", "public abstract class TimelineChannel<T>")
        b = re.sub(r"public class (\w+)Channel : Channel", lambda m: f"public class Timeline{m.group(1)}Channel<T> : TimelineChannel<T>", b)
        b = b.replace("private struct Event", "public struct TimelineEvent<T>")
        out.append(b)
    # append the hoisted types after the Timeline<T> class, still inside the namespace: before the final closing brace
    last = t.rstrip().rfind("}")
    t = t[:last].rstrip("\n") + "\n\n" + "\n\n".join(out) + "\n}\n"
    write(p, t)
    print("applied Timeline.cs: nested Channel/Event types hoisted to top level")
    # users: Timeline<X>.IntChannel -> TimelineIntChannel<X>
    regex_everywhere(r"Timeline<(\w+)>\.(Int|Float|Point)Channel\b", r"Timeline\2Channel<\1>", "Timeline<X>.IntChannel -> TimelineIntChannel<X>")

hoist_timeline()

# --- tuples
replace_once("FancyTextWidget.cs", "public (int, int) AddText(string theText, int theLineSpacing)", "public void AddText(string theText, int theLineSpacing)", "AddText returns void (no caller used the tuple)")
replace_once("FancyTextWidget.cs", "return (aFirst, mChunks.Count + 1);", "return;", "AddText return")
replace_once("GradientText.cs", '''        private static readonly System.Collections.Generic.Dictionary<(Font, Color), Font> sOutlinedFonts =
            new System.Collections.Generic.Dictionary<(Font, Color), Font>();''',
'''        private static readonly System.Collections.Generic.List<Font> sOutlinedSrc = new System.Collections.Generic.List<Font>();

        private static readonly System.Collections.Generic.List<Color> sOutlinedColor = new System.Collections.Generic.List<Color>();

        private static readonly System.Collections.Generic.List<Font> sOutlinedFonts = new System.Collections.Generic.List<Font>();''', "outlined font cache: tuple key -> parallel lists")
replace_once("GradientText.cs", '''            if (!sOutlinedFonts.TryGetValue((theFont, theOutline), out Font aFont))
            {''', '''            Font aFont = null;
            for (int aCacheIdx = 0; aCacheIdx < sOutlinedSrc.Count; aCacheIdx++)
            {
                if (sOutlinedSrc[aCacheIdx] == theFont && sOutlinedColor[aCacheIdx] == theOutline)
                {
                    aFont = sOutlinedFonts[aCacheIdx];
                    break;
                }
            }
            if (aFont == null)
            {''', "outlined font lookup")
replace_once("GradientText.cs", "sOutlinedFonts[(theFont, theOutline)] = aFont;", "sOutlinedSrc.Add(theFont);\n                sOutlinedColor.Add(theOutline);\n                sOutlinedFonts.Add(aFont);", "outlined font store")

# --- More Games (r18): no download on the Vita, but the catalog the player put in <data folder>/net_content (more_games.xml and its banner PNGs) is shown.
# Parse reads it with MiniXml (System.Xml.Linq is not on the Vita) and, unlike the original, accepts an entry with an empty link="" (a banner that opens nothing).
replace_body("MoreGamesContent.cs", r"public static MoreGamesCatalog Parse\(byte\[\] theXml, string theDirectory = null\)",
             """            MoreGamesCatalog aCatalog = new MoreGamesCatalog();
            aCatalog.mDirectory = theDirectory;
            string aText = System.Text.Encoding.UTF8.GetString(theXml);
            int aTextStart = aText.IndexOf("<lexText>");
            if (aTextStart >= 0)
            {
                aTextStart += 9;
                int aTextEnd = aText.IndexOf("</lexText>", aTextStart);
                if (aTextEnd > aTextStart)
                {
                    string aBlurb = aText.Substring(aTextStart, aTextEnd - aTextStart).Trim();
                    aBlurb = aBlurb.Replace("&lt;", "<").Replace("&gt;", ">").Replace("&quot;", "\\"").Replace("&apos;", "'").Replace("&amp;", "&");
                    aCatalog.mText = aBlurb;
                }
            }
            MiniXElement aRoot = MiniXml.Parse(aText);
            if (aRoot == null)
            {
                return aCatalog;
            }
            List<MiniXElement> anEntries = aRoot.Elements("entry");
            for (int anIdx = 0; anIdx < anEntries.Count; anIdx++)
            {
                string anImage = anEntries[anIdx].Attr("image", "");
                string aLink = anEntries[anIdx].Attr("link", "");
                anImage = anImage.Replace('\\\\', '/');
                if (anImage.Length == 0 || anImage.IndexOf(':') >= 0 || anImage.IndexOf("..") >= 0 || anImage.IndexOf('/') >= 0)
                {
                    continue;
                }
                MoreGamesEntry aNewEntry = new MoreGamesEntry();
                aNewEntry.mImage = anImage;
                aNewEntry.mLink = aLink;
                aNewEntry.mGame = anEntries[anIdx].Attr("game", null);
                aCatalog.mEntries.Add(aNewEntry);
            }
            return aCatalog;""", "MoreGamesCatalog.Parse: MiniXml, empty links allowed")
replace_body("MoreGamesWidget.cs", r"private bool LoadCatalog\(MoreGamesCatalog theCatalog\)", """            List<Image> anImages = new List<Image>();
            List<string> aLinks = new List<string>();
            for (int anIdx = 0; anIdx < theCatalog.mEntries.Count; anIdx++)
            {
                MoreGamesEntry anEntry = theCatalog.mEntries[anIdx];
                if (anEntry.IsThisGame)
                {
                    continue;
                }
                Image anImage = null;
                if (theCatalog.mDirectory != null)
                {
                    string aPath = Path.Combine(theCatalog.mDirectory, anEntry.mImage);
                    if (File.Exists(aPath))
                    {
                        anImage = new Image(ImageFileLoader.LoadFile(GlobalStaticVars.g.GraphicsDevice, aPath));
                    }
                }
                else
                {
                    anImage = mApp.GetImage(CONTENT_DIR + anEntry.mImage, false);
                }
                if (anImage == null)
                {
                    Console.WriteLine("[more-games] banner missing: " + anEntry.mImage);
                    continue;
                }
                anImages.Add(anImage);
                aLinks.Add(anEntry.mLink);
            }
            if (anImages.Count == 0)
            {
                return false;
            }
            mList.ClearRows();
            for (int anIdx = 0; anIdx < anImages.Count; anIdx++)
            {
                mList.AddRow(anImages[anIdx], aLinks[anIdx]);
            }
            mLexText = theCatalog.mText;
            Console.WriteLine("[more-games] " + anImages.Count + " banners shown");
            return true;""", "LoadCatalog: the banners that exist")
# LoadEmUp: <data>/net_content first, then the packaged assets/net_content (no catch-when on the Vita)
replace_body("MoreGamesWidget.cs", r"private void LoadEmUp\(\)", """            mAttemptedDownload = null;
            string aDir = MoreGamesContent.Root;
            if (aDir != null && File.Exists(Path.Combine(aDir, "more_games.xml")))
            {
                if (LoadCatalog(MoreGamesCatalog.Parse(File.ReadAllBytes(Path.Combine(aDir, "more_games.xml")), aDir)))
                {
                    return;
                }
            }
            byte[] anXml = ContentFS.ReadAllBytes(CONTENT_DIR + "more_games.xml");
            if (anXml == null)
            {
                Console.WriteLine("[more-games] no more_games.xml in " + (aDir == null ? "the data folder" : aDir));
                return;
            }
            LoadCatalog(MoreGamesCatalog.Parse(anXml));""", "LoadEmUp: data folder first")
# a banner with no link opens nothing
replace_once("MoreGamesWidget.cs", "                mApp.OpenURL(mList.GetLinkForRow(theButtonId));", "                string aRowLink = mList.GetLinkForRow(theButtonId);\n                if (aRowLink != null && aRowLink.Length > 0)\n                {\n                    mApp.OpenURL(aRowLink);\n                }", "More Games: an empty link opens nothing")

# --- MenuNavigator: mApp.mScreens[x] as T
replace_once("MenuNavigator.cs", "mApp.mScreens[theScreen] as T", "(mApp.mScreens[theScreen] is T ? (T)(object)mApp.mScreens[theScreen] : null)", "Screen<T> as-cast") \
    if read(find("MenuNavigator.cs")).count("mApp.mScreens[theScreen] as T") == 1 else print("NOTE MenuNavigator as-T text differs; see TODO list")

# --- ContentFS / ImageFileLoader / ResourceManager / misc framework
replace_once("ContentFS.cs", 'Directory.EnumerateFiles(aRoot, "*", SearchOption.AllDirectories)', 'Directory.GetFiles(aRoot, "*", SearchOption.AllDirectories)', "EnumerateFiles -> GetFiles")
replace_once("TPoint.cs", "base.GetType() != obj.GetType()", "!(obj is TPoint)", "TPoint Equals type test") if read(find("TPoint.cs")).count("base.GetType() != obj.GetType()") == 1 else \
    regex_all("TPoint.cs", r"base\.GetType\(\) != obj\.GetType\(\)", "!(obj is TPoint)", "TPoint Equals type test", expect=2)
regex_all("SexyColor.cs", r"public int this\[int theIdx\]\s*\{\s*get\s*\{\n(.*?)\n\s*\}\s*\}\n", lambda m: "public int At(int theIdx)\n        {\n" + m.group(1) + "\n        }\n", "SexyColor indexer -> At()", expect=1, flags=re.S)
replace_body("Debug.cs", r"private static void LoggerConsole\(string s, DebugType msgtype\)", "            Console.WriteLine(s);", "LoggerConsole: plain WriteLine (no console colours)")
regex_all("Graphics.cs", r"foreach \(EffectPass (\w+) in ([\w.]+)\.Passes\)(\s*)\{",
          r"for (int aPassIdx = 0; aPassIdx < 1; aPassIdx++)\3{\3    EffectPass \1 = \2.Passes.Get(aPassIdx);", "foreach over Passes -> indexed (one pass)", expect=1)

# --- Main.cs
replace_once("Main.cs", "public static readonly System.Collections.Concurrent.ConcurrentQueue<double[]> AccelerometerSamples = new System.Collections.Concurrent.ConcurrentQueue<double[]>();",
             "public static readonly System.Collections.Generic.Queue<double[]> AccelerometerSamples = new System.Collections.Generic.Queue<double[]>();", "accelerometer queue: plain Queue (single threaded on the Vita)")
regex_all("Main.cs", r"while \(AccelerometerSamples\.TryDequeue\(out double\[\] aSample\)\)(\s*)\{", r"while (AccelerometerSamples.Count > 0)\1{\1    double[] aSample = AccelerometerSamples.Dequeue();", "accelerometer dequeue", expect=1)
replace_once("Main.cs", "if (mPendingLayout is not Point aSize || ++mPendingLayoutAge < LAYOUT_SETTLE_UPDATES)\n            {\n                return;\n            }",
             "if (!mPendingLayout.HasValue || ++mPendingLayoutAge < LAYOUT_SETTLE_UPDATES)\n            {\n                return;\n            }\n            Point aSize = mPendingLayout.Value;", "pattern 'is not Point' (1)")
replace_once("Main.cs", "if (mPendingLayout is not Point aSize)\n            {\n                return true;\n            }",
             "if (!mPendingLayout.HasValue)\n            {\n                return true;\n            }\n            Point aSize = mPendingLayout.Value;", "pattern 'is not Point' (2)")
regex_all("Main.cs", r"foreach \(TouchLocation touchLocation in TouchPanel\.GetState\(\)\)(\s*)\{",
          r"for (int aTouchIdx = 0; aTouchIdx < TouchPanel.Current.Count; aTouchIdx++)\1{\1    TouchLocation touchLocation = TouchPanel.Current[aTouchIdx];", "touch loop -> indexed", expect=1)

# --- ResourceManager: Linq-to-XML -> shims_cs/Sexy/MiniXml.cs
p_rm = find("ResourceManager.cs")
t_rm = read(p_rm)
print("ResourceManager XML uses:", len(re.findall(r"XElement|XDocument|\.Attribute\(|\.Elements\(", t_rm)))

# --- PopLoc string tables (SexyAppBase.Peggle.cs): no Regex in the runtime; hand-written scanners instead
fn_pl = "SexyAppBase.Peggle.cs"
regex_all(fn_pl, r"[ ]*private static readonly Regex \w+ = new Regex\([^\n]*\);\n\n?", "", "drop the three Regex fields", expect=3)
regex_all(fn_pl, r"using System\.Text\.RegularExpressions;\n", "", "drop Regex using", expect=1)
regex_all(fn_pl, r"foreach \(Match match in StringEntryRegex\.Matches\(text\)\)\s*\{\n[^\n]*\n\s*\}",
'''int aScan = 0;
            while (true)
            {
                int aTag = text.IndexOf("<String id=\\"", aScan);
                if (aTag < 0)
                {
                    break;
                }
                int aIdStart = aTag + 12;
                int aIdEnd = text.IndexOf('"', aIdStart);
                if (aIdEnd < 0)
                {
                    break;
                }
                bool aDigits = aIdEnd > aIdStart;
                for (int d = aIdStart; d < aIdEnd; d++)
                {
                    if (text[d] < '0' || text[d] > '9')
                    {
                        aDigits = false;
                    }
                }
                if (!aDigits || aIdEnd + 1 >= text.Length || text[aIdEnd + 1] != '>')
                {
                    aScan = aIdEnd;
                    continue;
                }
                int aBodyStart = aIdEnd + 2;
                int aBodyEnd = text.IndexOf("</String>", aBodyStart);
                if (aBodyEnd < 0)
                {
                    break;
                }
                table.Add(new KeyValuePair<int, string>(int.Parse(text.Substring(aIdStart, aIdEnd - aIdStart), CultureInfo.InvariantCulture), DecodeEntities(text.Substring(aBodyStart, aBodyEnd - aBodyStart))));
                aScan = aBodyEnd + 9;
            }''', "ReadStringTable without Regex", expect=1, flags=re.S)
replace_once(fn_pl, '''        private static string DecodeEntities(string theString)
        {
            return EntityRegex.Replace(theString, m =>
            {
                string name = m.Groups[1].Value;''', '''        private static bool IsEntityName(string theName)
        {
            if (theName.Length == 0)
            {
                return false;
            }
            if (theName[0] == '#')
            {
                bool aHex = theName.Length > 1 && theName[1] == 'x';
                int aStart = aHex ? 2 : 1;
                if (theName.Length <= aStart)
                {
                    return false;
                }
                for (int i = aStart; i < theName.Length; i++)
                {
                    char c = theName[i];
                    bool aOk = (c >= '0' && c <= '9') || (aHex && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')));
                    if (!aOk)
                    {
                        return false;
                    }
                }
                return true;
            }
            for (int i = 0; i < theName.Length; i++)
            {
                char c = theName[i];
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')))
                {
                    return false;
                }
            }
            return true;
        }

        private static string DecodeEntities(string theString)
        {
            if (theString.IndexOf('&') < 0)
            {
                return theString;
            }
            StringBuilder aResult = new StringBuilder();
            int i = 0;
            while (i < theString.Length)
            {
                char c = theString[i];
                if (c == '&')
                {
                    int aSemi = theString.IndexOf(';', i + 1);
                    if (aSemi > i + 1 && aSemi - i <= 12)
                    {
                        string aName = theString.Substring(i + 1, aSemi - i - 1);
                        if (IsEntityName(aName))
                        {
                            aResult.Append(DecodeEntity(aName, theString.Substring(i, aSemi - i + 1)));
                            i = aSemi + 1;
                            continue;
                        }
                    }
                }
                aResult.Append(c);
                i++;
            }
            return aResult.ToString();
        }

        private static string DecodeEntity(string name, string theFull)
        {
            {''', "DecodeEntities without Regex (1)")
replace_once(fn_pl, '''                return m.Value;
            });
        }''', '''                return theFull;
            }
        }''', "DecodeEntities without Regex (2)")
replace_body(fn_pl, r"public static bool SameFormatSpecs\(string theEnglish, string theTranslated\)", '''            List<string> a = FormatSpecs(theEnglish);
            List<string> b = FormatSpecs(theTranslated);
            if (a.Count != b.Count)
            {
                return false;
            }
            for (int i = 0; i < a.Count; i++)
            {
                if (a[i] != b[i])
                {
                    return false;
                }
            }
            return true;''', "SameFormatSpecs without Regex")
replace_once(fn_pl, "        public static bool SameFormatSpecs(", '''        /// <summary>The printf specifiers of a string: % flags width .precision letter (or %%).</summary>
        private static List<string> FormatSpecs(string theText)
        {
            List<string> aSpecs = new List<string>();
            int n = theText.Length;
            int i = 0;
            while (i < n)
            {
                if (theText[i] != '%')
                {
                    i++;
                    continue;
                }
                int j = i + 1;
                while (j < n && (theText[j] == '-' || theText[j] == '+' || theText[j] == ' ' || theText[j] == '#' || theText[j] == '0'))
                {
                    j++;
                }
                while (j < n && theText[j] >= '0' && theText[j] <= '9')
                {
                    j++;
                }
                if (j + 1 < n && theText[j] == '.' && theText[j + 1] >= '0' && theText[j + 1] <= '9')
                {
                    j++;
                    while (j < n && theText[j] >= '0' && theText[j] <= '9')
                    {
                        j++;
                    }
                }
                if (j < n && ((theText[j] >= 'a' && theText[j] <= 'z') || (theText[j] >= 'A' && theText[j] <= 'Z') || theText[j] == '%'))
                {
                    aSpecs.Add(theText.Substring(i, j - i + 1));
                    i = j + 1;
                }
                else
                {
                    i++;
                }
            }
            return aSpecs;
        }

        public static bool SameFormatSpecs(''', "FormatSpecs helper")


# --- ResourceManager: System.Xml.Linq -> MiniXml (shims_cs/Sexy/MiniXml.cs)
replace_once("ResourceManager.cs", '''            System.Xml.Linq.XDocument aDoc;
            try
            {
                aDoc = System.Xml.Linq.XDocument.Load(new MemoryStream(aData));
            }
            catch (System.Xml.XmlException e)
            {
                return Fail("Resource file " + theFilename + ": " + e.Message);
            }
            foreach (System.Xml.Linq.XElement aGroup in aDoc.Root.Elements("Resources"))''', '''            MiniXElement aRootElement = MiniXml.Parse(Encoding.UTF8.GetString(aData));
            if (aRootElement == null)
            {
                return Fail("Resource file " + theFilename + " is not readable XML");
            }
            foreach (MiniXElement aGroup in aRootElement.Elements("Resources"))''', "ResourceManager: load via MiniXml")
replace_once("ResourceManager.cs", "foreach (System.Xml.Linq.XElement anElement in aGroup.Elements())", "foreach (MiniXElement anElement in aGroup.mChildren)", "ResourceManager: child loop")
replace_once("ResourceManager.cs", "ParseResourceElement(System.Xml.Linq.XElement theElement, string theGroup)", "ParseResourceElement(MiniXElement theElement, string theGroup)", "ResourceManager: element type")
replace_once("ResourceManager.cs", "theElement.Name.LocalName", "theElement.mName", "ResourceManager: element name")
regex_all("ResourceManager.cs", r"\(string\)(\w+)\.Attribute\(\"(\w+)\"\) \?\? ([^;]+);", r'\1.Attr("\2", \3);', "string attributes with default")
regex_all("ResourceManager.cs", r"\(string\)(\w+)\.Attribute\(\"(\w+)\"\)", r'\1.Attr("\2", null)', "string attributes")
regex_all("ResourceManager.cs", r"\(int\?\)(\w+)\.Attribute\(\"(\w+)\"\) \?\? ([^;]+);", r'\1.AttrInt("\2", \3);', "int attributes", expect=3)
regex_all("ResourceManager.cs", r"\(double\?\)(\w+)\.Attribute\(\"(\w+)\"\) \?\? ([^;]+);", r'\1.AttrDouble("\2", \3);', "double attributes", expect=1)

# --- Board save/load: reflection (FieldInfo, typeof, BinaryWriter) cannot be translated. Stubbed in r3: a game in progress is
#     not saved or resumed yet (an explicit field list is the follow-up). Collections and bests still save.
def stub_save_load():
    global failed
    p = find("Board.cs")
    t = read(p)
    for marker, label in (("using (BinaryWriter", "SaveGame"), ("using (BinaryReader", "LoadGame")):
        i = t.find(marker)
        if i < 0:
            print(f"NOT APPLIED Board.cs: stub {label}")
            failed += 1
            return
        ts = t.rfind("            try\n", 0, i)
        ob = t.rfind("{", 0, ts)
        # the method's opening brace is the nearest '{' line that starts a method: walk back to a line "        {"
        ob = t.rfind("\n        {\n", 0, ts) + len("\n        ")
        cb = _match_brace(t, ob)
        t = t[:ts] + "            // Port (r3): the reflection-based game state save is not translatable yet; no game in progress is kept.\n            return false;\n        " + t[cb:]
    write(p, t)
    print("applied Board.cs: SaveGame/LoadGame stubbed (return false)")
stub_save_load()
remove_method("Board.cs", "private void WriteFields(BinaryWriter theWriter, object theObject, HashSet<string> theSkip)", "remove WriteFields")
remove_method("Board.cs", "private void ReadFields(BinaryReader theReader, object theObject)", "remove ReadFields")
remove_method("Board.cs", "private static int GetFieldKind(Type theType)", "remove GetFieldKind")
regex_all("Board.cs", r"[ ]*private const BindingFlags SAVE_FIELDS = [^;]*;\n", "", "remove SAVE_FIELDS", expect=1)

# =====================================================================================================================
# r4 patches (from the r3 translate + clang run). Each says why.

# --- 'new' is a C# keyword escaped as @new for a Graphics local; in C++ it is the 'new' operator (about 100 cascading errors).
regex_everywhere(r"@new\b", "aNewGraphics", "@new local -> aNewGraphics")

# --- Header cycle SexyAppBase.h <-> SexyAppBaseInterface.h: the interface needs only the UI_ORIENTATION enum, which lived in SexyAppBase.cs.
hoist_enum("SexyAppBase.cs", "UI_ORIENTATION", "UI_ORIENTATION", "UI_ORIENTATION into its own file (breaks the include cycle)")

# --- generic 'is T' / 'as T' on a type parameter cannot be translated: cast at the call sites instead (each screen slot holds its own type).
remove_method("MenuNavigator.cs", "private T Screen<T>(int theScreen) where T : class", "remove Screen<T>")
regex_all("MenuNavigator.cs", r"\bScreen<(\w+)>\(([^()]*)\)", r"((\1)mApp.mScreens[\2])", "Screen<T>(x) -> ((T)mApp.mScreens[x])")

# --- ??= and a null-conditional that feeds ??
regex_all("BookWormApp.cs", r"mNavigator \?\?= new MenuNavigator\(this\);", "if (mNavigator == null)\n            {\n                mNavigator = new MenuNavigator(this);\n            }", "??= on mNavigator", expect=1)
replace_once("ImageFileLoader.cs", r"""string dir = Path.GetDirectoryName(p)?.Replace('\\', '/') ?? "";""", r"""string dir = (Path.GetDirectoryName(p) ?? "").Replace('\\', '/');""", "GetDirectoryName()?.Replace")
replace_once("Constants.cs", "return aLayout == BackBufferSize ? null : aLayout;", "if (aLayout == BackBufferSize)\n            {\n                return null;\n            }\n            return aLayout;", "Point? ternary")

# --- registry save: type-pattern switch -> is-chain
replace_once("SexyAppBase.cs", '''                    switch (kv.Value)
                    {
                    case int i:
                        sb.Append(kv.Key).Append("\\ti\\t").Append(i.ToString(CultureInfo.InvariantCulture)).Append('\\n');
                        break;
                    case string s:
                        sb.Append(kv.Key).Append("\\ts\\t").Append(Convert.ToBase64String(Encoding.UTF8.GetBytes(s))).Append('\\n');
                        break;
                    case byte[] b:
                        sb.Append(kv.Key).Append("\\tb\\t").Append(Convert.ToBase64String(b)).Append('\\n');
                        break;
                    }''', '''                    if (kv.Value is int)
                    {
                        int i = (int)kv.Value;
                        sb.Append(kv.Key).Append("\\ti\\t").Append(i.ToString(CultureInfo.InvariantCulture)).Append('\\n');
                    }
                    else if (kv.Value is string)
                    {
                        string s = (string)kv.Value;
                        sb.Append(kv.Key).Append("\\ts\\t").Append(Convert.ToBase64String(Encoding.UTF8.GetBytes(s))).Append('\\n');
                    }
                    else if (kv.Value is byte[])
                    {
                        byte[] b = (byte[])kv.Value;
                        sb.Append(kv.Key).Append("\\tb\\t").Append(Convert.ToBase64String(b)).Append('\\n');
                    }''', "registry save: pattern switch -> is chain")

# --- OpenURL: no browser on the Vita
regex_all("SexyAppBase.cs", r"System\.Diagnostics\.ProcessStartInfo info;.*?using \(System\.Diagnostics\.Process\.Start\(info\)\)\s*\{\s*\}\s*return true;", "return false;", "OpenURL without Process", expect=1, flags=re.S)
replace_once("SexyAppBase.cs", "Debug.OutputDebug(e);", "Debug.Log(DebugType.Debug, e.Message);", "OutputDebug<Exception>")

# --- small library gaps
replace_once("Localization.cs", "return aWeights == null ? 0 : System.Linq.Enumerable.Sum(aWeights);",
             "int aTotal = 0;\n                if (aWeights != null)\n                {\n                    for (int i = 0; i < aWeights.Length; i++)\n                    {\n                        aTotal += aWeights[i];\n                    }\n                }\n                return aTotal;", "Enumerable.Sum -> loop")
replace_once("Definitionator.cs", "int aSplit = aLine.IndexOfAny(new[] { ' ', '\\t' });",
             "int aSpace = aLine.IndexOf(' ');\n                int aTab = aLine.IndexOf('\\t');\n                int aSplit = aSpace < 0 ? aTab : (aTab < 0 ? aSpace : System.Math.Min(aSpace, aTab));", "IndexOfAny -> two IndexOf")
replace_once("ContentFS.cs", "aNames.Sort(StringComparer.Ordinal);", "aNames.Sort((a, b) => string.CompareOrdinal(a, b));", "List.Sort(comparer) -> lambda")
regex_all("CFormat.cs", r"double v = Convert\.ToDouble\(arg \?\? 0\.0, CultureInfo\.InvariantCulture\);", "double v = arg == null ? 0.0 : Convert.ToDouble(arg, CultureInfo.InvariantCulture);", "arg ?? 0.0 (object coalesce)", expect=3)
replace_once("CurvedVal.cs", "(object)mDataP != (object)mCurDataPStr", "mDataP != mCurDataPStr", "string reference compare -> value compare")
replace_once("DebugScript.cs", "theWidget.GetType().Name", '"widget"', "no GetType().Name")
regex_all("XMLParser.cs", r"\n( +)bool flag6 = false;", r"\n\1bool flag6;\n\1flag6 = false;", "goto over initialization (C++): split the declaration", expect=1)
remove_method("Lex.cs", "public void SaveAnimState(System.IO.BinaryWriter theWriter)", "SaveAnimState (the game state save is stubbed)")
remove_method("Lex.cs", "public void LoadAnimState(System.IO.BinaryReader theReader)", "LoadAnimState")

# --- ReferenceEquals -> ==
replace_once("ShelfWidget.cs", "ReferenceEquals(sTranslatedLabelsArt, theArt)", "sTranslatedLabelsArt == theArt", "ReferenceEquals (Shelf)")
replace_once("MoreGamesWidget.cs", "ReferenceEquals(mAttemptedDownload, mApp.mMoreGames?.Current)", "mAttemptedDownload == (mApp.mMoreGames != null ? mApp.mMoreGames.Current : null)", "ReferenceEquals (MoreGames)")

# --- Color? tests
replace_once("GradientText.cs", "theOutline is Color anOutline ? GetOutlinedFont(theFont, anOutline) : theFont", "theOutline.HasValue ? GetOutlinedFont(theFont, theOutline.Value) : theFont", "Color? is Color (GradientText)")
replace_once("ImageFont.cs", "active.mSolidColor is Color aSolid\n                            ? new Color(aSolid.R, aSolid.G, aSolid.B, aSolid.A * theColor.A / 255)",
             "active.mSolidColor.HasValue\n                            ? new Color(active.mSolidColor.Value.R, active.mSolidColor.Value.G, active.mSolidColor.Value.B, active.mSolidColor.Value.A * theColor.A / 255)", "Color? is Color (ImageFont)")

# --- GradientText cache: struct key + hash -> parallel lists; no device-reset hooks on the Vita
replace_once("GradientText.cs", '''            if (!sCache.TryGetValue(aKey, out CacheEntry anEntry))
            {
                anEntry = Build(theFont, theLines, theTop, theBottom, theOutline, aLineHeight);
                sCache[aKey] = anEntry;
            }''', '''            CacheEntry anEntry = null;
            for (int aCacheIdx = 0; aCacheIdx < sCacheKeys.Count; aCacheIdx++)
            {
                if (sCacheKeys[aCacheIdx].Equals(aKey))
                {
                    anEntry = sCacheEntries[aCacheIdx];
                    break;
                }
            }
            if (anEntry == null)
            {
                anEntry = Build(theFont, theLines, theTop, theBottom, theOutline, aLineHeight);
                sCacheKeys.Add(aKey);
                sCacheEntries.Add(anEntry);
            }''', "title cache: lookup")
replace_once("GradientText.cs", '''        private static readonly System.Collections.Generic.Dictionary<CacheKey, CacheEntry> sCache =
            new System.Collections.Generic.Dictionary<CacheKey, CacheEntry>();''', '''        private static readonly System.Collections.Generic.List<CacheKey> sCacheKeys = new System.Collections.Generic.List<CacheKey>();

        private static readonly System.Collections.Generic.List<CacheEntry> sCacheEntries = new System.Collections.Generic.List<CacheEntry>();''', "title cache: storage")
replace_once("GradientText.cs", '''            foreach (CacheEntry anEntry in sCache.Values)
            {
                anEntry.mImage.Dispose();
            }
            sCache.Clear();''', '''            for (int aCacheIdx = 0; aCacheIdx < sCacheEntries.Count; aCacheIdx++)
            {
                sCacheEntries[aCacheIdx].mImage.Dispose();
            }
            sCacheKeys.Clear();
            sCacheEntries.Clear();''', "title cache: clear")
replace_once("GradientText.cs", "if (sCache.Count >= CACHE_LIMIT)", "if (sCacheEntries.Count >= CACHE_LIMIT)", "title cache: limit")
regex_all("GradientText.cs", r"if \(!sResetHooked\)\s*\{.*?sResetHooked = true;\s*\}", "", "no device reset hooks", expect=1, flags=re.S)
replace_once("GradientText.cs", "ReferenceEquals(mFont, theOther.mFont)", "mFont == theOther.mFont", "ReferenceEquals (CacheKey)")
regex_all("GradientText.cs", r"\n[ ]*public override int GetHashCode\(\)\s*\{[^}]*\}\n", "\n", "CacheKey.GetHashCode not needed", expect=1)

# --- base.SetupEaseFunc<T> on a generic base: the translator loses the base's template arguments; this-> finds the same method
regex_all("KeyInterpolatorGeneric.cs", r"base\.SetupEaseFunc<T>\(", "this.SetupEaseFunc<T>(", "base.SetupEaseFunc<T> -> this.", expect=1)

# --- Main.cs: the Vita has one fixed 960x544 screen (no window, resizing, SDL, text input events)
regex_everywhere(r"\s*\|\s*DisplayOrientation\.PortraitDown", "", "no PortraitDown")
regex_all("Main.cs", r"if \(NativeScreenSize is Point aScreen\)\s*\{", "if (NativeScreenSize.HasValue)\n            {\n                Point aScreen = NativeScreenSize.Value;", "NativeScreenSize is Point", expect=1)
regex_all("Main.cs", r"GraphicsState\.mGraphicsDeviceManager\.PreparingDeviceSettings \+= \(sender, e\) =>\s*e\.GraphicsDeviceInformation\.PresentationParameters\.RenderTargetUsage = RenderTargetUsage\.PreserveContents;", "", "no PreparingDeviceSettings", expect=1)
replace_once("Main.cs", "Window.AllowUserResizing = true;\n", "", "no AllowUserResizing")
replace_once("Main.cs", "base.Window.ClientSizeChanged += OnResize;\n", "", "no ClientSizeChanged")
replace_body("Main.cs", r"private void HookTextInput\(\)", "            // Vita: no text-input events (the on-screen keyboard is a platform prompt).", "HookTextInput empty")
remove_method("Main.cs", "private void OnTextInput(object sender, TextInputEventArgs e)", "remove OnTextInput")
replace_body("Main.cs", r"private Rectangle WindowBounds\(\)", "            return new Rectangle(0, 0, base.GraphicsDevice.PresentationParameters.BackBufferWidth, base.GraphicsDevice.PresentationParameters.BackBufferHeight);", "WindowBounds: the back buffer")
replace_once("Main.cs", "aBounds.Size != mCheckedBounds", "new Point(aBounds.Width, aBounds.Height) != mCheckedBounds", "Rectangle.Size (1)")
replace_once("Main.cs", "mCheckedBounds = WindowBounds().Size;", "mCheckedBounds = new Point(WindowBounds().Width, WindowBounds().Height);", "Rectangle.Size (2)")
regex_all("Main.cs", r"if \(!IsMobile && SdlWindow\.TrySetFullscreen\(Window\.Handle, !SdlWindow\.IsFullscreen\(Window\.Handle\)\)\)\s*\{\s*OnResize\(null, null\);\s*return;\s*\}", "", "no SDL fullscreen", expect=1)
replace_once("Main.cs", "base.GraphicsDevice.PresentationParameters.PresentationInterval = PresentInterval.Immediate;", "// Vita: the platform layer sets the presentation interval", "no PresentInterval")

# =====================================================================================================================
# r5 patches (from the r4 run: 9 clang errors, 2 TODOs left)

# --- plain 'x is string' / 'x is byte[]' is not translated, the declaration pattern is: use it
replace_once("SexyAppBase.cs", '''                    else if (kv.Value is string)
                    {
                        string s = (string)kv.Value;''', '''                    else if (kv.Value is string s)
                    {''', "registry save: is string s")
replace_once("SexyAppBase.cs", '''                    else if (kv.Value is byte[])
                    {
                        byte[] b = (byte[])kv.Value;''', '''                    else if (kv.Value is byte[] b)
                    {''', "registry save: is byte[] b")

# --- ScissorRectangle takes the XNA Rectangle; aRect is a TRect
replace_once("Graphics.cs", "GraphicsDevice.ScissorRectangle = aRect;", "GraphicsDevice.ScissorRectangle = new Rectangle(aRect.mX, aRect.mY, aRect.mWidth, aRect.mHeight);", "ScissorRectangle from TRect")

# --- atlas repack: Dictionary<Rectangle, Point> needs a hash the runtime has no way to make: two parallel lists
P = "Microsoft.Xna.Framework."
replace_once("ImageFileLoader.cs", "System.Collections.Generic.Dictionary<Microsoft.Xna.Framework.Rectangle, Microsoft.Xna.Framework.Point> aPlaced = new System.Collections.Generic.Dictionary<Microsoft.Xna.Framework.Rectangle, Microsoft.Xna.Framework.Point>();",
             "System.Collections.Generic.List<Microsoft.Xna.Framework.Rectangle> aPlacedRects = new System.Collections.Generic.List<Microsoft.Xna.Framework.Rectangle>();\n            System.Collections.Generic.List<Microsoft.Xna.Framework.Point> aPlacedPoints = new System.Collections.Generic.List<Microsoft.Xna.Framework.Point>();", "atlas repack: placed lists")
replace_once("ImageFileLoader.cs", '''                if (aPlaced.TryGetValue(r, out Microsoft.Xna.Framework.Point aDone))
                {
                    aPositions[i] = aDone;
                    continue;
                }''', '''                int aFound = -1;
                for (int k = 0; k < aPlacedRects.Count; k++)
                {
                    Microsoft.Xna.Framework.Rectangle q = aPlacedRects[k];
                    if (q.X == r.X && q.Y == r.Y && q.Width == r.Width && q.Height == r.Height)
                    {
                        aFound = k;
                        break;
                    }
                }
                if (aFound >= 0)
                {
                    aPositions[i] = aPlacedPoints[aFound];
                    continue;
                }''', "atlas repack: lookup")
replace_once("ImageFileLoader.cs", "aPlaced[r] = aPositions[i];", "aPlacedRects.Add(r);\n                aPlacedPoints.Add(aPositions[i]);", "atlas repack: store")
replace_once("ImageFileLoader.cs", '''            foreach (System.Collections.Generic.KeyValuePair<Microsoft.Xna.Framework.Rectangle, Microsoft.Xna.Framework.Point> entry in aPlaced)
            {
                Microsoft.Xna.Framework.Rectangle r = entry.Key;
                Microsoft.Xna.Framework.Point p = entry.Value;''', '''            for (int aPlacedIdx = 0; aPlacedIdx < aPlacedRects.Count; aPlacedIdx++)
            {
                Microsoft.Xna.Framework.Rectangle r = aPlacedRects[aPlacedIdx];
                Microsoft.Xna.Framework.Point p = aPlacedPoints[aPlacedIdx];''', "atlas repack: copy loop")

# =====================================================================================================================
# r8 patches
# --- Atlas repack: allocates a second full-size RGBA texture per sheet (too much for the Vita). AtlasResources.UnpackImages already falls back to the
#     table's own coordinates when this returns null (checked: it tests aRepacked != null before using aPositions).
replace_body("ImageFileLoader.cs", r"public static Texture2D RepackPadded\([^)]*\)", "            thePositions = null;\n            return null;", "RepackPadded: stub (no duplicate atlas textures)")

# --- r10: Vita page toggle. The Vita counts as "mobile" and its screen is wide, so the game turned itself to the landscape bookshelf (Bonus Book List) as soon as the board opened.
#     Auto-turning is off; Start (and Circle/Back on the landscape bookshelf) toggles between the board and the Bonus Book List, with a slide.
write(os.path.join(os.path.dirname(find("Main.cs")), "PageSlide.cs"), """using System;

namespace Sexy
{
    /// <summary>Port addition (Vita): the slide that brings the other page in when Start toggles the board and the Bonus Book List.</summary>
    public static class PageSlide
    {
        private static long mStart;

        private static int mDir;

        private const int DURATION = 320;

        public static void Begin(int theDir)
        {
            mStart = System.Environment.TickCount64;
            mDir = theDir;
        }

        public static bool Active()
        {
            return mDir != 0 && System.Environment.TickCount64 - mStart < DURATION;
        }

        /// <summary>Vertical offset to draw the screen at, in game units (a cubic ease-out from a full screen away to 0).</summary>
        public static int OffsetY(int theHeight)
        {
            if (mDir == 0)
            {
                return 0;
            }
            long anElapsed = System.Environment.TickCount64 - mStart;
            if (anElapsed >= DURATION)
            {
                mDir = 0;
                return 0;
            }
            float aT = (float)anElapsed / (float)DURATION;
            float aLeft = 1f - aT * aT * (3f - 2f * aT);
            return (int)((float)theHeight * aLeft * (float)mDir);
        }
    }
}
""")
replace_once("Main.cs", "if (!IsMobile || theApp == null || aBounds.Width <= 0 || aBounds.Height <= 0)", "if (true || theApp == null || aBounds.Width <= 0 || aBounds.Height <= 0)", "Main: no automatic turning to landscape")
replace_once("Main.cs", "(pad.Buttons.Start == ButtonState.Pressed && previousGamepadState.Buttons.Start == ButtonState.Released) ||", "", "Main: Start no longer works Back")
replace_once("Main.cs", "            if (MenuRequested)\n", "            if (pad.Buttons.Start == ButtonState.Pressed && previousGamepadState.Buttons.Start == ButtonState.Released)\n            {\n                app.TogglePageView();\n            }\n            if (MenuRequested)\n", "Main: Start toggles the page")
replace_once("SexyAppBase.cs", "        public void DeviceOrientationChanged(UI_ORIENTATION toOrientation)", "        /// <summary>Port addition (Vita): Start turns the interface between the board and the landscape pages.</summary>\n        public virtual void TogglePageView()\n        {\n        }\n\n        public void DeviceOrientationChanged(UI_ORIENTATION toOrientation)", "SexyAppBase: TogglePageView")
replace_once("WidgetManager.cs", "            new2.Reset();\n", "            new2.Reset();\n            new2.Translate(0, PageSlide.OffsetY(mApp.mHeight));\n", "WidgetManager: slide offset")
replace_once("BookWormApp.cs", "        /// <summary>The shake detector's low-pass filter (0x135c, factor 0.9 at 0x1368).</summary>", """        /// <summary>Port addition (Vita, Start): from the board the Bonus Book List (landscape bookshelf) slides up; from a landscape page the board slides back in.</summary>
        public override void TogglePageView()
        {
            if (!mLoadingDone || mInterfaceLock != 0 || PageSlide.Active() || mWidgetManager.mBaseModalWidget != null)
            {
                return;
            }
            if (OrientationIsLandscape(mInterfaceOrientation))
            {
                InterfaceOrientationChanged(UI_ORIENTATION.UI_ORIENTATION_PORTRAIT);
                PageSlide.Begin(-1);
            }
            else if (ShouldAutorotateToInterfaceOrientation(UI_ORIENTATION.UI_ORIENTATION_LANDSCAPE_LEFT))
            {
                InterfaceOrientationChanged(UI_ORIENTATION.UI_ORIENTATION_LANDSCAPE_LEFT);
                PageSlide.Begin(1);
            }
        }

        /// <summary>The shake detector's low-pass filter (0x135c, factor 0.9 at 0x1368).</summary>""", "BookWormApp: TogglePageView")
replace_once("MenuNavigator.cs", "            WordBookWidget aPage = null;\n", "            if (mApp.mInterfaceState == 13)\n            {\n                mApp.TogglePageView();\n                return true;\n            }\n            WordBookWidget aPage = null;\n", "MenuNavigator: Back on the landscape bookshelf returns to the board")

# --- r11: per-frame temporaries. The runtime has no GC, so every `new List<T>()` in a frame is never freed (alloc_sites: DrawTileGlows 3 lists/frame, MenuNavigator.Update 1/update).
replace_once("Board.cs", "        private void DrawTileGlows(Graphics g)\n", "        private List<Piece> mGlowBonus = new List<Piece>();\n\n        private List<Piece> mGlowGems = new List<Piece>();\n\n        private List<Piece> mGlowFire = new List<Piece>();\n\n        private void DrawTileGlows(Graphics g)\n", "Board: glow lists are fields")
replace_once("Board.cs", "List<Piece> aBonus = new List<Piece>();", "mGlowBonus.Clear();\n            List<Piece> aBonus = mGlowBonus;", "DrawTileGlows: reuse bonus list")
replace_once("Board.cs", "List<Piece> aGems = new List<Piece>();", "mGlowGems.Clear();\n            List<Piece> aGems = mGlowGems;", "DrawTileGlows: reuse gem list")
replace_once("Board.cs", "List<Piece> aFire = new List<Piece>();", "mGlowFire.Clear();\n            List<Piece> aFire = mGlowFire;", "DrawTileGlows: reuse fire list")
replace_once("MenuNavigator.cs", "        /// <summary>Each update while the board's selector doesn't take the input.</summary>", "        private List<int> mCommandScratch = new List<int>();\n\n        /// <summary>Each update while the board's selector doesn't take the input.</summary>", "MenuNavigator: scratch command list")
replace_once("MenuNavigator.cs", "List<int> aCommands = new List<int>();", "mCommandScratch.Clear();\n            List<int> aCommands = mCommandScratch;", "MenuNavigator.Update: reuse the list")

# --- r11: Vita buttons on the board: Triangle clears the word, Square and R submit it, L (and a shake) scrambles.
replace_once("Board.cs", """            if (PadPressed(thePad.Buttons.X, thePrevPad.Buttons.X))
            {
                SelectorDropWord();
            }
            if (PadPressed(thePad.Buttons.Y, thePrevPad.Buttons.Y))
            {
                ShowSelector();
                RequestScramble();
            }""", """            if (PadPressed(thePad.Buttons.X, thePrevPad.Buttons.X) || PadPressed(thePad.Buttons.RightShoulder, thePrevPad.Buttons.RightShoulder))
            {
                SelectorSubmit();
            }
            if (PadPressed(thePad.Buttons.Y, thePrevPad.Buttons.Y))
            {
                SelectorDropWord();
            }
            if (PadPressed(thePad.Buttons.LeftShoulder, thePrevPad.Buttons.LeftShoulder))
            {
                ShowSelector();
                RequestScramble();
            }""", "Board.GamePadUpdate: Triangle clears, Square/R submit, L scrambles")
replace_once("Board.cs", "        /// <summary>X: drops the whole word.</summary>", """        /// <summary>Square/R (Vita): submits the word as tapping its last tile does; a word that is not valid just buzzes (SubmitWord).</summary>
        private void SelectorSubmit()
        {
            ShowSelector();
            if (mState != STATE_PLAYING || mSelection.Count == 0)
            {
                return;
            }
            Piece aLast = mSelection[mSelection.Count - 1];
            if (aLast.mRemoving)
            {
                return;
            }
            mTouchMode = 3;
            SubmitWord((int)(aLast.mX + mTileWidth / 2), (int)(aLast.mY + mTileHeight / 2));
        }

        /// <summary>Triangle (Vita): drops the whole word.</summary>""", "Board: SelectorSubmit")

# --- r11: motion sensor -> the game's shake detector (BookWormApp.AccelerometerDidAccelerate): samples are queued by the Vita layer (vita_input.cpp)
replace_once("Main.cs", "            while (AccelerometerSamples.Count > 0)\n", """            if (GamePad.MotionFresh)
            {
                GamePad.MotionFresh = false;
                AccelerometerSamples.Enqueue(new double[] { System.Environment.TickCount64 / 1000.0, GamePad.MotionX, GamePad.MotionY, GamePad.MotionZ });
            }
            while (AccelerometerSamples.Count > 0)
""", "Main: Vita motion samples feed the shake detector")

# --- r11: Board SaveGame / LoadGame without reflection. The field lists below were generated from the merged Board/Piece/WordScore/StatKeeper source
#     (instance, non-readonly int/double/bool/char/string/int[]/Piece fields, as the original reflection saved them); SAVE_SIG is a crc of those
#     names, so a save from a build with other fields is ignored instead of misread.
replace_body("Board.cs", r"public bool SaveGame\(int theMode\)", '            mEffects?.Clear();\n            mEmbers?.Clear();\n            mOverlay?.mEffects?.Clear();\n            mApp.mLex?.ResetAnim();\n            mDisplayScore = mGameStats.mScore;\n            int aNow = Environment.TickCount;\n            if (mPauseFlags == 0)\n            {\n                mPlaySeconds += (aNow - mClockStart) / 1000;\n                mClockStart = aNow;\n            }\n            mApp.mCollectionator.Save();\n            mApp.mPersonalBests.Save();\n            if (theMode != BookWormApp.GAME_CLASSIC && theMode != BookWormApp.GAME_ARCADE)\n            {\n                return false;\n            }\n            try\n            {\n                SaveWriter w = new SaveWriter();\n                w.WriteInt(SAVE_VERSION);\n                w.WriteInt(SAVE_SIG);\n                for (int i = 0; i < mRand.mt.Length; i++)\n                {\n                    w.WriteInt((int)mRand.mt[i]);\n                }\n                w.WriteInt(mRand.mti);\n                for (int aRow = 0; aRow < ROWS; aRow++)\n                {\n                    for (int aCol = 0; aCol < COLS; aCol++)\n                    {\n                        Piece aPiece = mGrid[aRow, aCol];\n                        w.WriteBool(aPiece != null);\n                        if (aPiece != null)\n                        {\n                            w.WriteDouble(aPiece.mX - GetColX(aCol));\n                            w.WriteDouble(aPiece.mY - GetRowY(aCol, aRow));\n                            SavePieceFields(w, aPiece);\n                        }\n                    }\n                }\n                w.WriteInt(mSelection.Count);\n                foreach (Piece aSelected in mSelection)\n                {\n                    w.WriteInt(GetPieceIndex(aSelected));\n                }\n                SaveBoardFields(w);\n                SaveWordScoreFields(w, mWordScore);\n                SaveStatFields(w, mGameStats);\n                SaveStatFields(w, mLevelStats);\n                w.WriteInt(SAVE_SIG);\n                w.Save(mApp.GetSavedGamePath(theMode, mLanguage));\n            }\n            catch (Exception)\n            {\n                return false;\n            }\n            mUpdated = false;\n            return true;', "Board.SaveGame: explicit fields")
replace_body("Board.cs", r"public bool LoadGame\(int theMode\)", '            mUpdated = false;\n            if (theMode != BookWormApp.GAME_CLASSIC && theMode != BookWormApp.GAME_ARCADE)\n            {\n                return false;\n            }\n            SaveReader r = null;\n            try\n            {\n                r = SaveReader.Open(mApp.GetSavedGamePath(theMode, mLanguage));\n            }\n            catch (Exception)\n            {\n                return false;\n            }\n            if (r == null || r.ReadInt() != SAVE_VERSION || r.ReadInt() != SAVE_SIG)\n            {\n                return false;\n            }\n            for (int i = 0; i < mRand.mt.Length; i++)\n            {\n                mRand.mt[i] = (uint)r.ReadInt();\n            }\n            mRand.mti = r.ReadInt();\n            mLanguageBonusWords = "";\n            mLanguageNextBonusWords = "";\n            mBonusWordLanguage = 0;\n            for (int aRow = 0; aRow < ROWS; aRow++)\n            {\n                for (int aCol = 0; aCol < COLS; aCol++)\n                {\n                    Piece aPiece = null;\n                    if (r.ReadBool())\n                    {\n                        double aX = r.ReadDouble();\n                        double aY = r.ReadDouble();\n                        aPiece = new Piece();\n                        LoadPieceFields(r, aPiece);\n                        aPiece.mX = aX + GetColX(aCol);\n                        aPiece.mY = aY + GetRowY(aCol, aRow);\n                    }\n                    mGrid[aRow, aCol] = aPiece;\n                }\n            }\n            mSelection.Clear();\n            for (int aCount = r.ReadInt(); aCount > 0 && !r.mBad; aCount--)\n            {\n                Piece aSelected = GetPieceAt(r.ReadInt());\n                if (aSelected != null)\n                {\n                    mSelection.Add(aSelected);\n                }\n            }\n            LoadBoardFields(r);\n            LoadWordScoreFields(r, mWordScore);\n            LoadStatFields(r, mGameStats);\n            LoadStatFields(r, mLevelStats);\n            if (r.mBad || r.ReadInt() != SAVE_SIG)\n            {\n                return false;\n            }\n            mClockStart = Environment.TickCount;\n            mTouchMode = mSelection.Count > 0 ? 1 : 0;\n            return true;', "Board.LoadGame: explicit fields")
replace_once("Board.cs", "        /// <summary>FUN_00004c00: there is something to save", '\n        private void SavePieceFields(SaveWriter w, Piece p)\n        {\n            w.WriteDouble(p.mX);\n            w.WriteDouble(p.mY);\n            w.WriteDouble(p.mField14);\n            w.WriteDouble(p.mVelY);\n            w.WriteInt(p.mField24);\n            w.WriteInt(p.mField28);\n            w.WriteInt(p.mCol);\n            w.WriteInt(p.mRow);\n            w.WriteBool(p.mField34);\n            w.WriteInt(p.mField38);\n            w.WriteBool(p.mField3c);\n            w.WriteBool(p.mField3d);\n            w.WriteDouble(p.mField40);\n            w.WriteDouble(p.mField48);\n            w.WriteInt(p.mField50);\n            w.WriteInt(p.mField54);\n            w.WriteBool(p.mField58);\n            w.WriteBool(p.mField59);\n            w.WriteInt(p.mField5c);\n            w.WriteInt(p.mField60);\n            w.WriteInt(p.mField64);\n            w.WriteBool(p.mField68);\n            w.WriteDouble(p.mField6c);\n            w.WriteDouble(p.mField74);\n            w.WriteInt(p.mField7c);\n            w.WriteInt(p.mField80);\n            w.WriteInt(p.mField84);\n            w.WriteInt(p.mField88);\n            w.WriteBool(p.mField8c);\n            w.WriteInt(p.mField90);\n            w.WriteInt(p.mField94);\n            w.WriteInt((int)p.mLetter);\n            w.WriteInt((int)p.mNextLetter);\n            w.WriteBool(p.mSelected);\n            w.WriteDouble(p.mField9c);\n            w.WriteBool(p.mRemoving);\n            w.WriteInt(p.mSinkOffset);\n            w.WriteInt(p.mSinkDelay);\n            w.WriteBool(p.mArcadeBurn);\n            w.WriteInt(p.mFieldB4);\n            w.WriteBool(p.mAnimating);\n            w.WriteInt(p.mAnimCel);\n            w.WriteBool(p.mShaking);\n            w.WriteDouble(p.mShakeAmount);\n            w.WriteBool(p.mFlipping);\n            w.WriteDouble(p.mFlipTime);\n            w.WriteInt(p.mType);\n            w.WriteInt(p.mBurnStage);\n        }\n\n        private void LoadPieceFields(SaveReader r, Piece p)\n        {\n            p.mX = r.ReadDouble();\n            p.mY = r.ReadDouble();\n            p.mField14 = r.ReadDouble();\n            p.mVelY = r.ReadDouble();\n            p.mField24 = r.ReadInt();\n            p.mField28 = r.ReadInt();\n            p.mCol = r.ReadInt();\n            p.mRow = r.ReadInt();\n            p.mField34 = r.ReadBool();\n            p.mField38 = r.ReadInt();\n            p.mField3c = r.ReadBool();\n            p.mField3d = r.ReadBool();\n            p.mField40 = r.ReadDouble();\n            p.mField48 = r.ReadDouble();\n            p.mField50 = r.ReadInt();\n            p.mField54 = r.ReadInt();\n            p.mField58 = r.ReadBool();\n            p.mField59 = r.ReadBool();\n            p.mField5c = r.ReadInt();\n            p.mField60 = r.ReadInt();\n            p.mField64 = r.ReadInt();\n            p.mField68 = r.ReadBool();\n            p.mField6c = r.ReadDouble();\n            p.mField74 = r.ReadDouble();\n            p.mField7c = r.ReadInt();\n            p.mField80 = r.ReadInt();\n            p.mField84 = r.ReadInt();\n            p.mField88 = r.ReadInt();\n            p.mField8c = r.ReadBool();\n            p.mField90 = r.ReadInt();\n            p.mField94 = r.ReadInt();\n            p.mLetter = (char)r.ReadInt();\n            p.mNextLetter = (char)r.ReadInt();\n            p.mSelected = r.ReadBool();\n            p.mField9c = r.ReadDouble();\n            p.mRemoving = r.ReadBool();\n            p.mSinkOffset = r.ReadInt();\n            p.mSinkDelay = r.ReadInt();\n            p.mArcadeBurn = r.ReadBool();\n            p.mFieldB4 = r.ReadInt();\n            p.mAnimating = r.ReadBool();\n            p.mAnimCel = r.ReadInt();\n            p.mShaking = r.ReadBool();\n            p.mShakeAmount = r.ReadDouble();\n            p.mFlipping = r.ReadBool();\n            p.mFlipTime = r.ReadDouble();\n            p.mType = r.ReadInt();\n            p.mBurnStage = r.ReadInt();\n        }\n\n        private void SaveBoardFields(SaveWriter w)\n        {\n            w.WriteInt(this.mState);\n            w.WriteDouble(this.mFireTimer);\n            w.WriteBool(this.mSkipFire);\n            w.WriteBool(this.mGreyed);\n            w.WriteBool(this.mFireSoundPlayed);\n            w.WriteDouble(this.mLevelProgress);\n            w.WriteInt(this.mDisplayScore);\n            w.WriteDouble(this.mScoreHeat);\n            w.WriteInt(this.mFireTileCount);\n            w.WriteInt(this.mArcadeTimer);\n            w.WriteInt(this.mArcadeCountdown);\n            w.WriteInt(this.mWarnings);\n            w.WriteInt(this.mWarningTimer);\n            w.WriteDouble(this.mLevelTarget);\n            w.WriteDouble(this.mScoreStep);\n            w.WriteInt(this.mToneIndex);\n            w.WriteInt(this.mToneCount);\n            w.WriteInt(this.mToneTimer);\n            w.WriteBool(this.mLevelUpPending);\n            w.WriteBool(this.mLevelTimeDone);\n            w.WriteInt(this.mPlaySeconds);\n            w.WriteInt(this.mLevelSeconds);\n            w.WriteInt(this.mTotalSeconds);\n            w.WriteInt(GetPieceIndex(this.mFatalPiece));\n            w.WriteInt(this.mCatchTimer);\n            w.WriteInt(this.mGameOverTimer);\n            w.WriteBool(this.mCollectionShown);\n            w.WriteInt(this.mBurpTimer);\n            w.WriteBool(this.mBurpCloud);\n            w.WriteDouble(this.mBurpAlpha);\n            w.WriteDouble(this.mFlash);\n            w.WriteInt(this.mHintTimer);\n            w.WriteInt(this.mHintKind);\n            w.WriteInt(this.mLevel);\n            w.WriteBool(this.mDangerArmed);\n            w.WriteBool(this.mStartCry);\n            w.WriteInt(this.mBurnSoundTimer);\n            w.WriteInt(GetPieceIndex(this.mBurningPiece));\n            w.WriteDouble(this.mBurnSpread);\n            w.WriteInt(this.mBurnScroll);\n            w.WriteBool(this.mSelectorVisible);\n            w.WriteInt(this.mSelectorCol);\n            w.WriteInt(this.mSelectorHalf);\n            w.WriteBool(this.mSelectorOnLex);\n            w.WriteInt(this.mPadDir);\n            w.WriteBool(this.mTouchDragged);\n            w.WriteString(this.mBonusWord);\n            w.WriteString(this.mNextBonusWord);\n            w.WriteString(this.mLanguageBonusWords);\n            w.WriteString(this.mLanguageNextBonusWords);\n            w.WriteInt(this.mBonusWordLanguage);\n            w.WriteInt(this.mBonusWordsPicked);\n            w.WriteBool(this.mBurnedWord);\n            w.WriteInt(this.mHintIdleCount);\n            w.WriteInt(this.mPointsShown);\n            w.WriteInt(this.mBestPointsLevel);\n            w.WriteInt(this.mBestPointsGame);\n            w.WriteInt(this.mRewardStreak);\n            w.WriteBool(this.mPraisePending);\n            w.WriteInt(this.mPraiseKind);\n            w.WriteDouble(this.mFlipTime);\n        }\n\n        private void LoadBoardFields(SaveReader r)\n        {\n            this.mState = r.ReadInt();\n            this.mFireTimer = r.ReadDouble();\n            this.mSkipFire = r.ReadBool();\n            this.mGreyed = r.ReadBool();\n            this.mFireSoundPlayed = r.ReadBool();\n            this.mLevelProgress = r.ReadDouble();\n            this.mDisplayScore = r.ReadInt();\n            this.mScoreHeat = r.ReadDouble();\n            this.mFireTileCount = r.ReadInt();\n            this.mArcadeTimer = r.ReadInt();\n            this.mArcadeCountdown = r.ReadInt();\n            this.mWarnings = r.ReadInt();\n            this.mWarningTimer = r.ReadInt();\n            this.mLevelTarget = r.ReadDouble();\n            this.mScoreStep = r.ReadDouble();\n            this.mToneIndex = r.ReadInt();\n            this.mToneCount = r.ReadInt();\n            this.mToneTimer = r.ReadInt();\n            this.mLevelUpPending = r.ReadBool();\n            this.mLevelTimeDone = r.ReadBool();\n            this.mPlaySeconds = r.ReadInt();\n            this.mLevelSeconds = r.ReadInt();\n            this.mTotalSeconds = r.ReadInt();\n            this.mFatalPiece = GetPieceAt(r.ReadInt());\n            this.mCatchTimer = r.ReadInt();\n            this.mGameOverTimer = r.ReadInt();\n            this.mCollectionShown = r.ReadBool();\n            this.mBurpTimer = r.ReadInt();\n            this.mBurpCloud = r.ReadBool();\n            this.mBurpAlpha = r.ReadDouble();\n            this.mFlash = r.ReadDouble();\n            this.mHintTimer = r.ReadInt();\n            this.mHintKind = r.ReadInt();\n            this.mLevel = r.ReadInt();\n            this.mDangerArmed = r.ReadBool();\n            this.mStartCry = r.ReadBool();\n            this.mBurnSoundTimer = r.ReadInt();\n            this.mBurningPiece = GetPieceAt(r.ReadInt());\n            this.mBurnSpread = r.ReadDouble();\n            this.mBurnScroll = r.ReadInt();\n            this.mSelectorVisible = r.ReadBool();\n            this.mSelectorCol = r.ReadInt();\n            this.mSelectorHalf = r.ReadInt();\n            this.mSelectorOnLex = r.ReadBool();\n            this.mPadDir = r.ReadInt();\n            this.mTouchDragged = r.ReadBool();\n            this.mBonusWord = r.ReadString();\n            this.mNextBonusWord = r.ReadString();\n            this.mLanguageBonusWords = r.ReadString();\n            this.mLanguageNextBonusWords = r.ReadString();\n            this.mBonusWordLanguage = r.ReadInt();\n            this.mBonusWordsPicked = r.ReadInt();\n            this.mBurnedWord = r.ReadBool();\n            this.mHintIdleCount = r.ReadInt();\n            this.mPointsShown = r.ReadInt();\n            this.mBestPointsLevel = r.ReadInt();\n            this.mBestPointsGame = r.ReadInt();\n            this.mRewardStreak = r.ReadInt();\n            this.mPraisePending = r.ReadBool();\n            this.mPraiseKind = r.ReadInt();\n            this.mFlipTime = r.ReadDouble();\n        }\n\n        private void SaveWordScoreFields(SaveWriter w, WordScore x)\n        {\n            w.WriteString(x.mWord);\n            w.WriteString(x.mMatch);\n            w.WriteBool(x.mValid);\n            w.WriteInts(x.mTypeCounts);\n            w.WriteInt(x.mTileCount);\n            w.WriteInt(x.mScore);\n            w.WriteInt(x.mScoringMode);\n        }\n\n        private void LoadWordScoreFields(SaveReader r, WordScore x)\n        {\n            x.mWord = r.ReadString();\n            x.mMatch = r.ReadString();\n            x.mValid = r.ReadBool();\n            x.mTypeCounts = r.ReadIntsInto(x.mTypeCounts);\n            x.mTileCount = r.ReadInt();\n            x.mScore = r.ReadInt();\n            x.mScoringMode = r.ReadInt();\n        }\n\n        private void SaveStatFields(SaveWriter w, StatKeeper x)\n        {\n            w.WriteInt(x.mScore);\n            w.WriteInt(x.mWords);\n            w.WriteInt(x.mLetters);\n            w.WriteInt(x.mTiles);\n            w.WriteInt(x.mFireTiles);\n            w.WriteInt(x.mBonusTiles);\n            w.WriteInt(x.mGoldTiles);\n            w.WriteInt(x.mSapphireTiles);\n            w.WriteInt(x.mDiamondTiles);\n            w.WriteInt(x.mField2c);\n            w.WriteInt(x.mScrambles);\n            w.WriteInt(x.mBonusWords);\n            w.WriteString(x.mBestWord);\n            w.WriteInt(x.mBestWordScore);\n            w.WriteString(x.mLongestWord);\n            w.WriteInt(x.mLongestWordScore);\n        }\n\n        private void LoadStatFields(SaveReader r, StatKeeper x)\n        {\n            x.mScore = r.ReadInt();\n            x.mWords = r.ReadInt();\n            x.mLetters = r.ReadInt();\n            x.mTiles = r.ReadInt();\n            x.mFireTiles = r.ReadInt();\n            x.mBonusTiles = r.ReadInt();\n            x.mGoldTiles = r.ReadInt();\n            x.mSapphireTiles = r.ReadInt();\n            x.mDiamondTiles = r.ReadInt();\n            x.mField2c = r.ReadInt();\n            x.mScrambles = r.ReadInt();\n            x.mBonusWords = r.ReadInt();\n            x.mBestWord = r.ReadString();\n            x.mBestWordScore = r.ReadInt();\n            x.mLongestWord = r.ReadString();\n            x.mLongestWordScore = r.ReadInt();\n        }\n' + "\n        /// <summary>FUN_00004c00: there is something to save", "Board: save field lists")
replace_once("Board.cs", "private const int SAVE_VERSION = 1;", "private const int SAVE_VERSION = 2;\n\n        private const int SAVE_SIG = 1910722665;", "Board: save version and signature")

# --- r12: crash at start-up once a histogram save exists: Collectionator.Load called Split((char[])null, ...) and the runtime dereferenced the null separator array.
#     Fixed in runtime/cs_runtime.h (null or empty separators split at white space, as in .NET); the source also names the separators now.
replace_once("Collectionator.cs", "aLines[i].Split((char[])null, StringSplitOptions.RemoveEmptyEntries)", "aLines[i].Split(new char[] { ' ', '\\t', '\\r', '\\n' }, StringSplitOptions.RemoveEmptyEntries)", "Collectionator.Load: explicit white-space separators")

# --- r12: more per-frame lists (r10 alloc_sites: the sorted ButtonWidget lists, built each frame by GetFocusRect / the menu commands while a dialog or the main menu is up).
replace_once("MenuNavigator.cs", "        private static List<ButtonWidget> GetDialogButtons(Dialogoid theDialog)\n        {\n            List<ButtonWidget> aButtons = new List<ButtonWidget>();", "        private static List<ButtonWidget> sDialogButtons = new List<ButtonWidget>();\n\n        private List<ButtonWidget> mMainMenuButtons = new List<ButtonWidget>();\n\n        private static List<ButtonWidget> GetDialogButtons(Dialogoid theDialog)\n        {\n            sDialogButtons.Clear();\n            List<ButtonWidget> aButtons = sDialogButtons;", "MenuNavigator: dialog buttons list is reused")
replace_once("MenuNavigator.cs", "        private List<ButtonWidget> GetMainMenuButtons()\n        {\n            List<ButtonWidget> aButtons = new List<ButtonWidget>();", "        private List<ButtonWidget> GetMainMenuButtons()\n        {\n            mMainMenuButtons.Clear();\n            List<ButtonWidget> aButtons = mMainMenuButtons;", "MenuNavigator: main menu buttons list is reused")

# --- r13: the shake samples were allocated per sample (a double[] per poll in Main, two float[] per sample in AccelerometerDidAccelerate): about 5 KB/s of the leak in the r12 log.
replace_once("Main.cs", "AccelerometerSamples.Enqueue(new double[] { System.Environment.TickCount64 / 1000.0, GamePad.MotionX, GamePad.MotionY, GamePad.MotionZ });", "app.AccelerometerDidAccelerate(System.Environment.TickCount64 / 1000.0, GamePad.MotionX, GamePad.MotionY, GamePad.MotionZ);", "Main: motion sample goes straight to the shake detector")
replace_once("BookWormApp.cs", "        private float[] mAccelLow = new float[3];", "        private float[] mAccelLow = new float[3];\n\n        private float[] mAccelNow = new float[3];\n\n        private float[] mJoltSpare = new float[3];", "BookWormApp: reusable shake arrays")
replace_once("BookWormApp.cs", "float[] anAccel = { (float)ax, (float)ay, (float)az };", "float[] anAccel = mAccelNow;\n            anAccel[0] = (float)ax;\n            anAccel[1] = (float)ay;\n            anAccel[2] = (float)az;", "AccelerometerDidAccelerate: no new sample array")
replace_once("BookWormApp.cs", "float[] aJolt = new float[3];", "float[] aJolt = mJoltSpare;", "AccelerometerDidAccelerate: no new jolt array")
replace_once("BookWormApp.cs", "            mShakeDir = aJolt;", "            mJoltSpare = mShakeDir;\n            mShakeDir = aJolt;", "AccelerometerDidAccelerate: the old direction array becomes the spare")
# --- r13: the save buffer is reused (each save leaked its list and array)
replace_once("Board.cs", "private const int SAVE_VERSION = 2;", "private const int SAVE_VERSION = 2;\n\n        private static SaveWriter sSaveWriter = new SaveWriter();", "Board: one reusable SaveWriter")
replace_once("Board.cs", "                SaveWriter w = new SaveWriter();", "                sSaveWriter.Clear();\n                SaveWriter w = sSaveWriter;", "Board.SaveGame: reuse the writer")
# --- r13: no splash. The LiveArea startup image already covers it; the loading screen is now plain black, then the main menu.
replace_once("LoadingScreen.cs", 'mSplashImage = theApp.GetImage("images/splash", true);', "mSplashImage = null;", "LoadingScreen: no splash image")
replace_once("LoadingScreen.cs", "theApp.mClearColor = Microsoft.Xna.Framework.Color.White;", "theApp.mClearColor = Microsoft.Xna.Framework.Color.Black;", "LoadingScreen: black clear colour")
replace_once("LoadingScreen.cs", "            g.SetColor(Microsoft.Xna.Framework.Color.White);", "            g.SetColor(Microsoft.Xna.Framework.Color.Black);", "LoadingScreen: black background")

# =====================================================================================================================
# --- r14: shake-to-scramble worked three times and then stopped (r13 log: the sensor kept reporting 1.8-3.5 g jumps, so the detector or its state was stuck).
# The detector is rewritten with double-precision times, state that is cleared whenever the board is busy or a dialog is open, and a counted run of strong direction reversals.
replace_once("BookWormApp.cs", "        private float mShakeQuietUntil = float.MinValue;", "        private float mShakeQuietUntil = float.MinValue;\n\n        private double mShakeLastT = -100.0;\n\n        private double mShakeQuietT = -100.0;\n\n        private int mShakeFlips;\n\n        private bool mShakeHaveDir;\n\n        private bool mShakeWasBusy;", "shake: double-precision state")
replace_body("BookWormApp.cs", r"public override void AccelerometerDidAccelerate\(double timestamp, double ax, double ay, double az\)", """            float[] anAccel = mAccelNow;
            anAccel[0] = (float)ax;
            anAccel[1] = (float)ay;
            anAccel[2] = (float)az;
            float[] aJolt = mJoltSpare;
            float aSize2 = 0;
            for (int i = 0; i < 3; i++)
            {
                mAccelLow[i] = anAccel[i] * (1f - ACCEL_FILTER) + mAccelLow[i] * ACCEL_FILTER;
                aJolt[i] = anAccel[i] - mAccelLow[i];
                aSize2 += aJolt[i] * aJolt[i];
            }
            bool aBusy = mBoard == null || mBoard.mDisabled || mWidgetManager.mBaseModalWidget != null;
            if (aBusy)
            {
                // a dialog, a pause or a menu: forget the shake in progress, and give the next shake a clean start
                mShakeFlips = 0;
                mShakeHaveDir = false;
                mShakeWasBusy = true;
                return;
            }
            if (mShakeWasBusy)
            {
                mShakeWasBusy = false;
                mShakeQuietT = timestamp + 0.3;
            }
            if (aSize2 <= 0.32f)
            {
                return;
            }
            if (timestamp < mShakeQuietT)
            {
                return;
            }
            float aSize = (float)System.Math.Sqrt(aSize2);
            float aDot = 0;
            for (int i = 0; i < 3; i++)
            {
                aJolt[i] /= aSize;
                aDot += aJolt[i] * mShakeDir[i];
            }
            double aGap = timestamp - mShakeLastT;
            if (!mShakeHaveDir || aGap > 0.4)
            {
                mShakeFlips = 0;
            }
            else if (aDot < -0.6f)
            {
                mShakeFlips++;
                if (mShakeFlips >= 3)
                {
                    mShakeFlips = 0;
                    mShakeHaveDir = false;
                    mShakeQuietT = timestamp + 0.75;
                    Console.WriteLine("[shake] scramble requested");
                    mBoard.RequestScramble();
                    return;
                }
                mShakeCount = mShakeFlips;
                PlayShake();
            }
            else if (aGap < 0.05)
            {
                // same stroke still going: keep the earlier direction and time
                return;
            }
            mJoltSpare = mShakeDir;
            mShakeDir = aJolt;
            mShakeHaveDir = true;
            mShakeLastT = timestamp;
""", "shake: robust detector")
# --- r15: the old page slides away with the new one (no snapshot). When Start toggles the page, the widgets the switch takes off the screen (the board, or the bookshelf) are remembered with their places,
#     put back where they were and drawn for the 320 ms of the slide, one screen height from the new page. Nothing is copied or allocated: the list holds references and is emptied when the slide ends.
replace_once("PageSlide.cs", "        private const int DURATION = 320;\n", """        private const int DURATION = 610;

        private const int MAX = 24;

        private static Widget[] mRem = new Widget[MAX];

        private static int[] mRemX = new int[MAX];

        private static int[] mRemY = new int[MAX];

        private static int mRemCount;

        private static Widget[] mDep = new Widget[MAX];

        private static int mDepCount;

        private static int mLastDir;

        private static int mOldHeight;

        /// <summary>Before the switch: the height of the page that is leaving (the screen's, in game units).</summary>
        public static void SetOldHeight(int theHeight)
        {
            mOldHeight = theHeight;
        }

        public static int OldHeight()
        {
            return mOldHeight;
        }

        /// <summary>Before the switch: forget the last slide's departing widgets.</summary>
        public static void Prepare()
        {
            Release();
            mRemCount = 0;
        }

        /// <summary>Before the switch: a widget that is on the screen now, with its place.</summary>
        public static void Remember(Widget theWidget)
        {
            if (mRemCount < MAX)
            {
                mRem[mRemCount] = theWidget;
                mRemX[mRemCount] = theWidget.mX;
                mRemY[mRemCount] = theWidget.mY;
                mRemCount++;
            }
        }

        /// <summary>After the switch: those that left the screen (no parent now) go back to their places and are drawn (by priority) while the slide lasts.</summary>
        public static void KeepDeparting()
        {
            mDepCount = 0;
            for (int i = 0; i < mRemCount; i++)
            {
                Widget aWidget = mRem[i];
                mRem[i] = null;
                if (aWidget == null || aWidget.mParent != null)
                {
                    continue;
                }
                aWidget.mX = mRemX[i];
                aWidget.mY = mRemY[i];
                int aPos = mDepCount;
                while (aPos > 0 && mDep[aPos - 1].mPriority > aWidget.mPriority)
                {
                    mDep[aPos] = mDep[aPos - 1];
                    aPos--;
                }
                mDep[aPos] = aWidget;
                mDepCount++;
            }
            mRemCount = 0;
        }

        public static bool Moving()
        {
            return mDir != 0;
        }

        public static int Dir()
        {
            return mLastDir;
        }

        public static int DepartingCount()
        {
            return mDepCount;
        }

        public static Widget DepartingAt(int theIndex)
        {
            return mDep[theIndex];
        }

        /// <summary>The slide is over: let go of the departing widgets.</summary>
        public static void Release()
        {
            for (int i = 0; i < mDepCount; i++)
            {
                mDep[i] = null;
            }
            mDepCount = 0;
        }
""", "PageSlide: departing widgets")
replace_once("PageSlide.cs", "            mDir = theDir;\n", "            mDir = theDir;\n            mLastDir = theDir;\n", "PageSlide: remember direction")
replace_once("WidgetManager.cs", "            new2.Translate(0, PageSlide.OffsetY(mApp.mHeight));\n", "            int aSlideOff = PageSlide.OffsetY(mApp.mHeight);\n            new2.Translate(0, aSlideOff);\n", "WidgetManager: keep the slide offset")
replace_once("WidgetManager.cs", "            FlushDeferredOverlayWidgets(int.MaxValue);\n            mCurG = null;\n            aNewGraphics.PrepareForReuse();", """            if (PageSlide.Moving())
            {
                // r17c: the leaving page is the picture the screen showed before the switch (taken in that Present), drawn one screen height from the new page: nothing of its layout is needed.
                if (PageSlide.HasSnapshot())
                {
                    int aNewH = mApp.mHeight;
                    GlobalStaticVars.g.EndFrame();
                    NativeHost.SnapshotDraw(aSlideOff - PageSlide.Dir() * aNewH, aNewH);
                    GlobalStaticVars.g.BeginFrame();
                }
            }
            else if (!PageSlide.Waiting() && PageSlide.HasSnapshot())
            {
                NativeHost.SnapshotFree();
            }
            FlushDeferredOverlayWidgets(int.MaxValue);
            mCurG = null;
            aNewGraphics.PrepareForReuse();""", "WidgetManager: draw the snapshot of the leaving page")
replace_once("BookWormApp.cs", "            if (OrientationIsLandscape(mInterfaceOrientation))\n            {\n                InterfaceOrientationChanged(UI_ORIENTATION.UI_ORIENTATION_PORTRAIT);\n                PageSlide.Begin(-1);\n            }\n            else if (ShouldAutorotateToInterfaceOrientation(UI_ORIENTATION.UI_ORIENTATION_LANDSCAPE_LEFT))\n            {\n                InterfaceOrientationChanged(UI_ORIENTATION.UI_ORIENTATION_LANDSCAPE_LEFT);\n                PageSlide.Begin(1);\n            }\n", """            PageSlide.RequestSwitch();
        }

        /// <summary>r17c: the switch itself, once the old page's picture has been taken (PageSlide.SwitchDue, from UpdateFrames).</summary>
        private void DoTogglePageView()
        {
            Console.WriteLine("[slide] from " + mWidth + "x" + mHeight + " state " + mInterfaceState + " snapshot state " + NativeHost.SnapshotState());
            if (mLoadingDone && mInterfaceLock == 0 && mWidgetManager.mBaseModalWidget == null)
            {
                // the slide starts first, so the board's "interface done" (which would unpause it) sees it
                if (OrientationIsLandscape(mInterfaceOrientation))
                {
                    PageSlide.Begin(-1);
                    InterfaceOrientationChanged(UI_ORIENTATION.UI_ORIENTATION_PORTRAIT);
                }
                else if (ShouldAutorotateToInterfaceOrientation(UI_ORIENTATION.UI_ORIENTATION_LANDSCAPE_LEFT))
                {
                    PageSlide.Begin(1);
                    InterfaceOrientationChanged(UI_ORIENTATION.UI_ORIENTATION_LANDSCAPE_LEFT);
                }
            }
            if (!PageSlide.Moving())
            {
                NativeHost.SnapshotFree();
            }
""", "BookWormApp: remember the old page for the slide")
# --- r15: the Bookworm logo sits 30 lower; Circle cancels the Start New Game / Continue Game and Discard Saved Game sheets
replace_once("BookWormApp.cs", "mScreens[3] = new SlideInImage(this, AtlasResourceBase.IMAGE_GROUP11_00, new TPoint(mScreenPos.At(0), mScreenPos.At(4)),", "mScreens[3] = new SlideInImage(this, AtlasResourceBase.IMAGE_GROUP11_00, new TPoint(mScreenPos.At(0), mScreenPos.At(4) + 30),", "logo 30 lower (constructor)")
replace_once("BookWormApp.cs", "aLogo.mPos = new TPoint(mScreenPos.At(0), mScreenPos.At(4));", "aLogo.mPos = new TPoint(mScreenPos.At(0), mScreenPos.At(4) + 30);", "logo 30 lower (layout)")
replace_once("MenuNavigator.cs", "            if (GetDialog() != null || Busy())\n            {\n                return false;\n            }\n            if (mApp.mInterfaceState == 13)", """            Dialogoid aCancelSheet = GetDialog();
            if (aCancelSheet != null && (aCancelSheet.mId == BWGameSelector.DIALOG_NEW_OR_CONTINUE || aCancelSheet.mId == BWGameSelector.DIALOG_DISCARD) && !Busy())
            {
                aCancelSheet.mResult = 1001;
                aCancelSheet.Close();
                return true;
            }
            if (GetDialog() != null || Busy())
            {
                return false;
            }
            if (mApp.mInterfaceState == 13)""", "Circle cancels the new/continue and discard sheets")
# --- r17: the third shake plays a sound too (volume capped at full)
replace_once("BookWormApp.cs", "                aSound.SetVolume(mShakeCount * 0.5);", "                double aShakeVolume = mShakeCount * 0.5;\n                if (aShakeVolume > 1.0)\n                {\n                    aShakeVolume = 1.0;\n                }\n                aSound.SetVolume(aShakeVolume);", "shake sound volume cap")
replace_once("BookWormApp.cs", "                    Console.WriteLine(\"[shake] scramble requested\");\n", "                    mShakeCount = 3;\n                    PlayShake();\n                    Console.WriteLine(\"[shake] scramble requested\");\n", "third shake sound")
# --- r17 (wide layout): the board sits right on the bottom bar, no curtain between them
replace_once("ScreenPos.cs", "            int aNewBoardY = ((theHeight - aBoardHeight) / 2) - 55;", "            int aNewBoardY = System.Math.Max(0, aBoardY + mData[0x15c / 4] - aBoardHeight);", "board bottom on the bar's top")
# --- r17: the game-over fire stands on the board's bottom edge (wide layout) and follows the scaled board
replace_once("OverlayWidget.cs", "            int aLeft = aBoard.GetColX(thePiece.mCol) + aBoard.mX + aBoard.mTileWidth / 2 - aBandWidth / 2;\n            int aBottom = aBoard.mY + aBoard.GetRowY(thePiece.mCol, thePiece.mRow) + aBoard.mTileHeight;", "            int aLeft = aBoard.GetColX(thePiece.mCol) + aBoard.mX + aBoard.mTileWidth / 2 - aBandWidth / 2;\n            int aBottom = aBoard.mY + aBoard.GetRowY(thePiece.mCol, thePiece.mRow) + aBoard.mTileHeight;\n            if (mApp.mScreenPos.mWideGame)\n            {\n                aLeft = aBoard.mX + aBoard.ToShown(aBoard.GetColX(thePiece.mCol) + aBoard.mTileWidth / 2) - aBandWidth / 2;\n                aBottom = aBoard.mY + aBoard.mHeight;\n            }", "fire on the board's bottom edge")
# --- r17: the arcade countdown shows between Lex and the board (wide layout)
replace_once("Board.cs", "                AddPopup(mArcadeCountdown.ToString(), 0x8e);", "                AddCountdownPopup(mArcadeCountdown.ToString(), 0x8e);", "countdown popup")
replace_once("Board.cs", "        private void AddPopup(string theText, int theY)\n", """        /// <summary>Port (wide layout): the arcade countdown, centred between Lex and the board and level with his chest.</summary>
        private void AddCountdownPopup(string theText, int theY)
        {
            Points aPrevious = mBonusPopup;
            AddPopup(theText, theY);
            if (!mApp.mScreenPos.mWideGame || mBonusPopup == null)
            {
                return;
            }
            Lex aLex = mApp.mLex;
            Points aPopup = mBonusPopup;
            int aCenterX = (aLex.mX + aLex.mWidth + mX) / 2 - mX;
            int aBaseline = aLex.mY + aLex.mHeight * 7 / 10 - mY;
            aPopup.Resize(aCenterX - aPopup.mWidth / 2, aBaseline - aPopup.mFont.GetAscent(), aPopup.mWidth, aPopup.mHeight);
            mBonusPopup = aPrevious;
        }

        private void AddPopup(string theText, int theY)
""", "AddCountdownPopup")
# --- r17 (b): switching language leaked a dictionary every time (r16 soak log: heap 98 -> 146 MB over about a dozen switches, then 163 MB and the crash). The runtime has no GC, so each Dictionary kept its node array
#     (4 bytes per byte of the word file: 5-7 MB) and the file's bytes. Now one Dictionary object and one node array are reused (sized for the biggest file, 1.8 million nodes), and the file is read into one reused buffer.
replace_once("Dictionary.cs", "        public uint[] mNodes; // 0x04\n", "        public uint[] mNodes; // 0x04\n\n        /// <summary>Port: the word file's bytes, read into the same buffer for every language.</summary>\n        private static byte[] sReadBuffer;\n", "Dictionary: shared read buffer")
replace_once("Dictionary.cs", """            byte[] aData = theLanguage == null ? ContentFS.ReadAllBytes(thePath) : ContentFS.ReadAllBytes(thePath, theLanguage);
            if (aData == null)
            {
                return false;
            }
            Load(aData);
            return true;""", """            if (theLanguage == null)
            {
                string aFull = ContentFS.Resolve(thePath);
                if (aFull == null)
                {
                    return false;
                }
                bool aLoaded = false;
                using (System.IO.Stream aStream = ContentFS.OpenResolved(aFull))
                {
                    if (aStream.CanSeek)
                    {
                        int aLength = (int)aStream.Length;
                        if (sReadBuffer == null || sReadBuffer.Length < aLength)
                        {
                            sReadBuffer = new byte[System.Math.Max(aLength, 1800000)];
                        }
                        aStream.ReadExactly(sReadBuffer, 0, aLength);
                        Load(sReadBuffer, aLength);
                        aLoaded = true;
                    }
                }
                if (aLoaded)
                {
                    return true;
                }
            }
            byte[] aData = theLanguage == null ? ContentFS.ReadAllBytes(thePath) : ContentFS.ReadAllBytes(thePath, theLanguage);
            if (aData == null)
            {
                return false;
            }
            Load(aData);
            return true;""", "Dictionary: read into the shared buffer")
replace_once("Dictionary.cs", """        public void Load(byte[] theData)
        {
            mCapacity = theData.Length;
            mNodes = new uint[mCapacity];""", """        public void Load(byte[] theData)
        {
            Load(theData, theData.Length);
        }

        /// <summary>Port: loads the first theLength bytes of theData, reusing the node array when it is big enough.</summary>
        public void Load(byte[] theData, int theLength)
        {
            mCapacity = theLength;
            if (mNodes == null || mNodes.Length < theLength)
            {
                mNodes = new uint[System.Math.Max(theLength, 1800000)];
            }
            else
            {
                for (int aClear = 0; aClear < theLength; aClear++)
                {
                    mNodes[aClear] = 0;
                }
            }""", "Dictionary: reuse the node array")
replace_once("Dictionary.cs", "            foreach (byte c in theData)\n            {\n", "            for (int aByte = 0; aByte < theLength; aByte++)\n            {\n                byte c = theData[aByte];\n", "Dictionary: loop over the length")
replace_once("BookWormApp.cs", "        public Dictionary mDictionary = new Dictionary(); // 0x11dc\n", "        public Dictionary mDictionary = new Dictionary(); // 0x11dc\n\n        /// <summary>Port: the one Dictionary object (and its node array) every language is loaded into.</summary>\n        private Dictionary mSpareDictionary;\n", "BookWormApp: spare dictionary")
replace_once("BookWormApp.cs", "            Dictionary aDictionary = new Dictionary();\n            if (!aDictionary.LoadFile(\"dict/oed_encoded.txt\"))", "            Dictionary aDictionary = mSpareDictionary;\n            if (aDictionary == null)\n            {\n                aDictionary = new Dictionary();\n            }\n            if (!aDictionary.LoadFile(\"dict/oed_encoded.txt\"))", "LoadWords reuses the dictionary")
replace_once("BookWormApp.cs", "            mDictionary = aDictionary;\n            mBonusWords = aBonusWords;", "            mSpareDictionary = aDictionary;\n            mDictionary = aDictionary;\n            mBonusWords = aBonusWords;", "LoadWords keeps it for next time")
# --- r17c: the leaving page is a snapshot of the screen (taken in the Present that shows it, so the layout can change before the slide starts), freed when the slide ends.
replace_once("PageSlide.cs", "        public static bool Active()\n        {\n            return mDir != 0 && System.Environment.TickCount64 - mStart < DURATION;\n        }\n", """        private static int mWait = -1;

        /// <summary>Start: the screen's pixels are kept at the next Present; the switch itself follows once they are (SwitchDue).</summary>
        public static void RequestSwitch()
        {
            NativeHost.SnapshotRequest();
            mWait = 0;
        }

        /// <summary>Each update: true once, when the picture is taken (or could not be, or took too long) and the layout can switch.</summary>
        public static bool SwitchDue()
        {
            if (mWait < 0)
            {
                return false;
            }
            mWait++;
            int aState = NativeHost.SnapshotState();
            if (aState == 2 || aState == 3 || mWait > 200)
            {
                mWait = -1;
                return true;
            }
            return false;
        }

        public static bool Waiting()
        {
            return mWait >= 0;
        }

        public static bool HasSnapshot()
        {
            return NativeHost.SnapshotState() == 2;
        }

        public static bool Active()
        {
            return mWait >= 0 || (mDir != 0 && System.Environment.TickCount64 - mStart < DURATION);
        }
""", "PageSlide: snapshot switch")
replace_once("BookWormApp.cs", "            base.UpdateFrames();\n            if (UpdateChecker.HasUpdate)\n", "            base.UpdateFrames();\n            if (PageSlide.SwitchDue())\n            {\n                DoTogglePageView();\n            }\n            if (UpdateChecker.HasUpdate)\n", "BookWormApp: switch the page once the snapshot is taken")
# --- r17c: a language switch loads the localized clips again: the old effect's decoded audio is released first (SoundEffect.Dispose frees the PCM; the little object stays for instances that point at it)
replace_once("XNASoundManager.cs", "            XNASoundEntry xnasoundEntry = new XNASoundEntry();\n            xnasoundEntry.mSound = aSound;\n", "            XNASoundEntry anOldEntry = mSounds[(int)((UIntPtr)theSfxID)];\n            if (anOldEntry != null && anOldEntry.mSound != null)\n            {\n                anOldEntry.mSound.Dispose();\n            }\n            XNASoundEntry xnasoundEntry = new XNASoundEntry();\n            xnasoundEntry.mSound = aSound;\n", "XNASoundManager.LoadSound: release the clip it replaces")
# --- r17c: which step a language switch is in (a crash then names it in the log)
replace_once("BookWormApp.cs", "            Constants.Language = Localization.LANGUAGES[(Localization.CurrentIndex() + 1) % Localization.LANGUAGES.Length];\n            UnloadWords();\n", "            Constants.Language = Localization.LANGUAGES[(Localization.CurrentIndex() + 1) % Localization.LANGUAGES.Length];\n            Console.WriteLine(\"[lang] switching to language \" + (int)Constants.Language + \": words\");\n            UnloadWords();\n", "ChangeLanguage: log words step")
replace_once("BookWormApp.cs", "            Localization.LoadStrings(this);\n            // Lex's voice: the PC versions' own clips are in <lang>.lproj/sounds.\n            mResourceManager.ReloadLocalizedSounds();\n            mCollectionator.ReloadBooks();\n", "            Console.WriteLine(\"[lang] strings\");\n            Localization.LoadStrings(this);\n            // Lex's voice: the PC versions' own clips are in <lang>.lproj/sounds.\n            Console.WriteLine(\"[lang] sounds\");\n            mResourceManager.ReloadLocalizedSounds();\n            Console.WriteLine(\"[lang] books\");\n            mCollectionator.ReloadBooks();\n            Console.WriteLine(\"[lang] screens\");\n", "ChangeLanguage: log the steps")
replace_once("BookWormApp.cs", "            mBoard?.SyncBonusWordLanguage();\n        }\n", "            mBoard?.SyncBonusWordLanguage();\n            Console.WriteLine(\"[lang] done\");\n        }\n", "ChangeLanguage: log the end")

# --- r17d: the board stays paused until the slide has ended (Board.InterfaceStateDone would unpause it the moment the interface settles)
replace_once("Board.cs", "            SetPaused(1, mInterfaceTarget != 1);\n        }\n", """            if (mInterfaceTarget == 1 && PageSlide.Active())
            {
                mUnpauseAfterSlide = true;
                SetPaused(1, true);
            }
            else
            {
                mUnpauseAfterSlide = false;
                SetPaused(1, mInterfaceTarget != 1);
            }
        }

        private bool mUnpauseAfterSlide;

        /// <summary>Port addition: each update, once the page slide is over, the board that waited for it is unpaused.</summary>
        public void UnpauseAfterSlide()
        {
            if (mUnpauseAfterSlide && !PageSlide.Active())
            {
                mUnpauseAfterSlide = false;
                if (mInterfaceTarget == 1)
                {
                    SetPaused(1, false);
                }
            }
        }
""", "Board: stay paused until the slide is over")
replace_once("BookWormApp.cs", "            if (PageSlide.SwitchDue())\n            {\n                DoTogglePageView();\n            }\n", "            if (PageSlide.SwitchDue())\n            {\n                DoTogglePageView();\n            }\n            if (mBoard != null)\n            {\n                mBoard.UnpauseAfterSlide();\n            }\n", "BookWormApp: unpause the board after the slide")
# --- r17d: Circle closes the hint alert (Continue) and the can't-scramble alert (OK)
replace_once("MenuNavigator.cs", "            if (GetDialog() != null || Busy())\n            {\n                return false;\n            }\n            if (mApp.mInterfaceState == 13)", """            if (aCancelSheet != null && !aCancelSheet.mDisabled && !Busy() && mApp.mBoard != null && mApp.mBoard.mHintShowing && (aCancelSheet.mId == 0 || aCancelSheet.mId == Board.DIALOG_CANT_SCRAMBLE))
            {
                aCancelSheet.mResult = Board.DIALOG_CONTINUE;
                aCancelSheet.Close();
                return true;
            }
            if (GetDialog() != null || Busy())
            {
                return false;
            }
            if (mApp.mInterfaceState == 13)""", "MenuNavigator: Circle closes the hint alerts")

# --- r18: the title cache evicts ONE (the least recently used) title at its limit instead of dropping all of them, and holds fewer.
# Dropping all 48 at once made a language switch (or a long session) re-render dozens of titles in a few frames while the dropped ones' GPU memory was
# still parked, so 43-45 render targets + their parked twins used up all GPU memory and glClear on the next new one crashed (dumps 2d68eb49, c91e3757).
replace_once("GradientText.cs", "            public int mTop;\n        }", "            public int mTop;\n            public int mStamp;\n        }\n\n        private static int sStamp;", "title cache: use stamp")
replace_once("GradientText.cs", "private const int CACHE_LIMIT = 48;", "private const int CACHE_LIMIT = 24;", "title cache: limit 24")
replace_once("GradientText.cs", "                    anEntry = sCacheEntries[aCacheIdx];\n                    break;", "                    anEntry = sCacheEntries[aCacheIdx];\n                    sStamp++;\n                    anEntry.mStamp = sStamp;\n                    break;", "title cache: stamp on hit")
replace_once("GradientText.cs", '''            if (sCacheEntries.Count >= CACHE_LIMIT)
            {
                ClearCache();
            }''', '''            if (sCacheEntries.Count >= CACHE_LIMIT)
            {
                int anOldest = 0;
                for (int aCacheIdx = 1; aCacheIdx < sCacheEntries.Count; aCacheIdx++)
                {
                    if (sCacheEntries[aCacheIdx].mStamp < sCacheEntries[anOldest].mStamp)
                    {
                        anOldest = aCacheIdx;
                    }
                }
                sCacheEntries[anOldest].mImage.Dispose();
                sCacheKeys.RemoveAt(anOldest);
                sCacheEntries.RemoveAt(anOldest);
            }''', "title cache: evict the oldest")
replace_once("GradientText.cs", "CacheEntry anEntry = new CacheEntry { mImage = new MemoryImage(), mLeft = aLeft, mTop = aTop };", "sStamp++;\n            CacheEntry anEntry = new CacheEntry { mImage = new MemoryImage(), mLeft = aLeft, mTop = aTop, mStamp = sStamp };", "title cache: stamp on build")

# --- r18: the slide's clock starts at the first frame that is DRAWN. r17d starts the slide (Begin) before the layout switch so the board sees it, but the switch to
# the bookshelf takes 280-650 ms inside that same update; the clock was already running, so the slide began part-way or was over before it drew (log 4f091e95).
replace_once("PageSlide.cs", "            mDir = theDir;\n            mLastDir = theDir;\n", "            mDir = theDir;\n            mLastDir = theDir;\n            mFresh = true;\n", "PageSlide: clock starts at the first drawn frame (Begin)")
replace_once("PageSlide.cs", "        private static int mWait = -1;\n", "        private static int mWait = -1;\n\n        private static bool mFresh;\n", "PageSlide: fresh flag")
replace_once("PageSlide.cs", "return mWait >= 0 || (mDir != 0 && System.Environment.TickCount64 - mStart < DURATION);", "return mWait >= 0 || mFresh || (mDir != 0 && System.Environment.TickCount64 - mStart < DURATION);", "PageSlide: active until it has started")
replace_once("PageSlide.cs", "            long anElapsed = System.Environment.TickCount64 - mStart;\n", "            if (mFresh)\n            {\n                mFresh = false;\n                mStart = System.Environment.TickCount64;\n            }\n            long anElapsed = System.Environment.TickCount64 - mStart;\n", "PageSlide: start the clock when the first frame draws")

# --- r19/r20: the options pages.
# Page 1: sound effects, music, then confirm to scramble, submit by dragging, show hints, show definitions (English only). Page 2: a "Languages" header and one
# button per language (two columns, Portuguese on the left under Italian). The bottom link says Languages / Back and is drawn at 1.5x. Locked (their controls
# are gone): landscape books ON, UI layout AUTO, texture quality MEDIUM, check for updates OFF (the update check is stubbed on the Vita).
replace_once("Constants.cs", "            int aSaved = ReadSavedTextureSide();\n            if (aSaved == 0)\n            {\n                SaveTextureSide(TextureSide);\n                return;\n            }", "            // r19: locked to Medium (the iPad 768 set) on the Vita; a textures.txt left by an older build is ignored (High ran out of memory at start-up)\n            int aSaved = LAYOUT_IPAD.X;\n            if (aSaved == 0)\n            {\n                SaveTextureSide(TextureSide);\n                return;\n            }", "locked: texture quality Medium")
replace_once("Constants.cs", "                    aMode == LAYOUT_MODE_IPAD)\n", "                    false)\n", "locked: UI layout Auto (a layout.txt from an older build is ignored)")
replace_once("BookWormApp.cs", "RegistryReadBoolean(\"LandscapeBooks\", ref mLandscapeBooks);", "RegistryReadBoolean(\"LandscapeBooks\", ref mLandscapeBooks);\n            mLandscapeBooks = true;", "locked: landscape books on")
replace_once("BookWormApp.cs", "RegistryReadBoolean(\"CheckForUpdates\", ref mCheckForUpdates);", "RegistryReadBoolean(\"CheckForUpdates\", ref mCheckForUpdates);\n            mCheckForUpdates = false;", "locked: check for updates off")
replace_once("BookWormApp.cs", "public bool mCheckForUpdates = true;", "public bool mCheckForUpdates = false;", "check for updates default off")
# a language picked by its own button (the old link cycled to the next one)
replace_once("BookWormApp.cs", "public void ChangeLanguage()", "public void ChangeLanguage(int theIndex = -1)", "ChangeLanguage(index)")
replace_once("BookWormApp.cs", "Constants.Language = Localization.LANGUAGES[(Localization.CurrentIndex() + 1) % Localization.LANGUAGES.Length];", "int aNextLanguage = theIndex >= 0 ? theIndex : (Localization.CurrentIndex() + 1) % Localization.LANGUAGES.Length;\n            Constants.Language = Localization.LANGUAGES[aNextLanguage];", "ChangeLanguage: the language asked for")
replace_once("OptionsDialog.cs", "        public const int LINK_LAYOUT = 11;\n", """        public const int LINK_LAYOUT = 11;

        /// <summary>r19: the language buttons' ids, LANGUAGE_BUTTON_BASE + the index in Localization.LANGUAGES.</summary>
        public const int LANGUAGE_BUTTON_BASE = 20;

        /// <summary>r19: one button per language, on the languages page.</summary>
        public BarButton[] mLanguageButtons;

        /// <summary>r20: the "Languages" heading at the top of the languages page (the labels' white lettering with the black outline).</summary>
        public LabelWidget mLanguagesHeader;

        /// <summary>r20: the buttons' names, by Localization.LANGUAGES, in plain Latin letters (the accented ones are not in the font).</summary>
        private static readonly string[] LANGUAGE_BUTTON_NAMES = { "English", "Espanol", "Francais", "Deutsch", "Italiano", "Svenska", "Portugues" };
""", "Options: language button ids")
replace_once("OptionsDialog.cs", "public HyperlinkWidget mPageLink;", "public BigLink mPageLink;", "Options: page link is a BigLink")
replace_once("OptionsDialog.cs", "mPageLink = MakeLink(LINK_PAGE,", "mPageLink = (BigLink)MakeLink(LINK_PAGE,", "Options: page link cast")
replace_once("OptionsDialog.cs", "HyperlinkWidget aLink = new HyperlinkWidget(theId, this);", "HyperlinkWidget aLink = new BigLink(theId, this);", "Options: MakeLink makes a BigLink")
replace_once("OptionsDialog.cs", "            WidenTouchArea(mPageLink);\n", "            WidenTouchArea(mPageLink, BigLink.SCALE);\n", "Options: the big link's touch area")
replace_once("OptionsDialog.cs", "private static void WidenTouchArea(HyperlinkWidget theLink)\n        {\n            int aHeight = theLink.mFont.GetHeight();", "private static void WidenTouchArea(HyperlinkWidget theLink, float theScale = 1f)\n        {\n            int aHeight = (int)(theLink.mFont.GetHeight() * theScale);", "Options: touch area scale")
replace_once("OptionsDialog.cs", "            mTextureSide = Constants.ReadSavedTextureSide();\n            if (mTextureSide == 0)\n            {\n                mTextureSide = Constants.TextureSide;\n            }\n            SetTexts();", """            mTextureSide = Constants.TextureSide;
            mLanguagesHeader = MakeLabel("");
            mLanguageButtons = new BarButton[Localization.LANGUAGES.Length];
            for (int aLangIdx = 0; aLangIdx < mLanguageButtons.Length; aLangIdx++)
            {
                BarButton aLangButton = new BarButton(LANGUAGE_BUTTON_BASE + aLangIdx, this, theApp, AtlasResourceBase.IMAGE_GROUP1_20, AtlasResourceBase.IMAGE_GROUP1_22);
                aLangButton.SetFont(Res.FONT_ARIAL_LARGE);
                AddWidget(aLangButton);
                mLanguageButtons[aLangIdx] = aLangButton;
            }
            SetTexts();""", "Options: build the language buttons and header")
replace_body("OptionsDialog.cs", r"private void SetTexts\(\)", """            SetLabel(mSfxLabel, "Sound Effects");
            SetLabel(mMusicLabel, "Music Tracks");
            SetLabel(mHintsLabel, "Show Hints");
            SetLabel(mDefinitionsLabel, "Show Definitions");
            SetLabel(mConfirmScrambleLabel, "Confirm to Scramble");
            SetLabel(mSubmitByDraggingLabel, "Submit by Dragging");
            SetLabel(mLanguagesHeader, "Languages");
            // Port: the switches' ON / OFF art is English; translated, their names are drawn as text.
            foreach (Switch aSwitch in new[] { mHintsSwitch, mDefinitionsSwitch, mConfirmScrambleSwitch, mSubmitByDraggingSwitch })
            {
                aSwitch.mOnText = Localization.IsTranslated ? SexyAppBase.Loc("ON") : null;
                aSwitch.mOffText = Localization.IsTranslated ? SexyAppBase.Loc("OFF") : null;
                aSwitch.MarkDirty();
            }
            mPageLink.mLabel = SexyAppBase.Loc(mExtraPage ? "Back" : "Languages");
            mPageLink.Resize(mPageLink.mX, mPageLink.mY, (int)System.Math.Ceiling(mPageLink.mFont.StringWidth(mPageLink.mLabel) * BigLink.SCALE), (int)System.Math.Ceiling(mPageLink.mFont.GetHeight() * BigLink.SCALE));
            int aCurrentLanguage = Localization.CurrentIndex();
            for (int aLangIdx = 0; aLangIdx < mLanguageButtons.Length; aLangIdx++)
            {
                mLanguageButtons[aLangIdx].mLabel = LANGUAGE_BUTTON_NAMES[aLangIdx];
                mLanguageButtons[aLangIdx].mSelected = aLangIdx == aCurrentLanguage;
                mLanguageButtons[aLangIdx].MarkDirty();
            }""", "Options: texts")
replace_body("OptionsDialog.cs", r"private void LayoutControls\(\)", """            int aPad = mApp.mScreenPos.At(0x1b8);
            int aGap = mApp.mScreenPos.At(0x1bc);
            TRect aRect = mPageRect;
            aRect.mX += aPad;
            aRect.mWidth += aPad;
            mVersionLabel.Layout(0xa000, this, -aRect.mWidth, 5 - aRect.mHeight, 0, 0);
            // the bottom middle: the link to the other page (1.5x the text's size, growing upward from the bottom)
            mPageLink.Layout(0x108000, this, (aRect.mX - aRect.mWidth) / 2, 5 - aRect.mHeight, 0, 0);
            // The top: "Sound Effects" on page 1, "Languages" on page 2.
            int aTopWidth = mWidth - (aRect.mWidth + aRect.mX);
            mSfxLabel.Layout(0x70, this, aRect.mX, aRect.mY, aTopWidth, 0);
            mLanguagesHeader.Layout(0x70, this, aRect.mX, aRect.mY, aTopWidth, 0);
            // Page 1: the two sliders, then confirm to scramble, submit by dragging, show hints and (English only; the PC versions'
            // HAS_DEFINITIONS is false) show definitions, the gaps squeezed so all of them fit above the link.
            int aSwitches = 3;
            int aTotal = mSfxLabel.mHeight + mSfxSlider.mHeight + mMusicLabel.mHeight + mMusicSlider.mHeight + aSwitches * mHintsSwitch.mHeight;
            int anAvail = (mPageLink.mY - aGap) - mSfxLabel.mY;
            int aTight = (anAvail - aTotal) / (3 + aSwitches);
            if (aTight > aGap)
            {
                aTight = aGap;
            }
            if (aTight < 0)
            {
                aTight = 0;
            }
            mSfxSlider.Layout(0x1201, mSfxLabel, 0, aTight, 0, 0);
            mMusicLabel.Layout(0x1201, mSfxSlider, 0, aTight, 0, 0);
            mMusicSlider.Layout(0x1201, mMusicLabel, 0, aTight, 0, 0);
            mHintsSwitch.Layout(0x2200, mMusicSlider, 0, aTight, 0, 0);
            mConfirmScrambleSwitch.Layout(0x2200, mHintsSwitch, 0, aTight, 0, 0);
            mSubmitByDraggingSwitch.Layout(0x2200, mConfirmScrambleSwitch, 0, aTight, 0, 0);
            mConfirmScrambleLabel.Layout(0x200800, mConfirmScrambleSwitch, -aPad, 0, 0, 0);
            mSubmitByDraggingLabel.Layout(0x200800, mSubmitByDraggingSwitch, -aPad, 0, 0, 0);
            mHintsLabel.Layout(0x200800, mHintsSwitch, -aPad, 0, 0, 0);
            mSfxLabel.mJustifyH = 0;
            mMusicLabel.mJustifyH = 0;
            mLanguagesHeader.mJustifyH = 0;
            mHintsLabel.mJustifyH = 1;
            mDefinitionsLabel.mJustifyH = 1;
            mConfirmScrambleLabel.mJustifyH = 1;
            mSubmitByDraggingLabel.mJustifyH = 1;
            // Page 2: the language buttons under the header.
            LayOutLanguageButtons(aGap);
            // One page at a time.
            bool aMain = !mExtraPage;
            mSfxLabel.SetVisible(aMain);
            mSfxSlider.SetVisible(aMain);
            mMusicLabel.SetVisible(aMain);
            mMusicSlider.SetVisible(aMain);
            mConfirmScrambleLabel.SetVisible(aMain);
            mConfirmScrambleSwitch.SetVisible(aMain);
            mSubmitByDraggingLabel.SetVisible(aMain);
            mSubmitByDraggingSwitch.SetVisible(aMain);
            mHintsLabel.SetVisible(aMain);
            mHintsSwitch.SetVisible(aMain);
            mDefinitionsSwitch.SetVisible(false);
            mDefinitionsLabel.SetVisible(false);
            mLanguagesHeader.SetVisible(mExtraPage);
            for (int aLangIdx = 0; aLangIdx < mLanguageButtons.Length; aLangIdx++)
            {
                mLanguageButtons[aLangIdx].SetVisible(mExtraPage);
            }
            // Locked and gone: the old language link, landscape books, check for updates, UI layout, texture quality.
            mLanguageLink.SetVisible(false);
            mLandscapeBooksLabel.SetVisible(false);
            mLandscapeBooksSwitch.SetVisible(false);
            mCheckForUpdatesLabel.SetVisible(false);
            mCheckForUpdatesSwitch.SetVisible(false);
            mLayoutLabel.SetVisible(false);
            mLayoutButton.SetVisible(false);
            mTexturesLabel.SetVisible(false);
            mTexturesButton.SetVisible(false);
            mRestartLabel.SetVisible(false);""", "Options: layout")
replace_once("OptionsDialog.cs", "        /// <summary>Port: shows the options or the extra options.</summary>\n", """        /// <summary>
        /// r20: the language buttons under the "Languages" header, in two columns (English, Espanol / Francais, Deutsch / Italiano, Svenska /
        /// Portugues under Italiano), each 90% of the size they had in r19, the pair of columns centred. One lettering size for every
        /// language, set by the longest name (the white capitals and the gold lettering each have their own).
        /// </summary>
        private void LayOutLanguageButtons(int theGap)
        {
            int aCount = mLanguageButtons.Length;
            int aColumns = 2;
            int aRows = (aCount + aColumns - 1) / aColumns;
            int aLeft = mSfxLabel.mX;
            int aRight = mConfirmScrambleSwitch.mX + mConfirmScrambleSwitch.mWidth;
            int aTop = mLanguagesHeader.mY + mLanguagesHeader.mHeight + theGap;
            int aBottom = mPageLink.mY - theGap;
            int anAvail = aBottom - aTop;
            int aNatural = AtlasResourceBase.IMAGE_GROUP1_20.mHeight;
            int aFit = (anAvail - (aRows - 1) * theGap) / aRows;
            int aFullHeight = System.Math.Min(aNatural * 3 / 2, aFit);
            if (aFullHeight < 24)
            {
                aFullHeight = 24;
            }
            int aHeight = aFullHeight * 9 / 10;
            int aWidth = (aRight - aLeft - theGap) / aColumns * 9 / 10;
            int aPitch = aHeight + theGap;
            if (aRows > 1)
            {
                aPitch = System.Math.Min(aHeight + 2 * theGap, (anAvail - aHeight) / (aRows - 1));
                if (aPitch < aHeight + theGap)
                {
                    aPitch = aHeight + theGap;
                }
                // r21: the space between the rows is 60% of what it was, leaving more room under the header and above the link
                aPitch = aHeight + (aPitch - aHeight) * 6 / 10;
            }
            int aBlock = aHeight + (aRows - 1) * aPitch;
            int aStartY = aTop + System.Math.Max(0, (anAvail - aBlock) / 2);
            int aStartX = aLeft + (aRight - aLeft - (aColumns * aWidth + (aColumns - 1) * theGap)) / 2;
            for (int anIdx = 0; anIdx < aCount; anIdx++)
            {
                int aRow = anIdx / aColumns;
                int aColumn = anIdx % aColumns;
                mLanguageButtons[anIdx].Resize(aStartX + aColumn * (aWidth + theGap), aStartY + aRow * aPitch, aWidth, aHeight);
            }
            // One size for all: the white capitals' height and the gold lettering's scale, as the longest name needs them to fit its button.
            float aMaxInk = (float)(aWidth - aHeight * 2 / 3);
            float aBaseCap = mLanguageButtons[0].CapHeight();
            float aCap = aBaseCap;
            Font aGold = Res.FONT_COOPER_OUTLINED;
            float aGoldBlock = aGold.GetAscent() * 0.72f;
            float aScale = System.Math.Min(1f, (float)(aHeight * 9 / 10) / aGoldBlock);
            for (int anIdx = 0; anIdx < aCount; anIdx++)
            {
                float anInk = Switch.CapTextWidth(Res.FONT_ARIAL_LARGE, LANGUAGE_BUTTON_NAMES[anIdx].ToUpperInvariant(), aBaseCap);
                if (anInk > aMaxInk && anInk > 0f)
                {
                    aCap = System.Math.Min(aCap, aBaseCap * aMaxInk / anInk);
                }
                float aGoldWidth = (float)aGold.StringWidth(LANGUAGE_BUTTON_NAMES[anIdx]);
                if (aGoldWidth > aMaxInk && aGoldWidth > 0f)
                {
                    aScale = System.Math.Min(aScale, aMaxInk / aGoldWidth);
                }
            }
            for (int anIdx = 0; anIdx < aCount; anIdx++)
            {
                mLanguageButtons[anIdx].mLabelCap = aCap;
                mLanguageButtons[anIdx].mLabelScale = aScale;
            }
        }

        /// <summary>Port: shows the options or the extra options.</summary>
""", "Options: language button layout")
replace_body("OptionsDialog.cs", r"public void ButtonDepress\(int theId\)", """            if (theId == LINK_PAGE)
            {
                mApp.PlaySound(Res.SOUND_BUTTON_CLICK);
                ShowPage(!mExtraPage);
                return;
            }
            if (theId >= LANGUAGE_BUTTON_BASE && theId < LANGUAGE_BUTTON_BASE + Localization.LANGUAGES.Length)
            {
                int aPicked = theId - LANGUAGE_BUTTON_BASE;
                if (aPicked == Localization.CurrentIndex())
                {
                    return;
                }
                mApp.PlaySound(Res.SOUND_BUTTON_CLICK);
                mApp.ChangeLanguage(aPicked);
                // Port: Lex's "OPTIONS!" balloon says it again in the new language (fading the old text out).
                if (mApp.mWordBalloon.GetMode() == WordBalloon.MODE_EXCLAIM)
                {
                    mApp.mWordBalloon.Say(SexyAppBase.Loc("OPTIONS!"));
                }
                SetTexts();
                LayoutControls();
                MarkDirty();
            }""", "Options: a language button")
# the link drawn at 1.5x; the bar button's selected look and common lettering size
replace_once("OptionsDialog.cs", "    /// <summary>\n    /// Port addition: a button on one of the dialogs' bars (green or red)", """    /// <summary>Port (r19): a link drawn at SCALE times its font's size (the Languages / Back link).</summary>
    public class BigLink : HyperlinkWidget
    {
        public const float SCALE = 1.5f;

        public BigLink(int theId, ButtonListener theListener) : base(theId, theListener)
        {
        }

        public override void Draw(Graphics g)
        {
            int aTextWidth = mFont.StringWidth(mLabel);
            int aX = (int)System.Math.Round((mWidth / SCALE - aTextWidth) / 2f);
            int aBaseline = (int)System.Math.Round((mHeight / SCALE + mFont.GetAscent()) / 2f) - 1;
            g.SetScale(SCALE, SCALE, 0f, 0f);
            if (mIsOver)
            {
                g.SetColor(mOverColor);
            }
            else
            {
                g.SetColor(mColor);
            }
            g.SetFont(mFont);
            g.DrawString(mLabel, aX, aBaseline);
            for (int i = 0; i < mUnderlineSize; i++)
            {
                g.FillRect(aX, aBaseline + mUnderlineOffset + i, aTextWidth, 1);
            }
            g.SetScale(1f, 1f, 0f, 0f);
        }
    }

    /// <summary>
    /// Port addition: a button on one of the dialogs' bars (green or red)""", "Options: BigLink")
replace_once("OptionsDialog.cs", "        public int mAlpha = 0xff;\n", "        public int mAlpha = 0xff;\n\n        /// <summary>r19: the language picked: its name in the game's gold outlined lettering.</summary>\n        public bool mSelected;\n\n        /// <summary>r20: the lettering size all the language buttons share (0: fit this button's own label): the white capitals' height, the gold lettering's scale.</summary>\n        public float mLabelCap;\n\n        public float mLabelScale;\n", "BarButton: selected, common sizes")
replace_once("OptionsDialog.cs", "        private float CapHeight()\n        {\n            return Switch.LabelCapHeight(mLabelArt) * SQUISH;", "        public float CapHeight()\n        {\n            float aHeightScale = mHeight > 0 ? (float)mHeight / (float)mBar.mHeight : 1f;\n            return Switch.LabelCapHeight(mLabelArt) * SQUISH * aHeightScale;", "BarButton: lettering follows the height")
replace_once("OptionsDialog.cs", "                Switch.DrawCapText(g, mFont, mLabel.ToUpperInvariant(), mWidth / 2f, mHeight / 2f, CapHeight(), aTint);", """                if (mSelected)
                {
                    string[] aSelectedLines = { mLabel };
                    if (mLabelScale > 0f)
                    {
                        Font aGold = Res.FONT_COOPER_OUTLINED;
                        int aGoldBaseline = mHeight / 2 + (int)System.Math.Round(mLabelScale * aGold.GetAscent() * 0.72f / 2f);
                        GradientText.Draw(g, aGold, aSelectedLines, mWidth / 2, aGoldBaseline, GradientText.BANNER_TOP, GradientText.BANNER_BOTTOM, GradientText.BANNER_OUTLINE, 0, mLabelScale);
                    }
                    else
                    {
                        GradientText.DrawFitted(g, Res.FONT_COOPER_OUTLINED, aSelectedLines, mWidth / 2, mHeight / 2, mWidth - mHeight, mHeight * 9 / 10, GradientText.BANNER_TOP, GradientText.BANNER_BOTTOM, GradientText.BANNER_OUTLINE);
                    }
                }
                else
                {
                    string anUpper = mLabel.ToUpperInvariant();
                    float aCap = CapHeight();
                    if (mLabelCap > 0f)
                    {
                        aCap = mLabelCap;
                    }
                    else
                    {
                        float anInk = Switch.CapTextWidth(mFont, anUpper, aCap);
                        float aMaxInk = (float)(mWidth - mHeight);
                        if (anInk > aMaxInk && aMaxInk > 0f)
                        {
                            aCap = aCap * aMaxInk / anInk;
                        }
                    }
                    Switch.DrawCapText(g, mFont, anUpper, mWidth / 2f, mHeight / 2f, aCap, aTint);
                }""", "BarButton: selected look, common lettering size")
# --- the pad's focus list follows the pages: page 1 sliders, the four switches, Languages; page 2 each language, Back.
replace_body("MenuNavigator.cs", r"private static List<Widget> GetOptions\(OptionsDialog theOptions\)", """            List<Widget> anAll = new List<Widget>();
            if (theOptions.mExtraPage)
            {
                for (int aLangIdx = 0; aLangIdx < theOptions.mLanguageButtons.Length; aLangIdx++)
                {
                    anAll.Add(theOptions.mLanguageButtons[aLangIdx]);
                }
            }
            else
            {
                anAll.Add(theOptions.mSfxSlider);
                anAll.Add(theOptions.mMusicSlider);
                anAll.Add(theOptions.mHintsSwitch);
                anAll.Add(theOptions.mConfirmScrambleSwitch);
                anAll.Add(theOptions.mSubmitByDraggingSwitch);
            }
            anAll.Add(theOptions.mPageLink);
            List<Widget> anOptions = new List<Widget>();
            for (int anAllIdx = 0; anAllIdx < anAll.Count; anAllIdx++)
            {
                if (anAll[anAllIdx] != null && anAll[anAllIdx].mVisible)
                {
                    anOptions.Add(anAll[anAllIdx]);
                }
            }
            return anOptions;""", "MenuNavigator: options focus list")

# --- r20: "Languages" (the options header and the link to that page) in each language
replace_once("Localization.cs", '{ "More Options", "Más opciones" },', '{ "More Options", "Más opciones" },\n            { "Languages", "Idiomas" },', "Languages: Spanish")
replace_once("Localization.cs", '{ "More Options", "Fler alternativ" },', '{ "More Options", "Fler alternativ" },\n            { "Languages", "Språk" },', "Languages: Swedish")
replace_once("Localization.cs", '{ "More Options", "Plus d\'options" },', '{ "More Options", "Plus d\'options" },\n            { "Languages", "Langues" },', "Languages: French")
replace_once("Localization.cs", '{ "More Options", "Weitere Optionen" },', '{ "More Options", "Weitere Optionen" },\n            { "Languages", "Sprachen" },', "Languages: German")
replace_once("Localization.cs", '{ "More Options", "Altre opzioni" },', '{ "More Options", "Altre opzioni" },\n            { "Languages", "Lingue" },', "Languages: Italian")
replace_once("Localization.cs", '{ "More Options", "Mais opções" },', '{ "More Options", "Mais opções" },\n            { "Languages", "Idiomas" },', "Languages: Portuguese")

# --- r21: Show Definitions is gone from the options and always on (all languages)
replace_once("BookWormApp.cs", "RegistryReadBoolean(\"ShowDefinitions\", ref mShowDefinitions);", "RegistryReadBoolean(\"ShowDefinitions\", ref mShowDefinitions);\n            mShowDefinitions = true;", "locked: show definitions on")

# --- r21: a Quit button on the main menu, under How to Play
replace_once("BWGameSelector.cs", "        public const int BUTTON_HOW_TO_PLAY = 6;", "        public const int BUTTON_HOW_TO_PLAY = 6;\n\n        /// <summary>r21: leaves the game (the game in progress is saved on the way out, as on any exit).</summary>\n        public const int BUTTON_QUIT = 9;\n\n        private TextOrImageButton mQuit;\n\n        /// <summary>r21: the Quit book (a blue-tinted copy of the purple book's strip under it): its top and height in the panel, and the strip's top in the art.</summary>\n        private int mQuitBookY;\n\n        private int mQuitBookH;\n\n        private int mQuitSrcY;\n\n        /// <summary>r24: the drop shadow under the Quit book (the art's rows under the purple book): where it goes, where it is in the art, its height.</summary>\n        private int mQuitShadowY;\n\n        private int mQuitShadowSrcY;\n\n        private int mQuitShadowH;\n\n        private Image mQuitArt;\n\n        /// <summary>r21: the Quit title's light blue gradient, top to bottom (the How to Play title's pink, in blue).</summary>\n        internal static readonly Color QUIT_TEXT_TOP = new Color(214, 234, 255, 255);\n\n        internal static readonly Color QUIT_TEXT_BOTTOM = new Color(70, 140, 235, 255);", "Quit: id and field")
replace_once("BWGameSelector.cs", "            mContinueArcade = AddButton(BUTTON_CONTINUE_ARCADE, AtlasResourceBase.IMAGE_GROUP11_16, 0x28);\n        }", """            mContinueArcade = AddButton(BUTTON_CONTINUE_ARCADE, AtlasResourceBase.IMAGE_GROUP11_16, 0x28);
            mQuit = new TextOrImageButton(BUTTON_QUIT, this, mApp);
            AddWidget(mQuit);
        }

        /// <summary>r21: a Quit book under the purple one (its strip of the panel art, tinted blue), the title in the modes' Cooper lettering; the panel grows to hold it.</summary>
        private void PlaceQuit()
        {
            int aH = mImage.mHeight;
            int aSrcBottom = aH * 940 / 1048;
            mQuitSrcY = aH * 757 / 1048;
            mQuitBookH = aSrcBottom - mQuitSrcY;
            mQuitBookY = aSrcBottom - aH * 2 / 1048;
            mQuitShadowSrcY = aH * 938 / 1048;
            mQuitShadowH = aH - mQuitShadowSrcY;
            mQuitShadowY = mQuitBookY + mQuitBookH;
            Resize(mX, mY - mQuitBookH, mWidth, mQuitShadowY + mQuitShadowH); // all the books up by the new book's height; the panel holds its shadow too
            // English: the art (images/quit_en.png, quit_enR.png, quit_eniPadR.png) in the Classic title's style; if it isn't there, or in the
            // other languages, the Cooper lettering.
            mQuit.mArt = null;
            // the lettering as big as How to Play's (that title, fitted to its button, sets the scale)
            mQuit.mTextScale = GradientText.FitScale(Res.FONT_COOPER_OUTLINED, new string[] { SexyAppBase.Loc("HOW TO PLAY") }, (int)(mHowToPlay.mWidth * 0.9f));
            if (!Localization.IsTranslated)
            {
                if (mQuitArt == null)
                {
                    mQuitArt = GradientText.LoadScaled(mApp, "images/quit_en", aH >= 900 ? 4 : aH >= 450 ? 2 : 1);
                }
                mQuit.mArt = mQuitArt;
            }
            if (mQuit.mArt != null)
            {
                mQuit.SetText(null, QUIT_TEXT_TOP, QUIT_TEXT_BOTTOM);
            }
            else
            {
                mQuit.SetText(SexyAppBase.Loc("Quit").ToUpperInvariant(), QUIT_TEXT_TOP, QUIT_TEXT_BOTTOM);
            }
            mQuit.Resize(mHowToPlay.mX, mQuitBookY, mHowToPlay.mWidth, mQuitBookH);
        }""", "Quit: create and place")
replace_once("BWGameSelector.cs", "            g.DrawImage(mImage, 0, 0);\n            base.Draw(g);", """            g.DrawImage(mImage, 0, 0);
            if (mQuitBookH > 0)
            {
                g.SetColorizeImages(true);
                g.SetColor(new Color(50, 135, 255, 255));
                g.DrawImage(mImage, new TRect(mImage.mWidth * 186 / 1184, mQuitBookY, mImage.mWidth - mImage.mWidth * 186 / 1184, mQuitBookH), new TRect(mImage.mWidth * 186 / 1184, mQuitSrcY, mImage.mWidth - mImage.mWidth * 186 / 1184, mQuitBookH));
                // r21: once more additively, so the blue comes out about twice as light
                g.SetDrawMode(1);
                g.DrawImage(mImage, new TRect(mImage.mWidth * 186 / 1184, mQuitBookY, mImage.mWidth - mImage.mWidth * 186 / 1184, mQuitBookH), new TRect(mImage.mWidth * 186 / 1184, mQuitSrcY, mImage.mWidth - mImage.mWidth * 186 / 1184, mQuitBookH));
                g.SetDrawMode(0);
                g.SetColorizeImages(false);
                g.DrawImage(mImage, new TRect(0, mQuitShadowY, mImage.mWidth, mQuitShadowH), new TRect(0, mQuitShadowSrcY, mImage.mWidth, mQuitShadowH));
            }
            base.Draw(g);""", "Quit: the book under the panel")
replace_once("BWGameSelector.cs", "        public void SetText(string theText, Color theTopColor, Color theBottomColor)", "        /// <summary>r21: art drawn centred in place of the text (English Quit).</summary>\n        public Image mArt;\n\n        /// <summary>r21: a fixed text scale (0: fit the button).</summary>\n        public float mTextScale;\n\n        public void SetText(string theText, Color theTopColor, Color theBottomColor)", "Quit: art field")
replace_once("BWGameSelector.cs", "        public override void Draw(Graphics g)\n        {\n            if (mLines == null)\n            {", "        public override void Draw(Graphics g)\n        {\n            if (mArt != null && mLines == null)\n            {\n                if (!mBtnNoDraw)\n                {\n                    g.DrawImage(mArt, (mWidth - mArt.mWidth) / 2, (mHeight - mArt.mHeight) / 2);\n                }\n                return;\n            }\n            if (mLines == null)\n            {", "Quit: draw the art")
replace_once("BWGameSelector.cs", "            float aScale = GradientText.FitScale(mFont, mLines, (int)(mWidth * MODE_TEXT_WIDTH_SHARE));", "            float aScale = GradientText.FitScale(mFont, mLines, (int)(mWidth * MODE_TEXT_WIDTH_SHARE));\n            if (mTextScale > 0f)\n            {\n                aScale = System.Math.Min(aScale, mTextScale);\n            }", "Quit: text scale")
replace_once("BWGameSelector.cs", "            ApplyLanguage();\n            mContinueClassic.SetVisible(", "            ApplyLanguage();\n            mContinueClassic.SetVisible(", "Quit: placed on attach")
replace_once("BWGameSelector.cs", "            case BUTTON_HOW_TO_PLAY:\n                mApp.GotoInterfaceState(9);\n                return;", "            case BUTTON_HOW_TO_PLAY:\n                mApp.GotoInterfaceState(9);\n                return;\n            case BUTTON_QUIT:\n                mApp.WantsToExit = true;\n                return;", "Quit: action")
replace_once("BWGameSelector.cs", "            SetupSlide(SLIDE_FROM_RIGHT, 0.5f);", "            PlaceQuit();\n            SetupSlide(SLIDE_FROM_RIGHT, 0.5f);", "Quit: placed before the slide is set up")
replace_once("MenuNavigator.cs", "BWGameSelector.BUTTON_ARCADE, BWGameSelector.BUTTON_HOW_TO_PLAY };", "BWGameSelector.BUTTON_ARCADE, BWGameSelector.BUTTON_HOW_TO_PLAY, BWGameSelector.BUTTON_QUIT };", "Quit: pad focus")
replace_once("Localization.cs", '{ "More Options", "Más opciones" },', '{ "More Options", "Más opciones" },\n            { "Quit", "Salir" },', "Quit: Spanish")
replace_once("Localization.cs", '{ "More Options", "Fler alternativ" },', '{ "More Options", "Fler alternativ" },\n            { "Quit", "Avsluta" },', "Quit: Swedish")
replace_once("Localization.cs", '{ "More Options", "Plus d\'options" },', '{ "More Options", "Plus d\'options" },\n            { "Quit", "Quitter" },', "Quit: French")
replace_once("Localization.cs", '{ "More Options", "Weitere Optionen" },', '{ "More Options", "Weitere Optionen" },\n            { "Quit", "Beenden" },', "Quit: German")
replace_once("Localization.cs", '{ "More Options", "Altre opzioni" },', '{ "More Options", "Altre opzioni" },\n            { "Quit", "Esci" },', "Quit: Italian")
replace_once("Localization.cs", '{ "More Options", "Mais opções" },', '{ "More Options", "Mais opções" },\n            { "Quit", "Sair" },', "Quit: Portuguese")

# --- r22: How to Play controls. Always opens on page 1; Cross = next page (page 9 -> page 1), Square = previous (stays on page 1),
# D-pad / left stick = next/previous too; L/R switch tabs; Circle is the only way back to the main menu.
replace_once("MenuNavigator.cs", "        private const int CMD_BACK = 8;", "        private const int CMD_BACK = 8;\n\n        /// <summary>r22: Square (How to Play only): the previous page.</summary>\n        private const int CMD_SQUARE = 9;\n\n        /// <summary>r22: true while a Circle press is being handled (the only way out of How to Play).</summary>\n        private bool mFromCircle;", "How to Play: Square command, Circle flag")
replace_once("MenuNavigator.cs", "            mPrevKeys = aKeys;\n            foreach (int aCommand in aCommands)", "            if (aPad && Pressed(thePad.Buttons.X, thePrevPad.Buttons.X) && mApp.mInterfaceState == 9)\n            {\n                aCommands.Add(CMD_SQUARE);\n            }\n            mPrevKeys = aKeys;\n            foreach (int aCommand in aCommands)", "How to Play: Square press")
replace_once("MenuNavigator.cs", "            if (theCommand == CMD_BACK)\n            {\n                mApp.BackButtonPress();\n                return;\n            }", "            if (theCommand == CMD_BACK)\n            {\n                mFromCircle = true;\n                mApp.BackButtonPress();\n                mFromCircle = false;\n                return;\n            }", "How to Play: Circle flag set")
replace_once("MenuNavigator.cs", "            case 3:\n            case 4:\n            case 8:\n            case 9:\n                GoToPlayMenu();\n                return true;", "            case 9:\n                // How to Play: Circle and Select go back\n                GoToPlayMenu();\n                return true;\n            case 3:\n            case 4:\n            case 8:\n                GoToPlayMenu();\n                return true;", "How to Play: Circle only")
replace_once("MenuNavigator.cs", """            HelpWidget aHelp = ((HelpWidget)mApp.mScreens[BookWormApp.SCREEN_HELP]);
            if (theCommand == CMD_UP || theCommand == CMD_DOWN)
            {
                aHelp?.TurnPage(theCommand == CMD_UP ? -1 : 1);
                return;
            }
            TabCommand(theCommand, true);""", """            HelpWidget aHelp = ((HelpWidget)mApp.mScreens[BookWormApp.SCREEN_HELP]);
            if (theCommand == CMD_PREV_TAB || theCommand == CMD_NEXT_TAB)
            {
                TabCommand(theCommand, false);
                return;
            }
            if (aHelp == null)
            {
                return;
            }
            // r22: Cross and the D-pad / stick (right, down) go on, wrapping from page 9 to 1; Square and the D-pad / stick (left, up) go back.
            if (theCommand == CMD_ACCEPT || theCommand == CMD_RIGHT)
            {
                aHelp.NextPage();
            }
            else if (theCommand == CMD_SQUARE || theCommand == CMD_LEFT)
            {
                aHelp.TurnPage(-1);
            }""", "How to Play: commands")
replace_once("HelpWidget.cs", "        /// <summary>Port addition (keyboard/controller): turns theDelta pages, as a swipe would.</summary>", """        /// <summary>r22: the next page; from the last, the first.</summary>
        public void NextPage()
        {
            int aPage = mScroll.GetPageHorizontal() + 1;
            if (aPage >= PAGE_COUNT)
            {
                aPage = 0;
            }
            mScroll.SetPageHorizontal(aPage, true);
            mPageControl.SetCurrentPage(mScroll.GetPageHorizontal());
            mApp.mWordBalloon.Hide();
        }

        /// <summary>Port addition (keyboard/controller): turns theDelta pages, as a swipe would.</summary>""", "How to Play: next page with wrap")
replace_once("HelpWidget.cs", "            mFrame.Resize(0, 0, mWidth, mHeight);\n            SetupSlide(SLIDE_FROM_TOP, 0.5f);", "            mFrame.Resize(0, 0, mWidth, mHeight);\n            // r22: every visit starts on page 1\n            mPage = 0;\n            mScroll.SetPageHorizontal(0, false);\n            mPageControl.SetCurrentPage(0);\n            SetupSlide(SLIDE_FROM_TOP, 0.5f);", "How to Play: starts on page 1")

# --- r23: How to Play: pages 1, 2, 4 and 5 name the Vita's buttons (with the button icons in Lex's balloon); the pad moves pages with left/right only
replace_once("HelpWidget.cs", "\"Select adjacent letter tiles to spell words!\"", "\"Use {Cross} to select letter tiles and spell words! {Circle} or {Triangle} deselects either one or all letters.\"", "How to Play text 1")
replace_once("HelpWidget.cs", "\"Tap the word bubble or the last letter tile to submit your word!\"", "\"Tap the word bubble or the last letter tile to submit your word! You can also press R or {Square}.\"", "How to Play text 2")
replace_once("HelpWidget.cs", "\"Shake your device to scramble all of your tiles!\"", "\"Press L or shake the PlayStation Vita system to scramble all of your letter tiles!\"", "How to Play text 4")
replace_once("HelpWidget.cs", "\"Turn your device to see the Bonus Book List! Can you spell them all?\"", "\"Press Start to see the Bonus Book list! Press Select from the letter board to quit.\"", "How to Play text 5")
replace_once("Localization.cs", '{ "Select adjacent letter tiles to spell words!", "Haz clic en las letras para formar palabras." },', '{ "Select adjacent letter tiles to spell words!", "Haz clic en las letras para formar palabras." },\n            { "Use {Cross} to select letter tiles and spell words! {Circle} or {Triangle} deselects either one or all letters.", "¡Usa {Cross} para seleccionar fichas y formar palabras! {Circle} o {Triangle} quita una letra o todas." },\n            { "Tap the word bubble or the last letter tile to submit your word! You can also press R or {Square}.", "¡Toca la burbuja de la palabra o la última ficha para enviar tu palabra! También puedes pulsar R o {Square}." },\n            { "Press L or shake the PlayStation Vita system to scramble all of your letter tiles!", "¡Pulsa L o agita la consola PlayStation Vita para mezclar todas tus fichas de letras!" },\n            { "Press Start to see the Bonus Book list! Press Select from the letter board to quit.", "¡Pulsa Start para ver la lista de libros de bonificación! Pulsa Select desde el tablero de letras para salir." },', "How to Play texts: Spanish")
replace_once("Localization.cs", '{ "Select adjacent letter tiles to spell words!", "Länka samman intilliggande bokstäver till ord!" },', '{ "Select adjacent letter tiles to spell words!", "Länka samman intilliggande bokstäver till ord!" },\n            { "Use {Cross} to select letter tiles and spell words! {Circle} or {Triangle} deselects either one or all letters.", "Använd {Cross} för att välja bokstäver och bilda ord! {Circle} eller {Triangle} avmarkerar en eller alla bokstäver." },\n            { "Tap the word bubble or the last letter tile to submit your word! You can also press R or {Square}.", "Tryck på ordbubblan eller den sista bokstaven för att skicka in ordet! Du kan också trycka på R eller {Square}." },\n            { "Press L or shake the PlayStation Vita system to scramble all of your letter tiles!", "Tryck på L eller skaka PlayStation Vita-systemet för att blanda om alla brickor!" },\n            { "Press Start to see the Bonus Book list! Press Select from the letter board to quit.", "Tryck på Start för att se bonusbokslistan! Tryck på Select från bokstavsplanen för att avsluta." },', "How to Play texts: Swedish")
replace_once("Localization.cs", '{ "Select adjacent letter tiles to spell words!", "Associez des lettres voisines pour former des mots !" },', '{ "Select adjacent letter tiles to spell words!", "Associez des lettres voisines pour former des mots !" },\n            { "Use {Cross} to select letter tiles and spell words! {Circle} or {Triangle} deselects either one or all letters.", "Utilisez {Cross} pour sélectionner des lettres et former des mots ! {Circle} ou {Triangle} désélectionne une lettre ou toutes." },\n            { "Tap the word bubble or the last letter tile to submit your word! You can also press R or {Square}.", "Touchez la bulle du mot ou la dernière lettre pour valider votre mot ! Vous pouvez aussi appuyer sur R ou {Square}." },\n            { "Press L or shake the PlayStation Vita system to scramble all of your letter tiles!", "Appuyez sur L ou secouez la PlayStation Vita pour mélanger toutes vos lettres !" },\n            { "Press Start to see the Bonus Book list! Press Select from the letter board to quit.", "Appuyez sur Start pour voir la liste des livres bonus ! Appuyez sur Select depuis la grille de lettres pour quitter." },', "How to Play texts: French")
replace_once("Localization.cs", '{ "Select adjacent letter tiles to spell words!", "Verbinde benachbarte Buchstaben zu Wörtern!" },', '{ "Select adjacent letter tiles to spell words!", "Verbinde benachbarte Buchstaben zu Wörtern!" },\n            { "Use {Cross} to select letter tiles and spell words! {Circle} or {Triangle} deselects either one or all letters.", "Wähle mit {Cross} Buchstaben aus und bilde Wörter! {Circle} oder {Triangle} entfernt einen oder alle Buchstaben." },\n            { "Tap the word bubble or the last letter tile to submit your word! You can also press R or {Square}.", "Tippe auf die Wortblase oder den letzten Buchstaben, um dein Wort abzugeben! Du kannst auch R oder {Square} drücken." },\n            { "Press L or shake the PlayStation Vita system to scramble all of your letter tiles!", "Drücke L oder schüttle das PlayStation Vita System, um alle Buchstaben zu mischen!" },\n            { "Press Start to see the Bonus Book list! Press Select from the letter board to quit.", "Drücke Start, um die Bonusbuchliste zu sehen! Drücke Select im Buchstabenfeld, um zu beenden." },', "How to Play texts: German")
replace_once("Localization.cs", '{ "Select adjacent letter tiles to spell words!", "Collega le lettere vicine per formare parole!" },', '{ "Select adjacent letter tiles to spell words!", "Collega le lettere vicine per formare parole!" },\n            { "Use {Cross} to select letter tiles and spell words! {Circle} or {Triangle} deselects either one or all letters.", "Usa {Cross} per selezionare le lettere e comporre parole! {Circle} o {Triangle} deseleziona una o tutte le lettere." },\n            { "Tap the word bubble or the last letter tile to submit your word! You can also press R or {Square}.", "Tocca il fumetto della parola o l\'ultima lettera per inviare la parola! Puoi anche premere R o {Square}." },\n            { "Press L or shake the PlayStation Vita system to scramble all of your letter tiles!", "Premi L o scuoti il sistema PlayStation Vita per mescolare tutte le lettere!" },\n            { "Press Start to see the Bonus Book list! Press Select from the letter board to quit.", "Premi Start per vedere l\'elenco dei libri bonus! Premi Select dalla tavola delle lettere per uscire." },', "How to Play texts: Italian")
replace_once("Localization.cs", '{ "Select adjacent letter tiles to spell words!", "Selecione letras vizinhas para formar palavras!" },', '{ "Select adjacent letter tiles to spell words!", "Selecione letras vizinhas para formar palavras!" },\n            { "Use {Cross} to select letter tiles and spell words! {Circle} or {Triangle} deselects either one or all letters.", "Use {Cross} para selecionar letras e formar palavras! {Circle} ou {Triangle} desmarca uma ou todas as letras." },\n            { "Tap the word bubble or the last letter tile to submit your word! You can also press R or {Square}.", "Toque no balão da palavra ou na última letra para enviar sua palavra! Você também pode pressionar R ou {Square}." },\n            { "Press L or shake the PlayStation Vita system to scramble all of your letter tiles!", "Pressione L ou agite o sistema PlayStation Vita para embaralhar todas as letras!" },\n            { "Press Start to see the Bonus Book list! Press Select from the letter board to quit.", "Pressione Start para ver a lista de livros bônus! Pressione Select no tabuleiro de letras para sair." },', "How to Play texts: Portuguese")
# FancyTextWidget: {Cross}-style tokens in a text draw the button's icon inline (PSButtons), and wrap like a word
replace_once("FancyTextWidget.cs", "            public string mText = \"\"; // 0x24\n", "            public string mText = \"\"; // 0x24\n\n            /// <summary>r23: a PSButtons name when this chunk is a button icon (mText empty).</summary>\n            public string mIcon;\n", "Fancy text: icon chunks")
replace_once("FancyTextWidget.cs", "        public void AddText(string theText, int theLineSpacing)\n        {\n            int aFirst = mChunks.Count;", """        public void AddText(string theText, int theLineSpacing)
        {
            if (theText.IndexOf('{') < 0)
            {
                AddPlainText(theText, theLineSpacing);
                return;
            }
            // r23: {Name} tokens of PSButtons become icons between runs of ordinary text
            int aStart = 0;
            while (aStart < theText.Length)
            {
                int anOpen = theText.IndexOf('{', aStart);
                if (anOpen < 0)
                {
                    AddPlainText(theText.Substring(aStart), theLineSpacing);
                    return;
                }
                int aClose = theText.IndexOf('}', anOpen);
                string aName = aClose > anOpen ? theText.Substring(anOpen + 1, aClose - anOpen - 1) : "";
                if (!PSButtons.IsName(aName))
                {
                    AddPlainText(theText.Substring(aStart, anOpen + 1 - aStart), theLineSpacing);
                    aStart = anOpen + 1;
                    continue;
                }
                if (anOpen > aStart)
                {
                    AddPlainText(theText.Substring(aStart, anOpen - aStart), theLineSpacing);
                }
                if (PSButtons.EnsureLoaded())
                {
                    AddIcon(aName, theLineSpacing);
                }
                else
                {
                    AddPlainText(aName, theLineSpacing);
                }
                aStart = aClose + 1;
            }
        }

        /// <summary>r23: a button icon on the current line (as tall as the text is high), wrapped to the next line when it doesn't fit.</summary>
        private void AddIcon(string theName, int theLineSpacing)
        {
            int aSize = (int)(mFont.GetAscent() * 1.25f);
            if (mLineWidth > 0 && mLineWidth + aSize > mWidth / mColumns)
            {
                NewLine(theLineSpacing);
            }
            Chunk aChunk = new Chunk();
            aChunk.mWidth = aSize;
            aChunk.mHeight = mFont.GetHeight();
            aChunk.mFont = mFont;
            aChunk.mColor = mColor;
            aChunk.mText = "";
            aChunk.mIcon = theName;
            mChunks.Add(aChunk);
            mLineWidth += aSize;
            mBaseline = System.Math.Max(mBaseline, mFont.GetAscent() + mLineY);
        }

        private void AddPlainText(string theText, int theLineSpacing)
        {
            int aFirst = mChunks.Count;""", "Fancy text: tokens in AddText")
replace_once("FancyTextWidget.cs", "            foreach (Chunk aChunk in mChunks)\n            {\n                g.SetFont(aChunk.mFont);", """            foreach (Chunk aChunk in mChunks)
            {
                if (aChunk.mIcon != null)
                {
                    bool aColorize = g.GetColorizeImages();
                    PSButtons.DrawButton(g, aChunk.mIcon, aChunk.mX + aChunk.mWidth / 2, aChunk.mY + (int)(aChunk.mFont.GetAscent() * 0.62f), aChunk.mWidth);
                    g.SetColorizeImages(aColorize);
                    continue;
                }
                g.SetFont(aChunk.mFont);""", "Fancy text: draw icons")
# the page shown and its text can no longer disagree: a no-animation move ends any scroll still under way, and the text follows the page
replace_once("ScrollWidget.cs", "            mScrollOffset = offset;\n            mScrollVelocity = CGMaths.CGPointMake(0f, 0f);", "            mSeekScrollTarget = false;\n            mScrollOffset = offset;\n            mScrollVelocity = CGMaths.CGPointMake(0f, 0f);", "Scroll: a move without animation ends the seek")
replace_once("HelpWidget.cs", "            SayPageText();\n            mApp.mWordBalloon.SetListener(0, this);", "            mPage = mScroll.GetPageHorizontal();\n            SayPageText();\n            mApp.mWordBalloon.SetListener(0, this);", "How to Play: the text follows the page shown")

# --- r24: How to Play (header, pages box and dots) 10 px lower
replace_once("HelpWidget.cs", "            Resize(mApp.mScreenPos.RectAt(0x1e0));\n            mFrame.Resize(0, 0, mWidth, mHeight);", "            TRect aHelpRect = mApp.mScreenPos.RectAt(0x1e0);\n            aHelpRect.mY += 10;\n            Resize(aHelpRect);\n            mFrame.Resize(0, 0, mWidth, mHeight);", "How to Play: 10 px lower")

# --- r25: hint rewrites (stuck hint names L; first-game hint names the Cross button)
replace_once("Board.cs", 'SexyAppBase.Loc("If you\'re really stuck, tap me or try shaking things up!")', 'SexyAppBase.Loc("Feeling stuck? Press L, tap me or shake the system to scramble!")', "Stuck hint text")
replace_once("Board.cs", 'new[] { "How to Play", "Link letters together to make words. Longer words are worth more points!" },', 'new[] { "How to Play", "Link letters together to make words. Longer words are worth more points!\\n\\nPress {Cross} to select tiles." },', "First-game hint text")
_STUCK = {
    "ES": ("¿Te sientes atascado? ¡Pulsa L, tócame o agita la consola para mezclar!", "Junta las letras para formar palabras. ¡Las palabras más largas valen más puntos!", "Pulsa {Cross} para seleccionar fichas."),
    "SV": ("Känner du dig fast? Tryck på L, tryck på mig eller skaka systemet för att blanda!", "Länka samman bokstäver för att bilda ord. Långa ord är värda mer!", "Tryck på {Cross} för att välja brickor."),
    "FR": ("Vous êtes bloqué ? Appuyez sur L, touchez-moi ou secouez la console pour mélanger !", "Associez des lettres pour former des mots. Les mots longs valent plus de points !", "Appuyez sur {Cross} pour sélectionner les tuiles."),
    "DE": ("Hängst du fest? Drücke L, tipp mich an oder schüttle das System zum Mischen!", "Verbinde Buchstaben, um Wörter zu bilden. Längere Wörter sind mehr Punkte wert!", "Drücke {Cross}, um Buchstaben auszuwählen."),
    "IT": ("Ti senti bloccato? Premi L, toccami o scuoti il sistema per rimescolare!", "Collega le lettere per formare parole di senso compiuto. Le parole lunghe valgono più punti!", "Premi {Cross} per selezionare le tessere."),
    "PT": ("Sente-se empacado? Pressione L, toque em mim ou sacuda o sistema para embaralhar!", "Ligue as letras para formar palavras. Palavras mais longas valem mais pontos!", "Pressione {Cross} para selecionar as peças."),
}
_STUCK_OLD = {
    "ES": "Si de verdad estás atascado, ¡tócame o agita el dispositivo!",
    "SV": "Om du verkligen har kört fast, tryck på mig eller skaka enheten!",
    "FR": "Si vous êtes vraiment bloqué, touchez-moi ou secouez l\'appareil !",
    "DE": "Wenn du wirklich feststeckst, tipp mich an oder schüttle das Gerät!",
    "IT": "Se sei proprio bloccato, toccami o prova a scuotere il dispositivo!",
    "PT": "Se estiver mesmo empacado, toque em mim ou sacuda o aparelho!",
}
for _lang in ("ES", "SV", "FR", "DE", "IT", "PT"):
    _stuck, _hint_old, _hint_add = _STUCK[_lang]
    _old = '{ "If you\'re really stuck, tap me or try shaking things up!", "' + _STUCK_OLD[_lang] + '" },'
    replace_once("Localization.cs", _old, '{ "Feeling stuck? Press L, tap me or shake the system to scramble!", "' + _stuck + '" },\n            ' + _old, "Stuck hint translation " + _lang)
    _old2 = '{ "Link letters together to make words. Longer words are worth more points!",\n                "' + _hint_old + '" },'
    replace_once("Localization.cs", _old2, '{ "Link letters together to make words. Longer words are worth more points!\\n\\nPress {Cross} to select tiles.",\n                "' + _hint_old + '\\n\\n' + _hint_add + '" },\n            ' + _old2, "First-game hint translation " + _lang)

# --- r25 (2): submit hints (Submit Your Word, Submit with Buttons, Submit by Dragging), dragging off by default, How to Play polish
replace_once("Board.cs", 'new[] { "Submit Button", "You may also submit selected words by clicking on the SUBMIT button." },', 'new[] { "Submit Your Word", "Tap the word bubble or the last letter tile to submit your word!" },', "Hint 5 text")
replace_once("Board.cs", 'new[] { "Submit by Dragging", "You may also submit words by clicking the left mouse button and dragging to select tiles.\\n\\nRelease the mouse button to submit the word." },', 'new[] { "Submit by Dragging", "Drag your finger across the tiles, then lift to submit the word." },', "Hint 7 text")
replace_once("Board.cs", 'new[] { "Submit by Keyboard", "You may also submit selected words by pressing the ENTER key on the keyboard." },', 'new[] { "Submit with Buttons", "You can also press R or {Square} to submit your word." },', "Hint 8 text")
replace_once("Board.cs", "        public const int HINT_FIRE_ALERT = 10;\n", "        public const int HINT_FIRE_ALERT = 10;\n\n        public const int HINT_SUBMIT_WORD = 5;\n\n        public const int HINT_SUBMIT_DRAG = 7;\n\n        public const int HINT_SUBMIT_BUTTONS = 8;\n", "Hint kinds")
replace_once("Board.cs", "            string[] aHint = HINTS[theKind];\n", "            // Port: the submit hints are given once (remembered across launches), with hints on; \"Submit Your Word\"\n            // only while a valid word is still selected.\n            int aSeen = theKind == HINT_SUBMIT_WORD ? BookWormApp.HINT_SUBMIT_WORD : theKind == HINT_SUBMIT_BUTTONS ? BookWormApp.HINT_SUBMIT_BUTTONS : -1;\n            if (aSeen >= 0)\n            {\n                if (!mApp.mShowHints || mApp.mHintsSeen[aSeen] || (theKind == HINT_SUBMIT_WORD && (mSelection.Count == 0 || !mWordScore.mValid)))\n                {\n                    return;\n                }\n                mApp.mHintsSeen[aSeen] = true;\n                mApp.SaveSettings();\n            }\n            string[] aHint = HINTS[theKind];\n", "ShowHint: once-only submit hints")
replace_once("Board.cs", "                mApp.mWordBalloon.PulseWord();\n                mGlowPulse.Resize(", "                mApp.mWordBalloon.PulseWord();\n                if (mApp.mShowHints && !mApp.mHintsSeen[BookWormApp.HINT_SUBMIT_WORD] && mHintTimer == 0 && mWordScore.mWord.Length >= 3)\n                {\n                    mHintTimer = 0x50;\n                    mHintKind = HINT_SUBMIT_WORD;\n                }\n                mGlowPulse.Resize(", "Submit Your Word trigger")
replace_once("Board.cs", "            mLevelStats.AddWord(mWordScore);\n            mGameStats.AddWord(mWordScore);\n", "            mLevelStats.AddWord(mWordScore);\n            mGameStats.AddWord(mWordScore);\n            mApp.CountSubmittedWord();\n            if (mApp.mShowHints && mApp.mWordsSubmitted >= 10 && !mApp.mHintsSeen[BookWormApp.HINT_SUBMIT_BUTTONS] && mHintTimer == 0)\n            {\n                mHintTimer = 0x50;\n                mHintKind = HINT_SUBMIT_BUTTONS;\n            }\n", "Submit with Buttons trigger (10 words)")
replace_once("BookWormApp.cs", "        public bool[] mHintsSeen = new bool[4];\n", "        public bool[] mHintsSeen = new bool[7];\n\n        /// <summary>Port: the submit hints' seen flags (kept across launches).</summary>\n        public const int HINT_SUBMIT_WORD = 4;\n\n        public const int HINT_SUBMIT_BUTTONS = 5;\n\n        public const int HINT_SUBMIT_DRAG = 6;\n\n        /// <summary>Port: words submitted so far (counted up to 10, kept across launches) for the \"Submit with Buttons\" hint.</summary>\n        public int mWordsSubmitted;\n\n        public void CountSubmittedWord()\n        {\n            if (mWordsSubmitted < 10)\n            {\n                mWordsSubmitted++;\n                RegistryWriteInteger(\"WordsSubmitted\", mWordsSubmitted);\n            }\n        }\n\n        /// <summary>Port: dialog id of the \"Submit by Dragging\" hint shown from the options.</summary>\n        public const int DIALOG_DRAG_HINT = 0x7551;\n\n        /// <summary>Port: the first time Submit by Dragging is switched on (hints on), its hint opens.</summary>\n        public void ShowDragHint()\n        {\n            if (!mShowHints || mHintsSeen[HINT_SUBMIT_DRAG])\n            {\n                return;\n            }\n            mHintsSeen[HINT_SUBMIT_DRAG] = true;\n            SaveSettings();\n            Alert anAlert = new Alert(DIALOG_DRAG_HINT, this, this);\n            anAlert.SetTitle(Loc(\"Submit by Dragging\"));\n            anAlert.SetMessage(Loc(\"Drag your finger across the tiles, then lift to submit the word.\"));\n            anAlert.AddGreenButton(Board.DIALOG_DISABLE_HINTS, Loc(\"Disable Hints\"));\n            anAlert.AddRedButton(Board.DIALOG_CONTINUE, Loc(\"Continue\"));\n            anAlert.Show();\n        }\n", "Submit hint flags, word counter, drag hint")
replace_once("BookWormApp.cs", "            RegistryWriteBoolean(\"SubmitByDragging\", mSubmitByDragging);\n", "            RegistryWriteBoolean(\"SubmitByDragging\", mSubmitByDragging);\n            RegistryWriteBoolean(\"SubmitByDraggingChosen\", mSubmitByDraggingChosen);\n            RegistryWriteBoolean(\"HintSeenSubmitWord\", mHintsSeen[HINT_SUBMIT_WORD]);\n            RegistryWriteBoolean(\"HintSeenSubmitButtons\", mHintsSeen[HINT_SUBMIT_BUTTONS]);\n            RegistryWriteBoolean(\"HintSeenSubmitDrag\", mHintsSeen[HINT_SUBMIT_DRAG]);\n", "SaveSettings: submit hints")
replace_once("BookWormApp.cs", "        public bool mSubmitByDragging = !Main.IsMobile;\n", "        public bool mSubmitByDragging = false;\n\n        /// <summary>Port: the player has switched Submit by Dragging themselves (only then is the saved value used; it is off otherwise).</summary>\n        public bool mSubmitByDraggingChosen;\n", "Submit by Dragging off by default")
replace_once("BookWormApp.cs", "            RegistryReadBoolean(\"SubmitByDragging\", ref mSubmitByDragging);\n", "            RegistryReadBoolean(\"SubmitByDraggingChosen\", ref mSubmitByDraggingChosen);\n            mSubmitByDragging = false;\n            bool aSeenFlag;\n            if (mSubmitByDraggingChosen)\n            {\n                RegistryReadBoolean(\"SubmitByDragging\", ref mSubmitByDragging);\n            }\n            aSeenFlag = false;\n            RegistryReadBoolean(\"HintSeenSubmitWord\", ref aSeenFlag);\n            mHintsSeen[HINT_SUBMIT_WORD] = aSeenFlag;\n            aSeenFlag = false;\n            RegistryReadBoolean(\"HintSeenSubmitButtons\", ref aSeenFlag);\n            mHintsSeen[HINT_SUBMIT_BUTTONS] = aSeenFlag;\n            aSeenFlag = false;\n            RegistryReadBoolean(\"HintSeenSubmitDrag\", ref aSeenFlag);\n            mHintsSeen[HINT_SUBMIT_DRAG] = aSeenFlag;\n            RegistryReadInteger(\"WordsSubmitted\", ref mWordsSubmitted);\n", "LoadSettings: dragging default, submit hints")
replace_once("BookWormApp.cs", "            if (theDialogId == DIALOG_UPDATE_AVAILABLE)\n", "            if (theDialogId == DIALOG_DRAG_HINT)\n            {\n                if (theButtonId == Board.DIALOG_DISABLE_HINTS)\n                {\n                    mShowHints = false;\n                    SaveSettings();\n                    ((OptionsDialog)mScreens[SCREEN_OPTIONS]).mHintsSwitch.SetOn(false, false);\n                }\n                return;\n            }\n            if (theDialogId == DIALOG_UPDATE_AVAILABLE)\n", "Drag hint dialog result")
replace_once("OptionsDialog.cs", "                mApp.mSubmitByDragging = theOn;\n", "                mApp.mSubmitByDragging = theOn;\n                mApp.mSubmitByDraggingChosen = true;\n                mApp.SaveSettings();\n                if (theOn)\n                {\n                    mApp.ShowDragHint();\n                }\n", "Options: dragging switch remembers the choice, first time opens its hint")
HELP_KEYS = {
    "p5": ("Press Start to see the Bonus Book list! Press Select from the letter board to quit.", "Press Start to see the Bonus Book list!\\nPress Select from the letter board to quit."),
    "p7": ("Update (n): The act or an instance of bringing something up to date. Now with 64-bit support!", "Update (n):\\nThe act or an instance of bringing something up to date."),
    "p8": ("Original (adj): Preceding all others in time; first. There\'s nothing quite like Bookworm!", "Original (adj): Preceding all others in time; first. There\'s only one Bookworm!"),
}
for _k, (_o, _n) in HELP_KEYS.items():
    replace_once("HelpWidget.cs", '"' + _o + '",', '"' + _n + '",', "How to Play text " + _k)
_L = {
 "ES": dict(
   p5=("¡Pulsa Start para ver la lista de libros de bonificación! Pulsa Select desde el tablero de letras para salir.", "¡Pulsa Start para ver la lista de libros de bonificación!\\nPulsa Select desde el tablero de letras para salir."),
   p7=("Actualizar (f.): Acción y efecto de poner algo al día. ¡Por fín en móviles modernos!", "Actualizar (f.):\\nAcción y efecto de poner algo al día."),
   p8=("¡No hay nada como Bookworm!", "¡Solo hay un Bookworm!"),
   hints=("Enviar tu palabra", "¡Toca la burbuja de la palabra o la última ficha para enviar tu palabra!", "Enviar con botones", "También puedes pulsar R o {Square} para enviar tu palabra.", "Arrastra el dedo por las fichas y levántalo para enviar la palabra.")),
 "SV": dict(
   p5=("Tryck på Start för att se bonusbokslistan! Tryck på Select från bokstavsplanen för att avsluta.", "Tryck på Start för att se bonusbokslistan!\\nTryck på Select från bokstavsplanen för att avsluta."),
   p7=("Uppdatering (subst.): Att göra något aktuellt. Äntligen på moderna enheter!", "Uppdatering (subst.):\\nAtt göra något aktuellt."),
   p8=("Det finns inget som Bookworm!", "Det finns bara en Bookworm!"),
   hints=("Skicka ditt ord", "Tryck på ordbubblan eller den sista bokstaven för att skicka in ordet!", "Skicka med knappar", "Du kan också trycka på R eller {Square} för att skicka in ordet.", "Dra fingret över brickorna och lyft det för att skicka in ordet.")),
 "FR": dict(
   p5=("Appuyez sur Start pour voir la liste des livres bonus ! Appuyez sur Select depuis la grille de lettres pour quitter.", "Appuyez sur Start pour voir la liste des livres bonus !\\nAppuyez sur Select depuis la grille de lettres pour quitter."),
   p7=("Mise à jour (n. f.) : Action de mettre quelque chose à jour. Enfin sur les appareils modernes !", "Mise à jour (n. f.) :\\nAction de mettre quelque chose à jour."),
   p8=("Rien ne vaut Bookworm !", "Il n\'y a qu\'un seul Bookworm !"),
   hints=("Soumettre votre mot", "Touchez la bulle du mot ou la dernière tuile pour soumettre votre mot !", "Soumettre avec les boutons", "Vous pouvez aussi appuyer sur R ou {Square} pour soumettre votre mot.", "Faites glisser votre doigt sur les tuiles, puis relevez-le pour soumettre le mot.")),
 "DE": dict(
   p5=("Drücke Start, um die Bonusbuchliste zu sehen! Drücke Select im Buchstabenfeld, um zu beenden.", "Drücke Start, um die Bonusbuchliste zu sehen!\\nDrücke Select im Buchstabenfeld, um zu beenden."),
   p7=("Update (n.): Das Aktualisieren von etwas. Endlich auf modernen Geräten!", "Update (n.):\\nDas Aktualisieren von etwas."),
   p8=("Nichts geht über Bookworm!", "Es gibt nur einen Bookworm!"),
   hints=("Wort einreichen", "Tippe auf die Wortblase oder den letzten Buchstaben, um dein Wort einzureichen!", "Mit Tasten einreichen", "Du kannst auch R oder {Square} drücken, um dein Wort einzureichen.", "Zieh den Finger über die Buchstaben und heb ihn an, um das Wort einzureichen.")),
 "IT": dict(
   p5=("Premi Start per vedere l\'elenco dei libri bonus! Premi Select dalla tavola delle lettere per uscire.", "Premi Start per vedere l\'elenco dei libri bonus!\\nPremi Select dalla tavola delle lettere per uscire."),
   p7=("Aggiornamento (s. m.): L\'atto di rendere attuale qualcosa. Finalmente sui dispositivi moderni!", "Aggiornamento (s. m.):\\nL\'atto di rendere attuale qualcosa."),
   p8=("Non c\'è niente come Bookworm!", "C\'è un solo Bookworm!"),
   hints=("Invia la parola", "Tocca il fumetto della parola o l\'ultima tessera per inviare la tua parola!", "Invia con i pulsanti", "Puoi anche premere R o {Square} per inviare la tua parola.", "Trascina il dito sulle tessere, poi sollevalo per inviare la parola.")),
 "PT": dict(
   p5=("Pressione Start para ver a lista de livros bônus! Pressione Select no tabuleiro de letras para sair.", "Pressione Start para ver a lista de livros bônus!\\nPressione Select no tabuleiro de letras para sair."),
   p7=("Atualização (s. f.): Ato de deixar algo em dia. Agora nos aparelhos modernos!", "Atualização (s. f.):\\nAto de deixar algo em dia."),
   p8=("Nada se compara a Bookworm!", "Só existe um Bookworm!"),
   hints=("Enviar sua palavra", "Toque no balão da palavra ou na última peça para enviar sua palavra!", "Enviar com botões", "Você também pode pressionar R ou {Square} para enviar sua palavra.", "Arraste o dedo pelas peças e levante-o para enviar a palavra.")),
}
_KEY5 = "Press Start to see the Bonus Book list! Press Select from the letter board to quit."
_KEY7 = "Update (n): The act or an instance of bringing something up to date. Now with 64-bit support!"
_KEY8 = "Original (adj): Preceding all others in time; first. There\'s nothing quite like Bookworm!"
for _lang, _d in _L.items():
    _t5o, _t5n = _d["p5"]
    _hs = _d["hints"]
    replace_once("Localization.cs", '{ "' + _KEY5 + '", "' + _t5o + '" },', '{ "Press Start to see the Bonus Book list!\\nPress Select from the letter board to quit.", "' + _t5n + '" },\n            { "Submit Your Word", "' + _hs[0] + '" },\n            { "Submit with Buttons", "' + _hs[2] + '" },\n            { "You can also press R or {Square} to submit your word.", "' + _hs[3] + '" },\n            { "Drag your finger across the tiles, then lift to submit the word.", "' + _hs[4] + '" },', "Help 5 + submit hints " + _lang)
    _t7o, _t7n = _d["p7"]
    replace_once("Localization.cs", '{ "' + _KEY7 + '",\n                "' + _t7o + '" },', '{ "Update (n):\\nThe act or an instance of bringing something up to date.",\n                "' + _t7n + '" },', "Help 7 " + _lang)
    _t8o, _t8n = _d["p8"]
    _full8 = {"ES": "Original (adj.): Que precede a todos los demás en el tiempo; primero. ", "SV": "Original (adj.): Som föregår alla andra i tiden; först. ", "FR": "Original (adj.) : Qui précède tous les autres dans le temps ; premier. ", "DE": "Original (Adj.): Allem anderen zeitlich vorausgehend; das Erste. ", "IT": "Originale (agg.): Che precede tutti gli altri nel tempo; primo. ", "PT": "Original (adj.): Que vem antes de todos os outros; primeiro. "}[_lang]
    replace_once("Localization.cs", '{ "' + _KEY8 + '",\n                "' + _full8 + _t8o + '" },', '{ "Original (adj): Preceding all others in time; first. There\'s only one Bookworm!",\n                "' + _full8 + _t8n + '" },', "Help 8 " + _lang)

# --- r25 (3): the soft shadow left of the Quit book (the art's book-side shadow, untinted), so it has none of the lit gap under the purple book's fade
replace_once("BWGameSelector.cs", "            if (mQuitBookH > 0)\n            {\n                g.SetColorizeImages(true);", "            if (mQuitBookH > 0)\n            {\n                g.SetColorizeImages(true);\n                int aShadowW = mImage.mWidth * 184 / 1184;\n                int aRamp = System.Math.Max(2, mImage.mHeight - mQuitBookY);\n                for (int aRow = 0; aRow < mQuitBookH; aRow += 2)\n                {\n                    int aSliceH = System.Math.Min(2, mQuitBookH - aRow);\n                    int aSliceAlpha = System.Math.Min(255, 255 * aRow / aRamp);\n                    if (aSliceAlpha <= 0)\n                    {\n                        continue;\n                    }\n                    g.SetColor(new Color(255, 255, 255, aSliceAlpha));\n                    g.DrawImage(mImage, new TRect(0, mQuitBookY + aRow, aShadowW, aSliceH), new TRect(0, mQuitSrcY + aRow, aShadowW, aSliceH));\n                }\n", "Quit book's left shadow")
# --- r27: hint fixes, How to Play speech fix
# "Submit Your Word": the first valid 3+ letter word queues it; if the player has since lengthened the selection into a non-word it waits (instead of dropping it) until a valid word is selected and the finger is up
replace_once("Board.cs", "                if (!mApp.mShowHints || mApp.mHintsSeen[aSeen] || (theKind == HINT_SUBMIT_WORD && (mSelection.Count == 0 || !mWordScore.mValid)))\n                {\n                    return;\n                }\n", "                if (!mApp.mShowHints || mApp.mHintsSeen[aSeen] || (theKind == HINT_SUBMIT_WORD && mSelection.Count == 0))\n                {\n                    return;\n                }\n                if (theKind == HINT_SUBMIT_WORD && !mWordScore.mValid)\n                {\n                    mHintTimer = 0x14;\n                    mHintKind = HINT_SUBMIT_WORD;\n                    return;\n                }\n", "Submit Your Word waits for a valid word")
# switching Show Hints on again starts every hint over
replace_once("OptionsDialog.cs", "                    int aCount = mHintsOnCount++;\n                    if (aCount == 0)\n                    {\n                        System.Array.Clear(mApp.mHintsSeen);\n                    }\n                    else if (mHintsOnCount == 2)\n                    {\n                        mApp.mHintTutorialShown = false;\n                        mApp.mHintTutorialStep2 = 0;\n                    }\n                }\n                mApp.mShowHints = theOn;\n", "                    mHintsOnCount++;\n                    // Port: every time hints are switched on, all of them start over\n                    System.Array.Clear(mApp.mHintsSeen);\n                    mApp.mHintTutorialShown = false;\n                    mApp.mHintTutorialStep2 = 0;\n                }\n                mApp.mShowHints = theOn;\n                mApp.SaveSettings();\n", "Hints switched on again start over")
# intro hint: a game starts with the How to Play hint while no word has been submitted yet (the word history is empty)
replace_once("Board.cs", "        public const int HINT_SUBMIT_BUTTONS = 8;\n", "        public const int HINT_SUBMIT_BUTTONS = 8;\n\n        private bool mIntroHintChecked;\n", "Intro hint flag")
replace_once("Board.cs", "                mApp.mWidgetManager.SetFocus(this);\n                if (mState == STATE_NEW)\n", "                mApp.mWidgetManager.SetFocus(this);\n                if (!mIntroHintChecked)\n                {\n                    mIntroHintChecked = true;\n                    bool aNoWords = true;\n                    for (int aLen = 0; aLen < mApp.mCollectionator.mHistory.Length; aLen++)\n                    {\n                        if (mApp.mCollectionator.mHistory[aLen] != null && mApp.mCollectionator.mHistory[aLen].Count > 0)\n                        {\n                            aNoWords = false;\n                        }\n                    }\n                    if (aNoWords && mApp.mShowHints && mHintTimer == 0)\n                    {\n                        mHintTimer = 0x50;\n                        mHintKind = HINT_HOW_TO_PLAY;\n                    }\n                }\n                if (mState == STATE_NEW)\n", "Intro hint at the start of a game with an empty word history")
# How to Play: the balloon text is said again when the page comes back to the one whose text was hidden (a quick next/previous), and not after the screen is left
replace_once("HelpWidget.cs", "        public int mPage; // 0x118\n", "        public int mPage; // 0x118\n\n        /// <summary>Port: the page whose text is on show (-1 after the balloon was hidden for a page turn).</summary>\n        private int mSpokenPage = -1;\n\n        /// <summary>Port: the screen is in place, so the balloon may speak.</summary>\n        private bool mTextReady;\n", "How to Play: spoken page")
replace_once("HelpWidget.cs", "            if (mInterfaceState != 9)\n            {\n                return;\n            }\n            mPage = mScroll.GetPageHorizontal();\n            SayPageText();\n", "            mTextReady = false;\n            if (mInterfaceState != 9)\n            {\n                return;\n            }\n            mPage = mScroll.GetPageHorizontal();\n            SayPageText();\n            mTextReady = true;\n", "How to Play: text ready")
replace_once("HelpWidget.cs", "        private void SayPageText()\n        {\n", "        private void SayPageText()\n        {\n            mSpokenPage = mPage;\n", "How to Play: remember the spoken page")
replace_once("HelpWidget.cs", "            int aPage = theScrollWidget.GetPageHorizontal();\n            if (aPage == mPage)\n            {\n                return;\n            }\n            mPage = aPage;\n            SayPageText();\n", "            int aPage = theScrollWidget.GetPageHorizontal();\n            if (!mTextReady || mInterfaceState != 9)\n            {\n                mPage = aPage;\n                return;\n            }\n            if (aPage == mPage && aPage == mSpokenPage)\n            {\n                return;\n            }\n            mPage = aPage;\n            SayPageText();\n", "How to Play: speak when the text was hidden")
regex_all("HelpWidget.cs", r"(mPageControl\.SetCurrentPage\(mScroll\.GetPageHorizontal\(\)\);\n\s*)mApp\.mWordBalloon\.Hide\(\);", r"\1mApp.mWordBalloon.Hide();\n            mSpokenPage = -1;", "How to Play: the hidden balloon forgets its page", expect=3)
# --- r28: a language switch drops the old language's cached title images at once (they only filled the GPU: crash dump ed8540a9)
replace_once("GradientText.cs", "        private static void ClearCache()\n", "        public static void ClearCache()\n", "GradientText.ClearCache is public")
replace_once("BookWormApp.cs", "            Console.WriteLine(\"[lang] strings\");\n            Localization.LoadStrings(this);\n", "            Console.WriteLine(\"[lang] strings\");\n            Localization.LoadStrings(this);\n            GradientText.ClearCache();\n", "ChangeLanguage: drop the cached title images")
# r30: the board draws itself into a 640x692 render target (mScaledImage) that was never disposed, so every game start leaked one (18 alive in the log
# of the crash after many game starts: 44 render targets, GPU memory exhausted). Board.Dispose now frees it.
replace_once("Board.cs", "        private MemoryImage mScaledImage;\n", "        private MemoryImage mScaledImage;\n\n        public override void Dispose()\n        {\n            if (mScaledImage != null)\n            {\n                mScaledImage.Dispose();\n                mScaledImage = null;\n            }\n            base.Dispose();\n        }\n", "Board.Dispose frees mScaledImage")

# r31: the runtime has no garbage collector, so every array a Draw method builds is leaked. The arcade soak log (62 minutes, 0.46 MB/min) shows Board.DrawLevelLabel
# (new[] { label }) and Localization.Lines (string.Split) as the growing live sites, about 60 arrays a second. The label/title arrays are now cached and shared
# (they are only read), so a frame allocates nothing for them.
replace_once("GradientText.cs", "    public static class GradientText\n    {\n", "    public static class GradientText\n    {\n        private static readonly System.Collections.Generic.Dictionary<string, string[]> sOneLine = new System.Collections.Generic.Dictionary<string, string[]>();\n\n        /// <summary>Port: a one-line text as the lines array the drawing takes, made once per text (the runtime never frees arrays, and Draw methods ask every frame). Read-only.</summary>\n        public static string[] One(string theText)\n        {\n            if (theText == null)\n            {\n                theText = \"\";\n            }\n            string[] aLines;\n            if (sOneLine.TryGetValue(theText, out aLines))\n            {\n                return aLines;\n            }\n            if (sOneLine.Count > 200)\n            {\n                sOneLine.Clear();\n            }\n            aLines = new string[1];\n            aLines[0] = theText;\n            sOneLine[theText] = aLines;\n            return aLines;\n        }\n\n", "GradientText.One cache")
replace_once("Board.cs", "new[] { theLabel }, aCenterX", "GradientText.One(theLabel), aCenterX", "DrawLevelLabel: cached lines array")
replace_once("BookshelfWidget.cs", "new[] { SexyAppBase.Loc(\"Complete\") }", "GradientText.One(SexyAppBase.Loc(\"Complete\"))", "Complete label: cached lines array")
replace_once("HelpWidget.cs", "new[] { SexyAppBase.Loc(\"HOW TO PLAY\") }", "GradientText.One(SexyAppBase.Loc(\"HOW TO PLAY\"))", "How to Play title: cached lines array")
replace_once("ShelfWidget.cs", "new[] { aWord }, theX + aCelWidth / 2", "GradientText.One(aWord), theX + aCelWidth / 2", "letters label: cached lines array")
replace_once("Localization.cs", "            return SexyAppBase.Loc(theEnglish).Split('\\n');\n", "            string[] aLines;\n            if (sLinesCache.TryGetValue(theEnglish, out aLines))\n            {\n                return aLines;\n            }\n            aLines = SexyAppBase.Loc(theEnglish).Split('\\n');\n            sLinesCache[theEnglish] = aLines;\n            return aLines;\n", "Localization.Lines cached")
replace_once("Localization.cs", "        public static string[] Lines(string theEnglish)\n", "        private static readonly System.Collections.Generic.Dictionary<string, string[]> sLinesCache = new System.Collections.Generic.Dictionary<string, string[]>();\n\n        public static string[] Lines(string theEnglish)\n", "Localization.Lines cache field")
replace_once("Localization.cs", "            theApp.mPopLoc.mStrings.Clear();\n", "            theApp.mPopLoc.mStrings.Clear();\n            sLinesCache.Clear();\n", "Localization.LoadStrings drops the cached lines")

# Add new patches ABOVE this line, each with a comment saying why.

cs = sum(1 for dp, _, fns in os.walk(out_root) for fn in fns if fn.endswith(".cs"))
# r25: a duplicate key in a Localization table makes the Dictionary initializer throw at start-up (the r25 launch crash): fail loudly here.
import re as _re, collections as _col
_loc = open(os.path.join(out_root, "BookwormGame_src", "Localization.cs"), encoding="utf-8").read() if os.path.exists(os.path.join(out_root, "BookwormGame_src", "Localization.cs")) else ""
_names = ["SPANISH", "SWEDISH", "FRENCH", "GERMAN", "ITALIAN", "PORTUGUESE"]
if _loc and all(("StringMap " + _n + " =") in _loc for _n in _names):
    # the tables can be in any order in the merged file (it follows the file listing order): each runs to the next table's start
    _starts = sorted(_loc.index("StringMap " + _n + " =") for _n in _names) + [len(_loc)]
    for _i, _n in enumerate(_names):
        _at = _loc.index("StringMap " + _n + " =")
        _end = _starts[_starts.index(_at) + 1]
        _keys = _re.findall(r'\{\s*"((?:[^"\\]|\\.)*)"\s*,\s*"', _loc[_at:_end])
        for _k, _c in _col.Counter(_keys).items():
            if _c > 1:
                print("DUPLICATE Localization key in " + _n + ": " + _k[:70])
                failed += 1
print(f"\nwork folder: {out_root} ({cs} .cs files). Patches not applied: {failed}")
sys.exit(1 if failed else 0)
