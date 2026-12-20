// Cs2Cpp - purpose-built C# -> C++ translator (Zuma engine, adapted for Bookworm Enhanced). Engine unchanged from the Zuma project; patch tables emptied.
// v0.5. v0.2-v0.4 were compiled and run on a Mac; the v0.5 patches were written without a .NET SDK and are unverified until the first run.
// Design: syntax + semantic model (Roslyn). Anything it does not understand becomes CS_TODO_<kind> /*original code*/ (an undeclared identifier, so the C++ build stops there)
// comment, and report.txt lists every TODO kind, every .NET/MonoGame member used, and unresolved types.
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;
using Microsoft.CodeAnalysis.CSharp.Syntax;
using System.Globalization;
using System.Text;

namespace Cs2Cpp;

class Stats
{
    public Dictionary<string, int> Todo = new();
    public Dictionary<string, int> LibUse = new();
    public Dictionary<string, int> Unresolved = new();
    public Dictionary<string, Dictionary<string, int>> TodoByFile = new();
    public List<string> TodoSites = new();
    public void Add(Dictionary<string, int> d, string k) { d[k] = d.TryGetValue(k, out var v) ? v + 1 : 1; }
}

static class Program
{
    public static Dictionary<string, string> Stems = new();   // source path -> unique output file stem
    public static HashSet<string> DupNames = new();           // user type names declared more than once

    // Small textual fixes to the decompiled sources, applied in memory (the files on disk are never changed).
    // Each patch is (file name, old text, new text); one that does not match is reported, because the decompile then differs from the one it was written for.
    // Bookworm: the decompiled sources are patched by tools/prep_bookworm_src.py before translation (testable without .NET), so this table is empty.
    static readonly (string file, string old, string neu)[] SourcePatches = {
    };
    public static readonly List<string> PatchLog = new List<string>();
    static string ApplySourcePatches(string path, string text)
    {
        string fn = Path.GetFileName(path);
        foreach (var p in SourcePatches)
        {
            if (p.file != fn) continue;
            if (!text.Contains(p.old)) { PatchLog.Add("NOT APPLIED " + fn + ": " + p.old); continue; }
            text = text.Replace(p.old, p.neu);
            PatchLog.Add("applied " + fn + ": " + p.old);
        }
        return text;
    }

    public static string StemOf(string path) => Stems.TryGetValue(path, out var s) ? s : Path.GetFileNameWithoutExtension(path);

    public static string CppName(INamedTypeSymbol t)
    {
        if (t.ContainingType != null) return CppName(t.ContainingType) + "_" + t.Name;   // nested types are flattened
        if (DupNames.Contains(t.Name))
        {
            string ns = t.ContainingNamespace == null || t.ContainingNamespace.IsGlobalNamespace ? "global" : t.ContainingNamespace.ToDisplayString().Replace('.', '_');
            return ns + "_" + t.Name;
        }
        return t.Name;
    }

    static string Sanitize(string s)
    {
        var sb = new StringBuilder();
        foreach (char c in s) sb.Append(char.IsLetterOrDigit(c) || c == '_' ? c : '_');
        return sb.ToString();
    }

    static string UEnumType(ITypeSymbol u)
    {
        if (u == null) return "int32_t";
        switch (u.SpecialType)
        {
            case SpecialType.System_Byte: return "uint8_t";
            case SpecialType.System_SByte: return "int8_t";
            case SpecialType.System_Int16: return "int16_t";
            case SpecialType.System_UInt16: return "uint16_t";
            case SpecialType.System_UInt32: return "uint32_t";
            case SpecialType.System_Int64: return "int64_t";
            case SpecialType.System_UInt64: return "uint64_t";
            default: return "int32_t";
        }
    }

    static int Main(string[] args)
    {
        // Cs2Cpp --list <substring|*> <srcDir> [<srcDir>...]
        // Cs2Cpp <outDir> <srcDir> [<srcDir>...] [--only path/suffix/File.cs ...]
        if (args.Length < 2)
        {
            Console.WriteLine("usage:\n  dotnet run --project Cs2Cpp -- --list <substring|*> <srcDir> [<srcDir>...]\n  dotnet run --project Cs2Cpp -- <outDir> <srcDir> [<srcDir>...] [--only Misc/Rect.cs ...]");
            return 1;
        }
        bool listMode = args[0] == "--list";
        string outDir = listMode ? null : args[0];
        string listFilter = listMode ? args[1] : null;
        var srcDirs = new List<string>();
        var only = new List<string>();
        bool inOnly = false;
        foreach (var a in args.Skip(listMode ? 2 : 1))
        {
            if (a == "--only") { inOnly = true; continue; }
            if (inOnly) only.Add(a); else srcDirs.Add(a);
        }

        var paths = srcDirs.SelectMany(d => Directory.GetFiles(d, "*.cs", SearchOption.AllDirectories)).Distinct().OrderBy(p => p).ToList();
        // display path = <srcDir leaf>/<path inside it>; used by --list and --only (suffix match)
        var disp = new Dictionary<string, string>();
        foreach (var path in paths)
        {
            string full = Path.GetFullPath(path);
            string root = srcDirs.Select(r0 => Path.GetFullPath(r0)).First(r => full.StartsWith(r));
            string rel = Path.GetRelativePath(root, full).Replace('\\', '/');
            disp[path] = Path.GetFileName(root.TrimEnd('/', '\\')) + "/" + rel;
        }
        if (listMode)
        {
            foreach (var path in paths)
                if (listFilter == "*" || disp[path].IndexOf(listFilter, StringComparison.OrdinalIgnoreCase) >= 0) Console.WriteLine(disp[path]);
            return 0;
        }
        Directory.CreateDirectory(outDir);

        // unique output file stems: plain file name when unique, otherwise the whole display path
        var reserved = new HashSet<string> { "forward", "static_init", "cs_runtime" };
        var stemGroups = paths.GroupBy(p => Path.GetFileNameWithoutExtension(p), StringComparer.OrdinalIgnoreCase).ToList();
        var renamedStems = new List<string>();
        foreach (var g in stemGroups)
        {
            foreach (var path in g)
            {
                string stem = g.Count() == 1 ? Path.GetFileNameWithoutExtension(path) : Sanitize(disp[path].Substring(0, disp[path].Length - 3));
                if (reserved.Contains(stem)) stem = "u_" + stem;
                Stems[path] = stem;
                if (g.Count() > 1) renamedStems.Add(disp[path] + " -> " + stem);
            }
        }

        var trees = paths.Select(p => CSharpSyntaxTree.ParseText(ApplySourcePatches(p, File.ReadAllText(p)), new CSharpParseOptions(LanguageVersion.Latest), p)).ToList();
        var tpa = (string)AppContext.GetData("TRUSTED_PLATFORM_ASSEMBLIES");
        var refs = tpa.Split(Path.PathSeparator).Select(p => (MetadataReference)MetadataReference.CreateFromFile(p)).ToList();
        var comp = CSharpCompilation.Create("zuma", trees, refs, new CSharpCompilationOptions(OutputKind.DynamicallyLinkedLibrary, allowUnsafe: true));
        Console.WriteLine("parsed " + trees.Count + " files");

        // type names declared more than once (flattened namespaces would collide) get a namespace prefix
        var seen = new Dictionary<string, HashSet<string>>();
        foreach (var tree in trees)
        {
            var model = comp.GetSemanticModel(tree);
            foreach (var d in tree.GetRoot().DescendantNodes(n => !(n is BaseTypeDeclarationSyntax)).OfType<BaseTypeDeclarationSyntax>())
            {
                var sym = model.GetDeclaredSymbol(d) as INamedTypeSymbol;
                if (sym == null || sym.ContainingType != null || sym.Arity > 0) continue;
                if (!seen.TryGetValue(sym.Name, out var set)) seen[sym.Name] = set = new HashSet<string>();
                set.Add(sym.ToDisplayString());
            }
        }
        foreach (var kv in seen) if (kv.Value.Count > 1) DupNames.Add(kv.Key);

        // which static fields are ever written (assignment, ++/--, ref/out)
        foreach (var tree in trees)
        {
            var model = comp.GetSemanticModel(tree);
            foreach (var n in tree.GetRoot().DescendantNodes())
            {
                ExpressionSyntax target = null;
                if (n is AssignmentExpressionSyntax asg) target = asg.Left;
                else if (n is PrefixUnaryExpressionSyntax pu && (pu.IsKind(SyntaxKind.PreIncrementExpression) || pu.IsKind(SyntaxKind.PreDecrementExpression))) target = pu.Operand;
                else if (n is PostfixUnaryExpressionSyntax po) target = po.Operand;
                else if (n is ArgumentSyntax ar && ar.RefKindKeyword.Kind() != SyntaxKind.None) target = ar.Expression;
                if (target == null) continue;
                if (model.GetSymbolInfo(target).Symbol is IFieldSymbol wf) Emitter.WrittenFields.Add(wf.OriginalDefinition);
            }
        }
        Emitter.ReadonlyScan = true;

        // forward.h: forward declarations for every user type (all files, not just the translated ones)
        var fwd = new StringBuilder("#pragma once\n#include \"cs_runtime.h\"\n#include \"cs_resources.h\"\n#include \"monogame_content.h\"\n#include \"xna_fwd.h\"\n");
        var aliases = new StringBuilder();
        var aliasStats = new Stats();
        foreach (var tree in trees)
        {
            var model = comp.GetSemanticModel(tree);
            foreach (var d in tree.GetRoot().DescendantNodes().OfType<BaseTypeDeclarationSyntax>())
            {
                var sym = model.GetDeclaredSymbol(d) as INamedTypeSymbol;
                if (sym == null) continue;
                if (sym.ContainingType != null && sym.ContainingType.Arity > 0) continue;
                if (sym.Arity > 0)
                {
                    if (sym.TypeKind != TypeKind.Enum)
                        fwd.Append("template <").Append(string.Join(", ", Enumerable.Range(0, sym.Arity).Select(i => "class T" + i))).Append("> struct ").Append(CppName(sym)).Append(";\n");
                    continue;
                }
                if (sym.TypeKind == TypeKind.Enum) fwd.Append("enum class ").Append(CppName(sym)).Append(" : ").Append(UEnumType(sym.EnumUnderlyingType)).Append(";\n");
                else fwd.Append("struct ").Append(CppName(sym)).Append(";\n");
            }
            aliases.Append(new Emitter(comp, model, aliasStats, disp[tree.FilePath], tree).DelegateAliases());
        }
        fwd.Append(aliases);   // delegate aliases come after every forward declaration they may mention
        File.WriteAllText(Path.Combine(outDir, "forward.h"), fwd.ToString());

        // which files to translate
        var selected = new HashSet<string>();
        if (only.Count == 0) foreach (var path in paths) selected.Add(path);
        foreach (var f in only)
        {
            string norm = f.Replace('\\', '/').Trim('/').ToLowerInvariant();
            var hits = paths.Where(p => { var dd = disp[p].ToLowerInvariant(); return dd == norm || dd.EndsWith("/" + norm); }).ToList();
            if (hits.Count == 0)
                Console.WriteLine("WARNING: --only '" + f + "' matched no file. Run with --list " + Path.GetFileNameWithoutExtension(f) + " to see candidates.");
            else
            {
                if (hits.Count > 1) Console.WriteLine("note: '" + f + "' matched " + hits.Count + " files (all translated); give more of the path to narrow it:");
                foreach (var h in hits) { Console.WriteLine("  using " + disp[h]); selected.Add(h); }
            }
        }

        var st = new Stats();
        var ems = new List<Emitter>();
        int done = 0;
        foreach (var tree in trees)
        {
            if (!selected.Contains(tree.FilePath)) continue;
            if (Path.GetFileName(tree.FilePath) == "AppResources.cs") { Console.WriteLine("replaced by platform/AppResources.h (not translated): " + disp[tree.FilePath]); continue; }
            var em = new Emitter(comp, comp.GetSemanticModel(tree), st, disp[tree.FilePath], tree);
            var (h, c) = em.Run();
            if (em.TypeCount == 0) { Console.WriteLine("skipped (declares no types): " + disp[tree.FilePath]); continue; }
            string stem = StemOf(tree.FilePath);
            File.WriteAllText(Path.Combine(outDir, stem + ".h"), h);
            File.WriteAllText(Path.Combine(outDir, stem + ".cpp"), c);
            ems.Add(em);
            done++;
            Console.WriteLine("translated " + disp[tree.FilePath]);
        }

        // static constructors: run them all from one generated function (order: file order; C# runs them lazily)
        var sctors = ems.SelectMany(e => e.StaticCtors).ToList();
        if (true)   // r7: always written (Bookworm has no static constructors, but the platform main calls cs_run_static_ctors)
        {
            var sh = new StringBuilder("#pragma once\nvoid cs_run_static_ctors();\n");
            var sc = new StringBuilder("#include \"cs_runtime.h\"\n#include \"static_init.h\"\n");
            foreach (var hdr in sctors.Select(x => x.header).Distinct()) sc.Append("#include \"").Append(hdr).Append("\"\n");
            sc.Append("\nvoid cs_run_static_ctors()\n{\n");
            foreach (var x in sctors) sc.Append("    ").Append(x.cls).Append("::cctor();\n");
            sc.Append("}\n");
            File.WriteAllText(Path.Combine(outDir, "static_init.h"), sh.ToString());
            File.WriteAllText(Path.Combine(outDir, "static_init.cpp"), sc.ToString());
        }

        { var xf = new StringBuilder("#pragma once\n// Unresolved XNA/Android class types, forward-declared; the platform layer defines them.\n");
          foreach (var n in Emitter.XnaPtr.OrderBy(x => x, StringComparer.Ordinal)) xf.Append("struct ").Append(n).Append(";\n");
          File.WriteAllText(Path.Combine(outDir, "xna_fwd.h"), xf.ToString()); }
        File.WriteAllLines(Path.Combine(outDir, "xna_value_names.txt"), Emitter.XnaValueUsed.Where(x => x != "Color" && x != "Point" && x != "Keys").OrderBy(x => x, StringComparer.Ordinal));

        // header include cycles (only among translated files)
        var graph = ems.ToDictionary(e => e.SelfHeader, e => e.HdrNeeds.ToList());
        var state = new Dictionary<string, int>();
        var cycles = new List<string>();
        var stack = new List<string>();
        void Dfs(string n)
        {
            state[n] = 1; stack.Add(n);
            foreach (var m in graph[n])
            {
                if (!graph.ContainsKey(m)) continue;
                if (!state.TryGetValue(m, out var sv)) Dfs(m);
                else if (sv == 1) cycles.Add(string.Join(" -> ", stack.Skip(stack.IndexOf(m)).Append(m)));
            }
            stack.RemoveAt(stack.Count - 1); state[n] = 2;
        }
        foreach (var k in graph.Keys.ToList()) if (!state.ContainsKey(k)) Dfs(k);

        var rep = new StringBuilder();
        rep.Append("Cs2Cpp v0.5 report\nfiles translated: ").Append(done).Append(" of ").Append(trees.Count).Append(" parsed\n");
        rep.Append("Every unhandled construct is emitted as an undeclared identifier CS_TODO_<kind>, so the C++ compiler stops there.\n\n");
        Func<string, bool> infoOnly = k => k.StartsWith("Lock") || k.StartsWith("Lambda assigns");   // notes, not blockers
        int todoBlocking = st.Todo.Where(k => !infoOnly(k.Key)).Sum(k => k.Value), todoNotes = st.Todo.Where(k => infoOnly(k.Key)).Sum(k => k.Value);
        rep.Append("TOTAL TODO: ").Append(todoBlocking).Append(" blocking (+ ").Append(todoNotes).Append(" informational notes)\n\n");
        rep.Append("== TODO kinds (things the translator did not handle) ==\n");
        foreach (var kv in st.Todo.OrderByDescending(k => k.Value)) rep.Append("  ").Append(kv.Value).Append("  ").Append(kv.Key).Append("\n");
        rep.Append("\n== TODOs per file ==\n");
        foreach (var f in st.TodoByFile.OrderBy(k => k.Key))
            rep.Append("  ").Append(f.Key).Append(": ").Append(string.Join(", ", f.Value.Select(k => k.Key + " x" + k.Value))).Append("\n");
        rep.Append("\n== TODO sites (file:line kind code) ==\n");
        foreach (var s in st.TodoSites.OrderBy(x => x, StringComparer.Ordinal)) rep.Append("  ").Append(s).Append("\n");
        rep.Append("\n== .NET library members used (the C++ runtime must provide these) ==\n");
        foreach (var kv in st.LibUse.OrderByDescending(k => k.Value)) rep.Append("  ").Append(kv.Value).Append("  ").Append(kv.Key).Append("\n");
        rep.Append("\n== Unresolved types (MonoGame etc., need shims) ==\n");
        foreach (var kv in st.Unresolved.OrderByDescending(k => k.Value)) rep.Append("  ").Append(kv.Value).Append("  ").Append(kv.Key).Append("\n");
        rep.Append("\n== Type names declared more than once (renamed <namespace>_<name>) ==\n");
        foreach (var n in DupNames.OrderBy(x => x)) rep.Append("  ").Append(n).Append("\n");
        rep.Append("\n== Output file names disambiguated ==\n");
        foreach (var n in renamedStems) rep.Append("  ").Append(n).Append("\n");
        rep.Append("\n== Static constructors (called from cs_run_static_ctors) ==\n");
        foreach (var x in sctors) rep.Append("  ").Append(x.cls).Append(" (").Append(x.header).Append(")\n");
        rep.Append("\n== Header include cycles (break these by hand) ==\n");
        foreach (var cy in cycles.Distinct()) rep.Append("  ").Append(cy).Append("\n");
        rep.Append("\n== Source patches (decompile text fixed in memory) ==\n");
        foreach (var pl in PatchLog) rep.Append("  ").Append(pl).Append("\n");
        File.WriteAllText(Path.Combine(outDir, "report.txt"), rep.ToString());
        Console.WriteLine("wrote report.txt");
        Console.WriteLine("");
        Console.WriteLine("==== TOTAL TODO: " + todoBlocking + " blocking (+ " + todoNotes + " informational) ====");
        foreach (var kv in st.Todo.Where(k => !infoOnly(k.Key)).OrderByDescending(k => k.Value).Take(8)) Console.WriteLine("  " + kv.Value + "  " + kv.Key);
        try { File.AppendAllText("translate_history.txt", DateTime.Now.ToString("yyyy-MM-dd HH:mm") + "  blocking TODO = " + todoBlocking + "\n"); } catch (Exception) { }
        return 0;
    }
}

class Emitter
{
    readonly CSharpCompilation comp;
    readonly SemanticModel model;
    readonly Stats st;
    readonly string file;
    readonly SyntaxTree tree;
    readonly HashSet<string> hdrNeeds = new();
    readonly HashSet<string> cppNeeds = new();
    readonly string selfHeader;
    bool inHeader;
    bool curIsStruct;
    int finCounter;
    string condRecv;                                   // receiver text ("a->") for .X bindings inside a?.X
    string condCallee;
    bool relaxStruct;
    INamedTypeSymbol curType;
    bool inFreeOp;
    bool usedOuter;
    List<string> primaryInits;
    bool forceFull;      // generic types are header-only: everything they mention must be fully included
    bool inlineBodies;   // inside a generic type: member bodies go into the class (header), statics are 'inline static'
    // type in a declaration only (return type / param without default): a struct may stay incomplete, so no header include is needed
    string CppTypeDecl(ITypeSymbol t) { bool o = relaxStruct; relaxStruct = true; try { return CppType(t); } finally { relaxStruct = o; } }                                 // receiver text when it is a delegate: a?.Invoke(x) -> a(x)
    List<string> pending = new();                      // pattern variables to declare before the current statement
    public int TypeCount;
    public readonly List<(string header, string cls)> StaticCtors = new();
    public IEnumerable<string> HdrNeeds => hdrNeeds;
    public string SelfHeader => selfHeader;

    static readonly HashSet<string> CppKeywords = new()
    {
        "auto", "register", "signed", "union", "friend", "inline", "mutable", "export", "typedef", "typeid",
        "wchar_t", "and", "or", "not", "xor", "bitand", "bitor", "compl", "delete", "template", "typename",
        "nullptr", "constexpr", "noexcept", "alignas", "alignof", "decltype", "thread_local", "static_assert",
        "_U", "_L", "_N", "_S", "_P", "_C", "_X", "_B", "_M",   // newlib <ctype.h> macros (GCC / Vita SDK)
        "asm", "NULL", "errno", "EOF", "M_PI", "M_E", "RAND_MAX", "NAN", "INFINITY", "INT_MAX", "INT_MIN", "UINT_MAX", "FLT_MAX", "FLT_MIN", "FLT_EPSILON", "DBL_MAX", "DBL_EPSILON", "CHAR_BIT", "CHAR_MAX", "CHAR_MIN", "SCHAR_MAX", "SCHAR_MIN", "UCHAR_MAX", "SHRT_MAX", "SHRT_MIN", "USHRT_MAX", "LONG_MAX", "LONG_MIN", "ULONG_MAX", "LLONG_MAX", "LLONG_MIN", "ULLONG_MAX", "DBL_MIN", "TRUE", "FALSE", "BUFSIZ", "SEEK_SET", "SEEK_CUR", "SEEK_END", "EXIT_SUCCESS", "EXIT_FAILURE", "PATH_MAX", "stdin", "stdout", "stderr", "assert", "small", "near", "far", "linux", "unix", "major", "minor"
    };

    public Emitter(CSharpCompilation comp, SemanticModel model, Stats st, string file, SyntaxTree tree)
    {
        this.comp = comp; this.model = model; this.st = st; this.file = file; this.tree = tree;
        selfHeader = Program.StemOf(tree.FilePath) + ".h";
    }

    // ---------- helpers ----------
    string Safe(string n) { n = n.TrimStart('@'); return CppKeywords.Contains(n) ? n + "_" : n; }

    bool IsUser(ISymbol s) => s != null && s.ContainingAssembly != null && SymbolEqualityComparer.Default.Equals(s.ContainingAssembly, comp.Assembly);

    static bool IsRef(ITypeSymbol t) => t != null && t.SpecialType != SpecialType.System_String &&
        (t.TypeKind == TypeKind.Class || t.TypeKind == TypeKind.Interface || t.TypeKind == TypeKind.Array || IsXnaPtr(t));
    static bool IsXnaPtr(ITypeSymbol t) => t != null && t.TypeKind == TypeKind.Error && t is INamedTypeSymbol e && e.Arity == 0 &&
        !XnaValue.Contains(t.Name) && !XnaAlias.Contains(t.Name) && t.Name.Length > 0 && char.IsLetter(t.Name[0]);

    bool IsAuto(IPropertySymbol p)
    {
        if (p.ContainingType != null && p.ContainingType.TypeKind == TypeKind.Interface) return false;
        if (p.IsAbstract || p.IsVirtual || p.IsOverride) return false;
        var r = p.DeclaringSyntaxReferences.FirstOrDefault();
        if (r != null && r.GetSyntax() is PropertyDeclarationSyntax pd)
            return pd.ExpressionBody == null && pd.AccessorList != null && pd.AccessorList.Accessors.All(a => a.Body == null && a.ExpressionBody == null);
        return false;
    }

    string Todo(string kind, SyntaxNode n)
    {
        st.Add(st.Todo, kind);
        if (!st.TodoByFile.TryGetValue(file, out var d)) st.TodoByFile[file] = d = new Dictionary<string, int>();
        st.Add(d, kind);
        if (!kind.StartsWith("Lock") && !kind.StartsWith("Lambda assigns")) { var ls = n.GetLocation().GetLineSpan(); string sn = Squash(n.ToString()); st.TodoSites.Add(file + ":" + (ls.StartLinePosition.Line + 1) + "  " + kind + "  " + (sn.Length > 110 ? sn.Substring(0, 110) + "..." : sn)); }
        return TodoTok(kind) + " /*" + Squash(n.ToString()) + "*/";
    }

    // Unhandled constructs become an undeclared identifier so the C++ compiler fails right there.
    static string TodoTok(string kind) => "CS_TODO_" + new string(kind.Where(char.IsLetterOrDigit).ToArray());

    string TodoStmt(string kind, SyntaxNode n) => Todo(kind, n) + ";";

    string TodoCount(string kind)
    {
        st.Add(st.Todo, kind);
        if (!st.TodoByFile.TryGetValue(file, out var d)) st.TodoByFile[file] = d = new Dictionary<string, int>();
        st.Add(d, kind);
        return TodoTok(kind);
    }

    string CName(INamedTypeSymbol t) => Program.CppName(t);

    static string Squash(string s)
    {
        s = s.Replace("*/", "* /").Replace("\r", " ").Replace("\n", " ");
        while (s.Contains("  ")) s = s.Replace("  ", " ");
        return s.Length > 120 ? s.Substring(0, 120) + "..." : s;
    }

    string HeaderOf(INamedTypeSymbol nt)
    {
        var r = nt.OriginalDefinition.DeclaringSyntaxReferences.FirstOrDefault();
        if (r == null) return null;
        return Program.StemOf(r.SyntaxTree.FilePath) + ".h";
    }

    void Need(INamedTypeSymbol nt, bool full)
    {
        var h = HeaderOf(nt);
        if (h == null || h == selfHeader) return;
        if (inHeader) { if (full || forceFull) hdrNeeds.Add(h); }
        else cppNeeds.Add(h);
    }

    // templates are instantiated where they are used (GCC checks completeness there): user classes passed as type arguments must be included
    // only for user-defined generics (ObjectPool<T>); library containers (List<T*>) do not need T to be complete,
    // and including T there creates header cycles (Widget <-> WidgetContainer)
    void NeedTypeArgs(ITypeSymbol t)
    {
        if (t is INamedTypeSymbol n && IsUser(n))
            foreach (var a in n.TypeArguments)
            {
                if (a is INamedTypeSymbol an && IsUser(an) && an.TypeKind == TypeKind.Class) Need(an, true);
                NeedTypeArgs(a);
            }
    }

    void NeedSym(ISymbol s)
    {
        if (s != null && IsUser(s) && s.ContainingType != null) Need(s.ContainingType, true);
    }

    // Unresolved XNA/Android types: classes become forward-declared pointers (xna_fwd.h); structs/enums stay by value.
    public static readonly HashSet<string> XnaPtr = new HashSet<string>();
    static readonly HashSet<string> XnaAlias = new HashSet<string> { "ContentReader", "TitleContainer", "ContentTypeReader" };
    public static readonly HashSet<string> XnaValueUsed = new HashSet<string>();   // by-value XNA types that actually appear unresolved
    static readonly HashSet<string> XnaValue = new HashSet<string> {
        "Viewport","VertexPositionColorTexture","VertexPositionColor","VertexPositionTexture","GamePadState","GamePadButtons","GamePadDPad","GamePadThumbSticks","GamePadTriggers","TouchLocation","TouchCollection","Color",
        "Blend","SurfaceFormat","CompareFunction","PlayerIndex","PrimitiveType","BufferUsage","SpriteSortMode","StencilOperation","CullMode","IndexElementSize","MediaState",
        "SpriteEffects","ClearOptions","DisplayOrientation","FillMode","TouchLocationState","BlendFunction","TextureFilter","TextureAddressMode","DepthFormat","Keys","ButtonState","Buttons","RenderTargetUsage","VertexElementFormat","VertexElementUsage","MediaPlayer","SaveStateMode","GestureType","GameTime","Point","BoundingBox" };

    // MonoGame class names that the game also declares itself (ZumasRevenge.Effect, ZumasRevenge.Song): the shim's versions get an Xna prefix
    static readonly HashSet<string> ShimBases = new HashSet<string> { "Game", "ContentManager", "GameComponent", "IGameComponent" };
    public static readonly Dictionary<string, string> XnaRenames = new Dictionary<string, string> { { "Effect", "XnaEffect" }, { "Song", "XnaSong" } };
    static string XnaName(string n) => XnaRenames.TryGetValue(n, out var r) ? r : n;

    // names that are both a translated type and a member name somewhere (Color Color): inside such a class the bare type name
    // would find the member, so the type is spelled ::Name everywhere
    static HashSet<string> hiddenNames;
    HashSet<string> Hidden()
    {
        lock (typeof(Emitter))
        {
            if (hiddenNames != null) return hiddenNames;
            var tn = new HashSet<string>(); var mn = new HashSet<string>();
            void Walk(INamespaceSymbol ns)
            {
                foreach (var m in ns.GetMembers())
                {
                    if (m is INamespaceSymbol n2) Walk(n2);
                    else if (m is INamedTypeSymbol ty) AddT(ty);
                }
            }
            void AddT(INamedTypeSymbol ty)
            {
                tn.Add(CName(ty));
                foreach (var mem in ty.GetMembers())
                {
                    if (mem is INamedTypeSymbol nt2) AddT(nt2);
                    else if (mem is IFieldSymbol || mem is IPropertySymbol || mem is IMethodSymbol { MethodKind: MethodKind.Ordinary } || mem is IEventSymbol) mn.Add(mem.Name);
                }
            }
            Walk(comp.Assembly.GlobalNamespace);
            tn.IntersectWith(mn);
            hiddenNames = tn;
            return hiddenNames;
        }
    }

    string CppType(ITypeSymbol t)
    {
        if (t == null) return "auto";
        switch (t.SpecialType)
        {
            case SpecialType.System_Void: return "void";
            case SpecialType.System_Boolean: return "bool";
            case SpecialType.System_Char: return "char16_t";
            case SpecialType.System_SByte: return "int8_t";
            case SpecialType.System_Byte: return "uint8_t";
            case SpecialType.System_Int16: return "int16_t";
            case SpecialType.System_UInt16: return "uint16_t";
            case SpecialType.System_Int32: return "int32_t";
            case SpecialType.System_UInt32: return "uint32_t";
            case SpecialType.System_Int64: return "int64_t";
            case SpecialType.System_UInt64: return "uint64_t";
            case SpecialType.System_IntPtr: return "intptr_t";
            case SpecialType.System_UIntPtr: return "uintptr_t";
            case SpecialType.System_Single: return "float";
            case SpecialType.System_Double: return "double";
            case SpecialType.System_String: return "cs::String";
            case SpecialType.System_Object: return "cs::Object*";
        }
        if (t is IArrayTypeSymbol at)
        {
            if (at.Rank == 2) return "cs::Array2D<" + CppType(at.ElementType) + ">*";
            if (at.Rank != 1) return TodoCount("MultiDimArray") + " auto";
            return "cs::Array<" + CppType(at.ElementType) + ">*";
        }
        if (t is ITypeParameterSymbol) return t.Name;
        if (t.TypeKind == TypeKind.Error)
        {
            st.Add(st.Unresolved, t.Name);
            if (IsXnaPtr(t))
            { string xn = XnaName(t.Name); lock (XnaPtr) XnaPtr.Add(xn); return xn + "*"; }
            lock (XnaPtr) XnaValueUsed.Add(t.Name);
            return t.Name;
        }
        if (t is INamedTypeSymbol nt)
        {
            if (nt.OriginalDefinition.SpecialType == SpecialType.System_Nullable_T) return "cs::Nullable<" + CppType(nt.TypeArguments[0]) + ">";
            if (nt.TypeKind == TypeKind.Delegate)
            {
                if (IsUser(nt) && nt.Arity == 0) return CName(nt);   // 'using Name = std::function<...>;' lives in forward.h
                return nt.DelegateInvokeMethod == null ? TodoCount("DelegateType") + " auto" : DelegateSig(nt.DelegateInvokeMethod);
            }
            string name;
            bool libNamed = false;
            if (IsUser(nt))
            {
                bool relaxed = relaxStruct && nt.TypeKind == TypeKind.Struct;
            Need(nt, (nt.TypeKind == TypeKind.Struct || nt.TypeKind == TypeKind.Enum) && !relaxed);
            if (relaxed) { var rh = HeaderOf(nt); if (rh != null && rh != selfHeader) cppNeeds.Add(rh); }
                name = CName(nt);
                if (Hidden().Contains(name)) name = "::" + name;
                if (nt.TypeKind == TypeKind.Enum) return name;
            }
            else { name = LibName(nt); libNamed = true; st.Add(st.LibUse, "type " + nt.Name); }
            if (!libNamed && nt.TypeArguments.Length > 0) name += "<" + string.Join(", ", nt.TypeArguments.Select(CppType)) + ">";
            bool isRef = nt.TypeKind == TypeKind.Class || nt.TypeKind == TypeKind.Interface;
            return isRef ? name + "*" : name;
        }
        return "auto";
    }

    // library type name incl. type arguments; a nested library type is spelled through its container (cs::List<int>::Enumerator)
    string LibName(INamedTypeSymbol nt)
    {
        string n = nt.ContainingType != null ? LibName(nt.ContainingType) + "::" + nt.Name : "cs::" + nt.Name;
        if (nt.TypeArguments.Length > 0 && (nt.ContainingType == null || nt.Arity > 0))
            n += "<" + string.Join(", ", nt.TypeArguments.Select(CppType)) + ">";
        return n;
    }

    string DelegateSig(IMethodSymbol inv)
    {
        var ps = inv.Parameters.Select(p => CppType(p.Type) + (p.RefKind != RefKind.None ? "&" : ""));
        return "std::function<" + CppType(inv.ReturnType) + "(" + string.Join(", ", ps) + ")>";
    }

    // 'using Name = std::function<...>;' for every non-generic delegate declared in this file (goes into forward.h)
    public string DelegateAliases()
    {
        var sb = new StringBuilder();
        foreach (var dd in tree.GetRoot().DescendantNodes().OfType<DelegateDeclarationSyntax>())
        {
            var sym = model.GetDeclaredSymbol(dd) as INamedTypeSymbol;
            if (sym == null || sym.Arity > 0 || (sym.ContainingType != null && sym.ContainingType.Arity > 0) || sym.DelegateInvokeMethod == null) continue;
            inHeader = true;
            sb.Append("using ").Append(CName(sym)).Append(" = ").Append(DelegateSig(sym.DelegateInvokeMethod)).Append(";\n");
        }
        return sb.ToString();
    }

    string StaticTypeName(INamedTypeSymbol t)
    {
        if (IsUser(t)) { Need(t, true); return CName(t); }
        if (t.SpecialType == SpecialType.System_String) return "cs::Str";
        if (t.SpecialType == SpecialType.System_Array) { st.Add(st.LibUse, "type Array"); return "cs::ArrayUtil"; }
        st.Add(st.LibUse, "type " + t.Name);
        return "cs::" + t.Name;
    }

    // ---------- literals ----------
    static string Esc(string s, bool isChar)
    {
        var sb = new StringBuilder();
        foreach (char c in s)
        {
            switch (c)
            {
                case '\\': sb.Append("\\\\"); break;
                case '"': sb.Append(isChar ? "\"" : "\\\""); break;
                case '\'': sb.Append(isChar ? "\\'" : "'"); break;
                case '\n': sb.Append("\\n"); break;
                case '\r': sb.Append("\\r"); break;
                case '\t': sb.Append("\\t"); break;
                default:
                    if (c < 32) sb.Append("\\").Append(Convert.ToString((int)c, 8).PadLeft(3, '0'));
                    else if (c > 126) sb.Append("\\u").Append(((int)c).ToString("x4"));
                    else sb.Append(c);
                    break;
            }
        }
        return sb.ToString();
    }

    static string FixIntSuffix(string t)
    {
        string s = t, suf = "";
        while (s.Length > 0 && "uUlL".IndexOf(s[s.Length - 1]) >= 0) { suf = s[s.Length - 1] + suf; s = s.Substring(0, s.Length - 1); }
        suf = suf.ToLowerInvariant();
        if (suf == "l") suf = "ll";
        else if (suf == "ul" || suf == "lu") suf = "ull";
        return s + suf;
    }

    string Num(string t)
    {
        t = t.Replace("_", "");
        if (t.StartsWith("0x") || t.StartsWith("0X") || t.StartsWith("0b") || t.StartsWith("0B")) return FixIntSuffix(t);
        string lower = t.ToLowerInvariant();
        if (lower.EndsWith("m")) return TodoCount("DecimalLiteral") + " " + t.Substring(0, t.Length - 1);
        if (lower.EndsWith("f"))
        {
            string b = t.Substring(0, t.Length - 1);
            if (b.IndexOf('.') < 0 && b.ToLowerInvariant().IndexOf('e') < 0) b += ".0";
            return b + "f";
        }
        if (lower.EndsWith("d"))
        {
            string b = t.Substring(0, t.Length - 1);
            if (b.IndexOf('.') < 0 && b.ToLowerInvariant().IndexOf('e') < 0) b += ".0";
            return b;
        }
        if (t.IndexOf('.') >= 0 || lower.IndexOf('e') >= 0) return t;
        return FixIntSuffix(t);
    }

    static string FixFloat(string s) => (s.IndexOf('.') >= 0 || s.IndexOf('E') >= 0 || s.IndexOf('e') >= 0) ? s : s + ".0";

    // static fields that are initialised with a constant and never written anywhere are inlined like consts
    public static readonly HashSet<IFieldSymbol> WrittenFields = new HashSet<IFieldSymbol>(SymbolEqualityComparer.Default);
    public static bool ReadonlyScan;
    bool TryConstField(IFieldSymbol f, out object val)
    {
        val = null;
        if (f.HasConstantValue) { val = f.ConstantValue; return true; }
        if (!ReadonlyScan || !f.IsStatic || !IsUser(f) || f.Type.TypeKind == TypeKind.Enum || f.ContainingType.Arity > 0) return false;
        if (!(f.Type.SpecialType >= SpecialType.System_Boolean && f.Type.SpecialType <= SpecialType.System_Double)) return false;
        if (WrittenFields.Contains(f.OriginalDefinition)) return false;
        var vd = f.DeclaringSyntaxReferences.FirstOrDefault()?.GetSyntax() as VariableDeclaratorSyntax;
        if (vd?.Initializer == null) return false;
        var m2 = comp.GetSemanticModel(vd.SyntaxTree);
        var cv = m2.GetConstantValue(vd.Initializer.Value);
        if (!cv.HasValue || cv.Value == null) return false;
        val = cv.Value;
        switch (f.Type.SpecialType)
        {
            case SpecialType.System_Single: val = Convert.ToSingle(val, CultureInfo.InvariantCulture); break;
            case SpecialType.System_Double: val = Convert.ToDouble(val, CultureInfo.InvariantCulture); break;
            case SpecialType.System_Int32: if (!(val is int)) return false; break;
            case SpecialType.System_Boolean: if (!(val is bool)) return false; break;
            default: return false;
        }
        return true;
    }

    string ConstLit(object v)
    {
        var ci = CultureInfo.InvariantCulture;
        switch (v)
        {
            case bool b: return b ? "true" : "false";
            case string s: return "cs::String(\"" + Esc(s, false) + "\")";
            case char ch: return "u'" + Esc(ch.ToString(), true) + "'";
            case float f:
                if (float.IsNaN(f) || float.IsInfinity(f)) return TodoCount("NonFiniteConst") + " 0.0f";
                return FixFloat(f.ToString("R", ci)) + "f";
            case double d:
                if (double.IsNaN(d) || double.IsInfinity(d)) return TodoCount("NonFiniteConst") + " 0.0";
                return FixFloat(d.ToString("R", ci));
            case long l: return l.ToString(ci) + "LL";
            case ulong ul: return ul.ToString(ci) + "ULL";
            case uint ui: return ui.ToString(ci) + "u";
            default: return Convert.ToString(v, ci);
        }
    }

    // C++ condition for a pattern applied to the variable v; null when the pattern is not supported
    string PatCond(string v, PatternSyntax pat)
    {
        switch (pat)
        {
            case DiscardPatternSyntax: return "true";
            case ConstantPatternSyntax cp: return IsNullLit(cp.Expression) ? v + " == nullptr" : v + " == " + E(cp.Expression);
            case RelationalPatternSyntax rp: return v + " " + rp.OperatorToken.Text + " " + E(rp.Expression);
            case ParenthesizedPatternSyntax pp: return PatCond(v, pp.Pattern);
            case UnaryPatternSyntax up when up.OperatorToken.IsKind(SyntaxKind.NotKeyword):
                {
                    string inner = PatCond(v, up.Pattern);
                    return inner == null ? null : "!(" + inner + ")";
                }
            case BinaryPatternSyntax bp:
                {
                    string l = PatCond(v, bp.Left), r = PatCond(v, bp.Right);
                    if (l == null || r == null) return null;
                    return "(" + l + ") " + (bp.IsKind(SyntaxKind.OrPattern) ? "||" : "&&") + " (" + r + ")";
                }
            default: return null;
        }
    }

    // x switch { A => 1, B or C => 2, _ => 3 }  ==>  immediately-invoked lambda with a ternary chain
    string SwitchExpr(SwitchExpressionSyntax sx)
    {
        string v = "sw" + (finCounter++) + "_";
        var arms = new List<(string cond, string val)>();
        string dflt = null;
        foreach (var arm in sx.Arms)
        {
            string c = PatCond(v, arm.Pattern);
            if (c == null) return Todo("SwitchExpression", sx);
            if (arm.WhenClause != null) c = "(" + c + ") && (" + E(arm.WhenClause.Condition) + ")";
            string val = E(arm.Expression);
            if (c == "true") { dflt = val; break; }
            arms.Add((c, val));
        }
        int n = arms.Count;
        string res;
        if (dflt != null) res = dflt;
        else if (n > 0) { res = arms[n - 1].val; n--; }   // C# throws when nothing matches, so the last arm stands in for the default
        else return Todo("SwitchExpression", sx);
        if (arms.Count > 16)
        {
            string rt = CppType(model.GetTypeInfo(sx).Type);
            var body = new StringBuilder();
            for (int i = 0; i < n; i++) body.Append("if (").Append(arms[i].cond).Append(") return ").Append(arms[i].val).Append("; ");
            return "(" + Cap(sx) + "() -> " + rt + " { auto " + v + " = " + E(sx.GoverningExpression) + "; " + body + "return " + res + "; }())";
        }
        for (int i = n - 1; i >= 0; i--) res = "((" + arms[i].cond + ") ? (" + arms[i].val + ") : (" + res + "))";
        return "(" + Cap(sx) + "() { auto " + v + " = " + E(sx.GoverningExpression) + "; return " + res + "; }())";
    }

    // $"text {x} text"  ==>  (cs::String("") + cs::String("text ") + cs::ToStr(x) + ...)
    string Interp(InterpolatedStringExpressionSyntax s)
    {
        var parts = new List<string>();
        foreach (var c in s.Contents)
        {
            if (c is InterpolatedStringTextSyntax tx) parts.Add("cs::String(\"" + Esc(tx.TextToken.ValueText, false) + "\")");
            else if (c is InterpolationSyntax ip)
            {
                string piece = ip.FormatClause != null
                    ? "cs::Fmt(" + E(ip.Expression) + ", cs::String(\"" + Esc(ip.FormatClause.FormatStringToken.ValueText, false) + "\"))"
                    : "cs::ToStr(" + E(ip.Expression) + ")";
                if (ip.AlignmentClause != null) piece = "cs::Align(" + piece + ", " + E(ip.AlignmentClause.Value) + ")";
                parts.Add(piece);
            }
        }
        if (parts.Count == 0) return "cs::String(\"\")";
        return "(cs::String(\"\") + " + string.Join(" + ", parts) + ")";
    }

    // the C++ spelling of default(T) / the 'default' literal
    string DefaultOf(ITypeSymbol t, SyntaxNode n)
    {
        if (t != null && t.TypeKind == TypeKind.Error && t is INamedTypeSymbol && t.Name.Length > 0) return IsXnaPtr((INamedTypeSymbol)t) ? "nullptr" : CppType(t) + "{}";   // default(Color): the Vita shim defines Color by value
        if (t == null || t.TypeKind == TypeKind.Error) return Todo("DefaultLiteralExpression", n);
        if (t.SpecialType == SpecialType.System_String) return "cs::String(nullptr)";
        if (IsRef(t)) return "nullptr";
        return CppType(t) + "{}";
    }

    string Lit(LiteralExpressionSyntax l)
    {
        switch (l.Kind())
        {
            case SyntaxKind.DefaultLiteralExpression:
                {
                    var ti = model.GetTypeInfo(l);
                    return DefaultOf(ti.ConvertedType ?? ti.Type, l);
                }
            case SyntaxKind.NullLiteralExpression: return "nullptr";
            case SyntaxKind.TrueLiteralExpression: return "true";
            case SyntaxKind.FalseLiteralExpression: return "false";
            case SyntaxKind.StringLiteralExpression: return "cs::String(\"" + Esc(l.Token.ValueText, false) + "\")";
            case SyntaxKind.CharacterLiteralExpression: return "u'" + Esc(l.Token.ValueText, true) + "'";
            case SyntaxKind.NumericLiteralExpression: return Num(l.Token.Text);
            default: return Todo(l.Kind().ToString(), l);
        }
    }

    // ---------- boxing helpers ----------
    static ExpressionSyntax Unparen(ExpressionSyntax e)
    {
        while (e is ParenthesizedExpressionSyntax p) e = p.Expression;
        return e;
    }

    bool IsUserStruct(ITypeSymbol t) => t != null && t.TypeKind == TypeKind.Struct && IsUser(t) && t.OriginalDefinition.SpecialType != SpecialType.System_Nullable_T;

    // a user struct used where a reference type (object, interface, ValueType) is expected = boxing
    bool NeedsBox(ExpressionSyntax e)
    {
        var ti = model.GetTypeInfo(e);
        return IsUserStruct(ti.Type) && ti.ConvertedType != null && ti.ConvertedType.IsReferenceType;
    }

    static bool IsNullLit(ExpressionSyntax e) => Unparen(e) is LiteralExpressionSyntax l && l.IsKind(SyntaxKind.NullLiteralExpression);

    bool IsStructBoxCast(ExpressionSyntax e) =>
        Unparen(e) is CastExpressionSyntax c && IsUserStruct(model.GetTypeInfo(c.Expression).Type) && (model.GetTypeInfo(c.Type).Type?.IsReferenceType ?? false);

    string HeapBox(ExpressionSyntax e)
    {
        var ti = model.GetTypeInfo(e);
        // a struct that implements a user interface derives from it in C++, so it is boxed by copying it to the heap
        if (ti.ConvertedType != null && ti.ConvertedType.TypeKind == TypeKind.Interface && IsUser(ti.ConvertedType))
            return "new " + CppType(ti.Type) + "(" + E0(e) + ")";
        return "new cs::Boxed<" + CppType(ti.Type) + ">(" + E0(e) + ")";
    }

    // ---------- expressions ----------
    string E(ExpressionSyntax e)
    {
        if (e == null) return "";
        var u = Unparen(e);
        if (!inHeader && !(u is LiteralExpressionSyntax))
        {
            var tiConv = model.GetTypeInfo(u);
            if (tiConv.Type is INamedTypeSymbol cvA0 && tiConv.ConvertedType is INamedTypeSymbol cvB0 && cvA0.TypeKind == TypeKind.Class && (cvB0.TypeKind == TypeKind.Class || cvB0.TypeKind == TypeKind.Interface) &&
                IsUser(cvA0) && IsUser(cvB0) && !SymbolEqualityComparer.Default.Equals(cvA0, cvB0)) { Need(cvA0, true); Need(cvB0, true); }
        }
        if (!inHeader && u is BinaryExpressionSyntax ubo && model.GetSymbolInfo(ubo).Symbol is IMethodSymbol uso && uso.MethodKind == MethodKind.UserDefinedOperator && IsUser(uso) && uso.ContainingType.TypeKind == TypeKind.Struct)
            Need(uso.ContainingType, true);   // struct operators are free functions declared in the struct's own header
        if (!(u is CastExpressionSyntax) && NeedsBox(u)) return HeapBox(u);
        if (!(u is CastExpressionSyntax))
        {
            var cv = model.GetConversion(u);
            if (cv.IsUserDefined && cv.MethodSymbol != null && IsUser(cv.MethodSymbol)) return ConvOp(cv.MethodSymbol, E0(u));
        }
        return E0(e);
    }

    static string ConvName(IMethodSymbol m) => (m.Name == "op_Implicit" ? "op_Implicit_" : "op_Explicit_") + new string(m.ReturnType.Name.Where(char.IsLetterOrDigit).ToArray());

    string ConvOp(IMethodSymbol m, string inner)
    {
        Need(m.ContainingType, true);
        return CName(m.ContainingType) + "::" + ConvName(m) + "(" + inner + ")";
    }

    string IsValueTypeExpr(TypeOfExpressionSyntax tox)
    {
        var tt = model.GetTypeInfo(tox.Type).Type;
        if (tt is ITypeParameterSymbol) return "(!std::is_pointer<" + tt.Name + ">::value && !std::is_same<" + tt.Name + ", cs::String>::value)";
        return tt != null && tt.IsValueType ? "true" : "false";
    }

    string E0(ExpressionSyntax e)
    {
        switch (e)
        {
            case LiteralExpressionSyntax l: return Lit(l);
            case ParenthesizedExpressionSyntax p: return "(" + E(p.Expression) + ")";
            case ThisExpressionSyntax: return curIsStruct ? "(*this)" : "this";
            case ConditionalAccessExpressionSyntax ca: return CondAccess(ca, null);
            case MemberBindingExpressionSyntax mb: return CondBinding(mb);
            case IsPatternExpressionSyntax ip: return IsPattern(ip);
            case SimpleNameSyntax id: return Ident(id);
            case MemberAccessExpressionSyntax mv when mv.Expression is TypeOfExpressionSyntax tox && mv.Name.Identifier.Text == "IsValueType": return IsValueTypeExpr(tox);
            case MemberAccessExpressionSyntax m: return Member(m);
            case InvocationExpressionSyntax inv: return Invoke(inv);
            case ObjectCreationExpressionSyntax oc: return Create(oc, oc.ArgumentList, oc.Initializer);
            case ImplicitObjectCreationExpressionSyntax io: return Create(io, io.ArgumentList, io.Initializer);
            case ArrayCreationExpressionSyntax ac: return NewArray(ac);
            case ImplicitArrayCreationExpressionSyntax iac:
                {
                    var iat = model.GetTypeInfo(iac).Type as IArrayTypeSymbol;
                    return iat == null ? Todo("ArrayCreation", iac) : MakeArray(iat, default(SeparatedSyntaxList<ExpressionSyntax>), iac.Initializer, iac);
                }
            case InitializerExpressionSyntax ie when ie.IsKind(SyntaxKind.ArrayInitializerExpression): return ArrayInit(ie);
            case InterpolatedStringExpressionSyntax istr: return Interp(istr);
            case SwitchExpressionSyntax sx: return SwitchExpr(sx);
            case ParenthesizedLambdaExpressionSyntax plam: return Lambda(plam);
            case SimpleLambdaExpressionSyntax slam: return Lambda(slam);
            case RefExpressionSyntax rex: return E(rex.Expression);
            case BinaryExpressionSyntax b: return Binary(b);
            case PrefixUnaryExpressionSyntax pu: return Prefix(pu);
            case PostfixUnaryExpressionSyntax po:
                {
                    if (po.OperatorToken.IsKind(SyntaxKind.PlusPlusToken) || po.OperatorToken.IsKind(SyntaxKind.MinusMinusToken))
                    {
                        string pi = PropIncDec(po.Operand, po.OperatorToken.Text.Substring(0, 1), po);
                        if (pi != null) return pi;
                    }
                    return "(" + E(po.Operand) + po.OperatorToken.Text + ")";
                }
            case AssignmentExpressionSyntax a: return Assign(a);
            case ConditionalExpressionSyntax c: return "(" + E(c.Condition) + " ? " + E(c.WhenTrue) + " : " + E(c.WhenFalse) + ")";
            case CastExpressionSyntax cast:
                {
                    if (model.GetSymbolInfo(cast).Symbol is IMethodSymbol cvm && cvm.MethodKind == MethodKind.Conversion && IsUser(cvm)) return ConvOp(cvm, E(cast.Expression));
                    if (Unparen(cast.Expression) is InvocationExpressionSyntax epi && model.GetSymbolInfo(epi).Symbol is IMethodSymbol epm && epm.Name == "Parse" && epm.ContainingType?.ToDisplayString() == "System.Enum") return E(epi);
                    var tgt = model.GetTypeInfo(cast.Type).Type;
                    var src = model.GetTypeInfo(cast.Expression).Type;
                    if (tgt is INamedTypeSymbol nlt && nlt.Name == "Nullable" && nlt.Arity == 0) return E(cast.Expression);   // the decompiler's "(Nullable)x" for a Nullable<T> argument: the shim's templates take any type
                    // (Struct)(object)iface : drop the (object) hop, the interface pointer unboxes directly (user interfaces do not derive from cs::Object)
                    if (Unparen(cast.Expression) is CastExpressionSyntax hop && tgt != null && tgt.IsValueType && model.GetTypeInfo(hop.Type).Type?.SpecialType == SpecialType.System_Object &&
                        model.GetTypeInfo(hop.Expression).Type is INamedTypeSymbol hopI && hopI.TypeKind == TypeKind.Interface && IsUser(hopI))
                        return "cs::Unbox<" + CppType(tgt) + ">(" + E(hop.Expression) + ")";
                    if (IsUserStruct(src) && tgt != null && tgt.IsReferenceType) return HeapBox(Unparen(cast.Expression));   // (object)structValue
                    if (tgt != null && tgt.SpecialType == SpecialType.System_Object && src != null && src.IsValueType && src.TypeKind != TypeKind.Error && !(src is ITypeParameterSymbol) && !IsUser(src) && src.OriginalDefinition.SpecialType != SpecialType.System_Nullable_T)
                        return "new cs::Boxed<" + CppType(src) + ">(" + E(cast.Expression) + ")";   // (object)0.0
                    if (tgt != null && tgt.IsValueType && !(tgt is ITypeParameterSymbol) && tgt.TypeKind != TypeKind.Pointer && src != null && src.IsReferenceType && src.TypeKind != TypeKind.Error && src.SpecialType != SpecialType.System_String) return "cs::Unbox<" + CppType(tgt) + ">(" + E(cast.Expression) + ")";   // (Struct)obj
                    return "static_cast<" + CppType(tgt) + ">(" + E(cast.Expression) + ")";
                }
            case ElementAccessExpressionSyntax ea: return Element(ea);
            case DefaultExpressionSyntax d:
                {
                    return DefaultOf(model.GetTypeInfo(d.Type).Type, d);
                }
            case PredefinedTypeSyntax: return CppType(model.GetTypeInfo(e).Type);
            default: return Todo(e.Kind().ToString(), e);
        }
    }

    string Ident(SimpleNameSyntax id)
    {
        var sym = model.GetSymbolInfo(id).Symbol;
        string n = Safe(id.Identifier.Text);
        // 'unresolvedEvent += Method': overload resolution against the unknown delegate type fails, so the binder only offers candidates; it is still a method-group handler
        if (sym == null && id.Parent is AssignmentExpressionSyntax mha && mha.Right == id && (mha.OperatorToken.Text == "+=" || mha.OperatorToken.Text == "-="))
        {
            var cm = model.GetSymbolInfo(id).CandidateSymbols.OfType<IMethodSymbol>().FirstOrDefault();
            if (cm != null) { NeedSym(cm); return MethodGroupLambda(OuterQual(cm) + MethodName(cm), id); }
        }
        if (sym is IFieldSymbol cf0 && cf0.Type.TypeKind != TypeKind.Enum && cf0.ContainingType != null && cf0.ContainingType.TypeKind != TypeKind.Enum && TryConstField(cf0, out var cv0)) return ConstLit(cv0);
        NeedSym(sym);
        string oq = OuterQual(sym);
        if (oq == "" && inFreeOp && curType != null && sym != null && sym.IsStatic && IsUser(sym) && (sym is IMethodSymbol || sym is IFieldSymbol || sym is IPropertySymbol) &&
            SymbolEqualityComparer.Default.Equals(sym.ContainingType, curType) && !(id.Parent is MemberAccessExpressionSyntax pm2 && pm2.Name == id))
            oq = CName(curType) + "::";
        if (oq == "" && curType != null && curType.Arity > 0 && sym != null && !sym.IsStatic && sym.ContainingType != null &&
            (sym is IFieldSymbol || sym is IPropertySymbol || sym is IMethodSymbol) &&
            !SymbolEqualityComparer.Default.Equals(sym.ContainingType.OriginalDefinition, curType.OriginalDefinition) &&
            !(id.Parent is MemberAccessExpressionSyntax pm && pm.Name == id) && !(id.Parent is MemberBindingExpressionSyntax) &&
            sym.ContainingType.TypeKind != TypeKind.Interface &&
            curType.AllInterfaces.All(i => !SymbolEqualityComparer.Default.Equals(i.OriginalDefinition, sym.ContainingType.OriginalDefinition)))
            oq = "this->";
        if (sym is IPropertySymbol p)
        {
            if (IsUser(p)) return oq + (IsAuto(p) ? n : "get_" + n + "()");
            return n + "()";
        }
        if (sym is INamedTypeSymbol t) return StaticTypeName(t);
        if (sym is IMethodSymbol msym) return IsMethodGroupToDelegate(id) ? MethodGroupLambda(oq + MethodName(msym), id) : oq + MethodName(msym);
        if (sym is IFieldSymbol) return oq + n;
        if (sym == null && n.Length > 0 && char.IsUpper(n[0])) st.Add(st.Unresolved, n);
        return n;
    }

    // a static member of an enclosing type, used by name from a (flattened) nested type, needs 'Outer::'
    string OuterQual(ISymbol sym)
    {
        if (curType == null || sym == null || !sym.IsStatic || !IsUser(sym) || sym.ContainingType == null) return "";
        for (var o = curType.ContainingType; o != null; o = o.ContainingType)
            if (SymbolEqualityComparer.Default.Equals(o, sym.ContainingType)) { usedOuter = true; return CName(o) + "::"; }
        return "";
    }

    // a bare method name used as a delegate value (Handler h = Method; new Handler(Method)) becomes a forwarding lambda
    bool IsMethodGroupToDelegate(ExpressionSyntax e)
    {
        if (e.Parent is InvocationExpressionSyntax inv && inv.Expression == e) return false;
        // 'unresolvedEvent += Method' : the event type is an error type, so the method group has no delegate type; it is still a handler
        if (e.Parent is AssignmentExpressionSyntax ha && ha.Right == e && (ha.OperatorToken.Text == "+=" || ha.OperatorToken.Text == "-=") && (model.GetSymbolInfo(e).Symbol is IMethodSymbol || model.GetSymbolInfo(e).CandidateSymbols.Any(c => c is IMethodSymbol))) return true;
        var conv = model.GetTypeInfo(e).ConvertedType;
        return conv != null && conv.TypeKind == TypeKind.Delegate;
    }

    static bool IsNonLocalStatic(SyntaxNode n)
    {
        if (n.Ancestors().Any(a => a is BaseMethodDeclarationSyntax || a is AccessorDeclarationSyntax || a is ArrowExpressionClauseSyntax || a is LocalFunctionStatementSyntax || a is AnonymousFunctionExpressionSyntax)) return false;
        return n.Ancestors().Any(a => (a is FieldDeclarationSyntax f && f.Modifiers.Any(SyntaxKind.StaticKeyword)) || (a is PropertyDeclarationSyntax p && p.Modifiers.Any(SyntaxKind.StaticKeyword) && p.Initializer != null));
    }
    // capture-default for an emitted lambda: a lambda outside any function (static initializer) cannot have one
    static string Cap(SyntaxNode n, string dflt = "[&]") => IsNonLocalStatic(n) ? "[]" : dflt;

    static string MethodGroupLambda(string callee, SyntaxNode n = null) => (n != null ? Cap(n, "[=]") : "[=]") + "(auto&&... a_) { return " + callee + "(std::forward<decltype(a_)>(a_)...); }";

    // C# lets 'M(ref int x)' and 'M(int x)' coexist (the call site says 'ref'); in C++ they would be ambiguous,
    // so the by-reference one is renamed M_ref (the declaration and every call site use this name).
    string MethodName(IMethodSymbol m)
    {
        m = m.OriginalDefinition;
        string n = Safe(m.Name);
        if (IsUser(m) && m.MethodKind == MethodKind.Ordinary && m.DeclaringSyntaxReferences.FirstOrDefault()?.GetSyntax() is MethodDeclarationSyntax mds && mds.Modifiers.Any(SyntaxKind.NewKeyword)) n += "_new";
        if (m.MethodKind != MethodKind.Ordinary || !IsUser(m) || !m.Parameters.Any(p => p.RefKind != RefKind.None)) return n;
        var root = m; while (root.OverriddenMethod != null && IsUser(root.OverriddenMethod)) root = root.OverriddenMethod.OriginalDefinition;
        bool twin = false;
        for (var ct = root.ContainingType; ct != null && !twin; ct = ct.BaseType)
            twin = ct.GetMembers(m.Name).OfType<IMethodSymbol>().Any(o =>
                !SymbolEqualityComparer.Default.Equals(o, root) && o.Parameters.Length == m.Parameters.Length && !o.Parameters.Any(p => p.RefKind != RefKind.None));
        return twin ? n + "_ref" : n;
    }

    // receiver prefix for "x.member": "x->", "x.", or "Type::"
    string Recv(ExpressionSyntax x)
    {
        if (x is ThisExpressionSyntax) return "this->";
        if (x is BaseExpressionSyntax)
        {
            var bt = model.GetTypeInfo(x).Type as INamedTypeSymbol;
            return (bt != null ? StaticTypeName(bt) : TodoCount("BaseType")) + "::";
        }
        // ((Game)this).Draw(gt): the decompiler's spelling of base.Draw(gt); a virtual call through the cast would recurse into the override
        if (Unparen(x) is CastExpressionSyntax bce && Unparen(bce.Expression) is ThisExpressionSyntax && curType != null)
        {
            var bct = model.GetTypeInfo(bce.Type).Type as INamedTypeSymbol;
            if (bct != null && bct.TypeKind == TypeKind.Error && ShimBases.Contains(bct.Name)) return XnaName(bct.Name) + "::";
            if (bct != null && IsUser(bct) && bct.TypeKind == TypeKind.Class && !SymbolEqualityComparer.Default.Equals(bct, curType))
            { for (var b0 = curType.BaseType; b0 != null; b0 = b0.BaseType) if (SymbolEqualityComparer.Default.Equals(b0, bct)) return CName(bct) + "::"; }
        }
        var s = model.GetSymbolInfo(x).Symbol;
        if (s is INamedTypeSymbol nt) return StaticTypeName(nt) + "::";
        if (s == null && x is IdentifierNameSyntax id && id.Identifier.Text.Length > 0 && char.IsUpper(id.Identifier.Text[0]))
        {
            st.Add(st.Unresolved, id.Identifier.Text);
            return id.Identifier.Text + "::";
        }
        var t = model.GetTypeInfo(x).Type;
        var rx = E(x);
        if (x is ObjectCreationExpressionSyntax || x is ImplicitObjectCreationExpressionSyntax || x is CastExpressionSyntax) rx = "(" + rx + ")";
        bool tpRef = t is ITypeParameterSymbol tps && (tps.HasReferenceTypeConstraint || tps.ConstraintTypes.Any(c => c.TypeKind == TypeKind.Class || c.TypeKind == TypeKind.Interface));
        // the type of an expression built from an unresolved (MonoGame) member is unknown, so pointer or value is decided by C++: cs::Arrow(x)->m works for both
        if (t != null && t.TypeKind == TypeKind.Error && !IsXnaPtr(t) && (t.Name.Length == 0 || !char.IsLetter(t.Name[0])) && (x is MemberAccessExpressionSyntax || x is InvocationExpressionSyntax || x is ElementAccessExpressionSyntax))
            return "cs::Arrow(" + rx + ")->";
        return rx + (IsRef(t) || tpRef ? "->" : ".");
    }

    // ---------- a?.b, is, as ----------
    static bool SideEffectFree(ExpressionSyntax x)
    {
        x = Unparen(x);
        switch (x)
        {
            case IdentifierNameSyntax: case ThisExpressionSyntax: case MemberBindingExpressionSyntax: return true;
            case MemberAccessExpressionSyntax m: return SideEffectFree(m.Expression);
            default: return false;
        }
    }

    // a?.M(args)  ==>  (a != nullptr ? a->M(args) : <orElse>)   (the receiver is repeated, so it must be side-effect free)
    string CondAccess(ConditionalAccessExpressionSyntax ca, string orElse)
    {
        var rt = model.GetTypeInfo(ca.Expression).Type;
        var resT = model.GetTypeInfo(ca).Type;
        bool isDelegate = rt != null && rt.TypeKind == TypeKind.Delegate;
        if (!(IsRef(rt) || isDelegate)) return Todo("ConditionalAccess", ca);
        if (!inHeader && rt is INamedTypeSymbol crt && IsUser(crt) && crt.TypeKind == TypeKind.Class) Need(crt, true);   // a?.M() dereferences a: the class must be complete
        // a receiver that is a call (or anything with side effects) is evaluated once into a temporary
        bool temp = !SideEffectFree(ca.Expression);
        string tv = "c" + (finCounter++) + "_";
        string r = temp ? tv : E(ca.Expression);
        string saved = condRecv, savedCallee = condCallee;
        condRecv = r + "->";
        condCallee = isDelegate ? r : null;
        string body = E(ca.WhenNotNull);
        condRecv = saved; condCallee = savedCallee;
        string core;
        if (resT == null || resT.SpecialType == SpecialType.System_Void || ca.Parent is ExpressionStatementSyntax)
            core = "(" + r + " != nullptr ? (void)(" + body + ") : (void)0)";
        else if (orElse != null) core = "(" + r + " != nullptr ? " + body + " : " + orElse + ")";
        else if (resT.SpecialType == SpecialType.System_String) core = "(" + r + " != nullptr ? " + body + " : cs::String(nullptr))";
        else if (IsRef(resT)) core = "(" + r + " != nullptr ? " + body + " : nullptr)";
        else return Todo("NullableConditionalAccess", ca);
        return temp ? "(" + Cap(ca) + "() { auto " + tv + " = " + E(ca.Expression) + "; return " + core + "; }())" : core;
    }

    // the ".Name" part of a?.Name
    string CondBinding(MemberBindingExpressionSyntax mb)
    {
        if (condRecv == null) return Todo("MemberBinding", mb);
        var sym = model.GetSymbolInfo(mb).Symbol;
        NeedSym(sym);
        string name = Safe(mb.Name.Identifier.Text);
        if (sym is IPropertySymbol p) name = IsUser(p) ? (IsAuto(p) ? name : "get_" + name + "()") : name + "()";
        if (sym is IMethodSymbol msym) name = MethodName(msym);
        if (sym != null && !IsUser(sym) && sym.ContainingType != null && !(sym is IMethodSymbol))
            st.Add(st.LibUse, sym.ContainingType.Name + "." + sym.Name);
        return condRecv + name;
    }

    // C++ type to dynamic_cast to for 'is T' / 'as T' / 'is T t'; null when the target type is not supported yet
    string CastTarget(TypeSyntax ts)
    {
        if (ts == null) return null;
        var t = model.GetTypeInfo(ts).Type as INamedTypeSymbol;
        if (t != null && t.TypeKind == TypeKind.Error && IsXnaPtr(t)) return CppType(t);   // unresolved XNA class: Name* (the Vita shim defines it)
        if (t == null || !IsUser(t)) return null;
        if (t.TypeKind == TypeKind.Class || t.TypeKind == TypeKind.Interface) return CppType(t);              // N*
        if (t.TypeKind == TypeKind.Struct) return "cs::Boxed<" + CppType(t) + ">*";                            // boxed struct
        return null;
    }

    string IsType(BinaryExpressionSyntax b)
    {
        string target = CastTarget(b.Right as TypeSyntax);
        if (target == null)
        {
            var vt = model.GetTypeInfo(b.Right).Type;
            if (vt != null && vt.IsValueType && vt.TypeKind != TypeKind.Error && !(vt is ITypeParameterSymbol))   // obj is KeyCode / int / enum: boxed as cs::Boxed<T>
                return "(dynamic_cast<cs::Boxed<" + CppType(vt) + ">*>(" + E(b.Left) + ") != nullptr)";
            return Todo("IsExpression", b);
        }
        return "(dynamic_cast<" + target + ">(" + E(b.Left) + ") != nullptr)";
    }

    string AsType(BinaryExpressionSyntax b)
    {
        string target = CastTarget(b.Right as TypeSyntax);
        if (target == null || target.StartsWith("cs::Boxed")) return Todo("AsExpression", b);
        return "dynamic_cast<" + target + ">(" + E(b.Left) + ")";
    }

    // x is null / x is not null / x is T name
    string IsPattern(IsPatternExpressionSyntax ip)
    {
        var pat = ip.Pattern;
        bool negate = false;
        if (pat is UnaryPatternSyntax up && up.OperatorToken.IsKind(SyntaxKind.NotKeyword)) { negate = true; pat = up.Pattern; }
        if (pat is ConstantPatternSyntax cp && IsNullLit(cp.Expression))
            return "(" + E(ip.Expression) + (negate ? " != nullptr)" : " == nullptr)");
        if (!negate && pat is DeclarationPatternSyntax dp0 && dp0.Designation is SingleVariableDesignationSyntax sv0
            && model.GetTypeInfo(ip.Expression).Type?.SpecialType == SpecialType.System_Object)
        {
            // 'object is int n' / 'is string s' / 'is byte[] a' / 'is char c': values are boxed as cs::Boxed<T>, arrays are runtime classes
            var pt = model.GetTypeInfo(dp0.Type).Type;
            if (pt != null && pt.TypeKind != TypeKind.Error && !(pt is INamedTypeSymbol un0 && IsUser(un0)) && !(pt is ITypeParameterSymbol))
            {
                string nm0 = Safe(sv0.Identifier.Text);
                string x0 = E(ip.Expression);
                if (pt is IArrayTypeSymbol)
                {
                    pending.Add(CppType(pt) + " " + nm0 + " = nullptr;");
                    return "((" + nm0 + " = dynamic_cast<" + CppType(pt) + ">(" + x0 + ")) != nullptr)";
                }
                if (pt.IsValueType || pt.SpecialType == SpecialType.System_String)
                {
                    pending.Add(CppType(pt) + " " + nm0 + "{};");
                    return "cs::UnboxTo(" + x0 + ", " + nm0 + ")";
                }
            }
        }
        if (!negate && pat is DeclarationPatternSyntax dp && dp.Designation is SingleVariableDesignationSyntax sv)
        {
            var t = model.GetTypeInfo(dp.Type).Type as INamedTypeSymbol;
            if (t != null && IsUser(t) && t.Arity == 0)
            {
                string name = Safe(sv.Identifier.Text);
                string x = E(ip.Expression);
                if (t.TypeKind == TypeKind.Struct)
                {
                    pending.Add(CppType(t) + " " + name + "{};");
                    return "cs::UnboxTo(" + x + ", " + name + ")";
                }
                if (t.TypeKind == TypeKind.Class || t.TypeKind == TypeKind.Interface)
                {
                    pending.Add(CppType(t) + " " + name + " = nullptr;");
                    return "((" + name + " = dynamic_cast<" + CppType(t) + ">(" + x + ")) != nullptr)";
                }
            }
        }
        if (pat is RecursivePatternSyntax rp && rp.Type != null && rp.PositionalPatternClause == null && rp.PropertyPatternClause != null)
        {
            var rt = model.GetTypeInfo(rp.Type).Type as INamedTypeSymbol;
            if (rt != null && IsUser(rt) && rt.Arity == 0 && rt.TypeKind == TypeKind.Class)
            {
                string tmp = "rp" + (finCounter++) + "_";
                pending.Add(CppType(rt) + " " + tmp + " = nullptr;");
                var conds = new List<string> { "((" + tmp + " = dynamic_cast<" + CppType(rt) + ">(" + E(ip.Expression) + ")) != nullptr)" };
                bool ok = true;
                foreach (var sp in rp.PropertyPatternClause.Subpatterns)
                {
                    var msym = sp.ExpressionColon is NameColonSyntax ncs ? model.GetSymbolInfo(ncs.Name).Symbol : sp.ExpressionColon is ExpressionColonSyntax ecs ? model.GetSymbolInfo(ecs.Expression).Symbol : null;
                    string acc = null; ITypeSymbol mty = null;
                    if (msym is IFieldSymbol mf) { acc = tmp + "->" + Safe(mf.Name); mty = mf.Type; }
                    else if (msym is IPropertySymbol mp && IsUser(mp)) { acc = IsAuto(mp) ? tmp + "->" + Safe(mp.Name) : tmp + "->get_" + Safe(mp.Name) + "()"; mty = mp.Type; }
                    if (acc == null) { ok = false; break; }
                    if (sp.Pattern is VarPatternSyntax vp && vp.Designation is SingleVariableDesignationSyntax vd)
                    {
                        string vn = Safe(vd.Identifier.Text);
                        pending.Add(CppType(mty) + " " + vn + "{};");
                        conds.Add("((" + vn + " = " + acc + "), true)");
                    }
                    else if (sp.Pattern is ConstantPatternSyntax kp) conds.Add("(" + acc + " == " + E(kp.Expression) + ")");
                    else { ok = false; break; }
                }
                if (ok)
                {
                    string all = "(" + string.Join(" && ", conds) + ")";
                    return negate ? "(!" + all + ")" : all;
                }
            }
        }
        return Todo("IsPatternExpression", ip);
    }

    // a user class deriving (directly or not) from a runtime List
    static bool ListDerived(ITypeSymbol t)
    {
        for (var b = t?.BaseType; b != null; b = b.BaseType)
            if (b.Name == "List" && b.ContainingNamespace?.ToDisplayString() == "System.Collections.Generic") return true;
        return false;
    }

    string Member(MemberAccessExpressionSyntax m)
    {
        var sym = model.GetSymbolInfo(m).Symbol;
        string name = Safe(m.Name.Identifier.Text);
        // explicit type arguments survive where C++ cannot deduce them: a call on an unresolved (MonoGame) object, e.g. Content.Load<LevelMgr>(...), and Array.Empty<T>()
        if (m.Name is GenericNameSyntax gnm && (sym == null || (sym is IMethodSymbol gms && gms.ContainingType?.Name == "Array" && gms.Name == "Empty")))
            name += "<" + string.Join(", ", gnm.TypeArgumentList.Arguments.Select(a0 => CppType(model.GetTypeInfo(a0).Type))) + ">";
        if (sym is INamedTypeSymbol nts) return StaticTypeName(nts);
        if (sym is IFieldSymbol f && (f.HasConstantValue || IsUser(f)) && (!IsUser(f) || (f.Type.TypeKind != TypeKind.Enum && f.ContainingType != null && f.ContainingType.TypeKind != TypeKind.Enum)) && TryConstField(f, out var cv1)) return ConstLit(cv1);
        NeedSym(sym);
        if (sym != null && !IsUser(sym) && sym.ContainingType != null && !(sym is IMethodSymbol))
            st.Add(st.LibUse, sym.ContainingType.Name + "." + sym.Name);
        { var rt0 = model.GetTypeInfo(m.Expression).Type as INamedTypeSymbol; if (rt0 != null && IsUser(rt0) && !(sym is INamedTypeSymbol)) Need(rt0, true); }
        var lt = model.GetTypeInfo(m.Expression).Type;
        if (lt != null && lt.SpecialType == SpecialType.System_String && sym is IPropertySymbol)
            return "cs::Str::" + m.Name.Identifier.Text + "(" + E(m.Expression) + ")";
        string recv = Recv(m.Expression);
        if (sym is IPropertySymbol p) name = IsUser(p) ? (IsAuto(p) ? name : "get_" + name + "()") : name + "()";
        if (sym is IMethodSymbol msym)
        {
            name = MethodName(msym);
            if (IsMethodGroupToDelegate(m)) return MethodGroupLambda(recv + name, m);
        }
        return recv + name;
    }

    // stackBox: box a struct argument in a stack temporary (only safe when the callee does not keep it, e.g. Equals)
    string Arg(ArgumentSyntax a, bool stackBox = false)
    {
        // out var x / out T x / out _  ==>  the variable is declared just before the statement, the argument is its name
        if (a.Expression is DeclarationExpressionSyntax de)
        {
            ITypeSymbol dt; string dn;
            if (de.Designation is SingleVariableDesignationSyntax sv)
            {
                dt = (model.GetDeclaredSymbol(sv) as ILocalSymbol)?.Type;
                dn = Safe(sv.Identifier.Text);
            }
            else { dt = model.GetTypeInfo(de).Type; dn = "discard" + (finCounter++) + "_"; }
            if (dt == null) return Todo("OutVarDeclaration", de);
            pending.Add(CppType(dt) + " " + dn + "{};");
            return dn;
        }
        if (a.Expression is IdentifierNameSyntax dis && dis.Identifier.Text == "_" && model.GetSymbolInfo(dis).Symbol is IDiscardSymbol)
        {
            var dt2 = model.GetTypeInfo(dis).Type;
            if (dt2 == null) return Todo("OutVarDeclaration", dis);
            string dn2 = "discard" + (finCounter++) + "_";
            pending.Add(CppType(dt2) + " " + dn2 + "{};");
            return dn2;
        }
        var u = Unparen(a.Expression);
        if (stackBox && !(u is CastExpressionSyntax) && NeedsBox(u))
            return "cs::BoxTmp(cs::Boxed<" + CppType(model.GetTypeInfo(u).Type) + ">(" + E0(u) + "))";
        if (ifaceArgs && !(u is CastExpressionSyntax) && NeedsBox(u))
        {
            var tiI = model.GetTypeInfo(u);
            if (tiI.ConvertedType != null && tiI.ConvertedType.TypeKind == TypeKind.Interface && IsUser(tiI.ConvertedType))
            {
                string ct = CppType(tiI.Type);
                return "cs::TmpPtr<" + ct + ">(" + ct + "(" + E0(u) + "))";
            }
        }
        return E(a.Expression);
    }

    // C++ text for a parameter's default value (used to fill a skipped optional parameter when a call names a later one)
    string DefaultArg(IParameterSymbol p)
    {
        if (!p.HasExplicitDefaultValue) return null;
        var v = p.ExplicitDefaultValue;
        var t = p.Type;
        if (v == null) return t.SpecialType == SpecialType.System_String ? "cs::String(nullptr)" : (IsRef(t) ? "nullptr" : CppType(t) + "{}");
        if (t.TypeKind == TypeKind.Enum) return "static_cast<" + CppType(t) + ">(" + ConstLit(v) + ")";
        return ConstLit(v);
    }

    // Argument list in parameter order. Named arguments are mapped to their parameter position; a skipped optional
    // parameter gets its default value spelled out. Anything we cannot map becomes a TODO (never silently reordered).
    bool NeedsPrimBox(ExpressionSyntax e, ITypeSymbol t) =>
        t != null && !IsNullLit(e) && !IsUserStruct(t) && t.TypeKind != TypeKind.TypeParameter && (t.IsValueType || t.SpecialType == SpecialType.System_String);

    // explicit conversion of a numeric/enum argument to the parameter type, so overloaded calls and int->enum literals resolve in C++
    string ArgCast(string code, ArgumentSyntax a, IMethodSymbol sym, int i, bool overloaded)
    {
        if (sym == null || i >= sym.Parameters.Length || sym.Parameters.Length == 0) return code;
        var p = sym.Parameters[i];
        if (p.RefKind != RefKind.None || p.IsParams) return code;
        var pt = p.Type;
        var at = model.GetTypeInfo(a.Expression).Type;
        if (at == null || SymbolEqualityComparer.Default.Equals(at, pt)) return code;
        bool pNum = pt.SpecialType >= SpecialType.System_Boolean && pt.SpecialType <= SpecialType.System_Double && pt.SpecialType != SpecialType.System_String;
        bool aNum = (at.SpecialType >= SpecialType.System_Boolean && at.SpecialType <= SpecialType.System_Double) || at.SpecialType == SpecialType.System_IntPtr || at.SpecialType == SpecialType.System_UIntPtr;
        if (IsUser(sym) && pt.SpecialType == SpecialType.System_Object && NeedsPrimBox(a.Expression, at)) return "new cs::Boxed<" + CppType(at) + ">(" + code + ")";
        if (pt.TypeKind == TypeKind.Enum && aNum) return "static_cast<" + CppType(pt) + ">(" + code + ")";
        if (overloaded && pNum && aNum) return "static_cast<" + CppType(pt) + ">(" + code + ")";
        return code;
    }

    // while the arguments of a call to a user method/constructor are translated, a user struct passed for a user interface parameter
    // (SexyTransform2D -> SexyMatrix3, SexyVertex2D -> SexyVertex) is copied to a temporary that lives until the end of the call expression
    // instead of a never-freed heap copy. Nothing in the game keeps such an interface argument (the matrix stack stores SexyTransform2D by value).
    bool ifaceArgs;
    string Args(ArgumentListSyntax al, IMethodSymbol sym, bool stackBox = false)
    {
        bool saved = ifaceArgs;
        ifaceArgs = sym != null && IsUser(sym);
        try { return ArgsCore(al, sym, stackBox); }
        finally { ifaceArgs = saved; }
    }

    string ArgsCore(ArgumentListSyntax al, IMethodSymbol sym, bool stackBox)
    {
        if (al == null) return "";
        var args = al.Arguments;
        if (!args.Any(x => x.NameColon != null))
        {
            bool over = sym != null && sym.ContainingType != null &&
                sym.ContainingType.GetMembers(sym.MethodKind == MethodKind.Constructor ? ".ctor" : sym.Name).OfType<IMethodSymbol>().Count(o => o.Parameters.Length == sym.Parameters.Length) > 1;
            // user method with 'params T[]' called in expanded form (f(a, b, c)): the extra arguments are packed into one array
            if (sym != null && IsUser(sym) && sym.Parameters.Length > 0 && sym.Parameters[sym.Parameters.Length - 1].IsParams && sym.Parameters[sym.Parameters.Length - 1].Type is IArrayTypeSymbol pat)
            {
                int np = sym.Parameters.Length;
                bool normal = args.Count == np && (model.GetTypeInfo(args[np - 1].Expression).Type is IArrayTypeSymbol || args[np - 1].Expression.IsKind(SyntaxKind.NullLiteralExpression));
                if (!normal)
                {
                    var parts = args.Take(np - 1).Select((x, i) => ArgCast(Arg(x, stackBox), x, sym, i, over)).ToList();
                    parts.Add("cs::MakeArray<" + CppType(pat.ElementType) + ">({" + string.Join(", ", args.Skip(np - 1).Select(x => ArrElem(pat.ElementType, x.Expression))) + "})");
                    return string.Join(", ", parts);
                }
            }
            return string.Join(", ", args.Select((x, i) => ArgCast(Arg(x, stackBox), x, sym, i, over)));
        }
        if (sym == null) return string.Join(", ", args.Select(x => Arg(x, stackBox)));   // unresolved (XNA shim) callee: names dropped, positional order assumed
        var ps = sym.Parameters;
        var slots = new string[ps.Length];
        for (int i = 0; i < args.Count; i++)
        {
            int idx = i;
            if (args[i].NameColon != null)
            {
                string pn = args[i].NameColon.Name.Identifier.Text;
                idx = -1;
                for (int j = 0; j < ps.Length; j++) if (ps[j].Name == pn) { idx = j; break; }
            }
            if (idx < 0 || idx >= ps.Length || slots[idx] != null) return Todo("NamedArgument", al);
            slots[idx] = Arg(args[i], stackBox);
        }
        int last = -1;
        for (int j = 0; j < slots.Length; j++) if (slots[j] != null) last = j;
        var outp = new List<string>();
        for (int j = 0; j <= last; j++)
        {
            if (slots[j] == null)
            {
                string d = DefaultArg(ps[j]);
                if (d == null) return Todo("NamedArgument", al);
                outp.Add(d);
            }
            else outp.Add(slots[j]);
        }
        return string.Join(", ", outp);
    }

    string Invoke(InvocationExpressionSyntax inv)
    {
        var sym = model.GetSymbolInfo(inv).Symbol as IMethodSymbol;
        // struct 'base.X()' has no C++ counterpart; ValueType.GetHashCode() only has to be consistent with Equals
        if (curIsStruct && inv.Expression is MemberAccessExpressionSyntax bm && bm.Expression is BaseExpressionSyntax)
            return sym != null && sym.Name == "GetHashCode" ? "0" : sym != null && sym.Name == "Equals" ? "false" : Todo("StructBaseCall", inv);
        if (sym != null && sym.Name == "ToString" && !sym.IsStatic && inv.Expression is MemberAccessExpressionSyntax tsm)
        {
            var tr = model.GetTypeInfo(tsm.Expression).Type;
            if (tr != null && (tr.TypeKind == TypeKind.Enum || (tr.IsValueType && !IsUser(tr))) && inv.ArgumentList.Arguments.Count <= 2)
            {
                string tv0 = E(tsm.Expression);
                if (inv.ArgumentList.Arguments.Count == 0) return "cs::ToStr(" + tv0 + ")";
                var a0 = inv.ArgumentList.Arguments[0].Expression;
                // ToString(format) / ToString(format, provider); ToString(provider) alone has no format
                if (model.GetTypeInfo(a0).Type?.SpecialType == SpecialType.System_String) return "cs::Fmt(" + tv0 + ", " + E(a0) + ")";
                if (inv.ArgumentList.Arguments.Count == 1) return "cs::ToStr(" + tv0 + ")";
            }
        }
        // x.CompareTo(y) / x.Equals(y) / x.GetHashCode() on a number or char (C++ primitives have no members)
        if (sym != null && !sym.IsStatic && !IsUser(sym) && inv.Expression is MemberAccessExpressionSyntax pm && (sym.Name == "CompareTo" || sym.Name == "Equals" || sym.Name == "GetHashCode"))
        {
            var pr = model.GetTypeInfo(pm.Expression).Type;
            if (pr != null && pr.TypeKind != TypeKind.Enum && pr.IsValueType && !(pr is ITypeParameterSymbol) && pr.SpecialType >= SpecialType.System_Boolean && pr.SpecialType <= SpecialType.System_Double)
            {
                string pv = E(pm.Expression);
                if (sym.Name == "GetHashCode" && inv.ArgumentList.Arguments.Count == 0) return "cs::PrimHash(" + pv + ")";
                if (sym.Name == "CompareTo" && inv.ArgumentList.Arguments.Count == 1 && model.GetTypeInfo(inv.ArgumentList.Arguments[0].Expression).Type?.IsValueType == true) return "cs::PrimCompare(" + pv + ", " + E(inv.ArgumentList.Arguments[0].Expression) + ")";
                if (sym.Name == "Equals" && inv.ArgumentList.Arguments.Count == 1 && model.GetTypeInfo(inv.ArgumentList.Arguments[0].Expression).Type?.IsValueType == true) return "cs::PrimEquals(" + pv + ", " + E(inv.ArgumentList.Arguments[0].Expression) + ")";
            }
        }
        if (sym != null && sym.Name == "Create" && sym.ContainingType?.Name == "Tuple" && !IsUser(sym)) return "cs::TupleCreate(" + Args(inv.ArgumentList, sym) + ")";
        if (sym != null && sym.Name == "MemberwiseClone" && curType != null && !curIsStruct) return "new " + CName(curType) + "(*this)";
        if (sym != null && sym.Name == "CreateInstance" && sym.ContainingType?.Name == "Activator" && sym.TypeArguments.Length == 1)
            return "cs::CreateInstance<" + CppType(sym.TypeArguments[0]) + ">()";
        if (sym != null && sym.Name == "Parse" && sym.ContainingType?.ToDisplayString() == "System.Enum" && inv.ArgumentList.Arguments.Count >= 2 && inv.ArgumentList.Arguments[0].Expression is TypeOfExpressionSyntax peo
            && model.GetTypeInfo(peo.Type).Type is INamedTypeSymbol pen && IsUser(pen) && pen.TypeKind == TypeKind.Enum && ReflectedEnums.Contains(pen.Name))
        {
            Need(pen, true);
            string ic = inv.ArgumentList.Arguments.Count >= 3 ? E(inv.ArgumentList.Arguments[2].Expression) : "false";
            return "cs::EnumParseTbl<" + CName(pen) + ">(EnumFields_" + CName(pen) + "(), " + E(inv.ArgumentList.Arguments[1].Expression) + ", " + ic + ")";
        }
        bool stackBox = sym != null && sym.Name == "Equals";
        string args = Args(inv.ArgumentList, sym, stackBox);
        if (inv.Expression is MemberBindingExpressionSyntax mbi && mbi.Name.Identifier.Text == "Invoke" && condCallee != null)
            return condCallee + "(" + args + ")";
        // d.Invoke(x) on a delegate: a std::function is called directly
        if (inv.Expression is MemberAccessExpressionSyntax im && im.Name.Identifier.Text == "Invoke" && model.GetTypeInfo(im.Expression).Type?.TypeKind == TypeKind.Delegate)
            return E(im.Expression) + "(" + args + ")";
        NeedSym(sym);
        if (sym != null && !IsUser(sym) && sym.ContainingType != null) st.Add(st.LibUse, sym.ContainingType.Name + "." + sym.Name);
        if (inv.Expression is MemberAccessExpressionSyntax m && sym != null && !sym.IsStatic)
        {
            var lt = model.GetTypeInfo(m.Expression).Type;
            if (lt != null && lt.SpecialType == SpecialType.System_String && !IsUser(sym))
                return "cs::Str::" + m.Name.Identifier.Text + "(" + E(m.Expression) + (args.Length > 0 ? ", " + args : "") + ")";
        }
        if (sym != null && sym.IsGenericMethod && IsUser(sym) && !sym.IsExtensionMethod && sym.TypeArguments.Length > 0 && (sym.IsAbstract || sym.ContainingType.TypeKind == TypeKind.Interface) && !(sym.IsOverride))
        {
            string tia = string.Join(", ", sym.TypeArguments.Select(ta => "typeid(" + CppType(ta) + ")"));
            return E(inv.Expression) + "(" + args + (args.Length > 0 ? ", " : "") + tia + ")";
        }
        if (sym != null && sym.IsGenericMethod && IsUser(sym)) foreach (var ta in sym.TypeArguments) { if (ta is INamedTypeSymbol tan && IsUser(tan) && tan.TypeKind == TypeKind.Class) Need(tan, true); NeedTypeArgs(ta); }
        string targs = sym != null && sym.IsGenericMethod && !sym.IsExtensionMethod && IsUser(sym) && sym.TypeArguments.Length > 0 ? "<" + string.Join(", ", sym.TypeArguments.Select(CppType)) + ">" : "";
        string callee = E(inv.Expression);
        if (targs != "" && callee.StartsWith("this->") && callee.IndexOf("->", 6) < 0) callee = "this->template " + callee.Substring(6);   // dependent template name inside a generic class
        return callee + targs + "(" + args + ")";
    }

    string Create(ExpressionSyntax node, ArgumentListSyntax al, InitializerExpressionSyntax init)
    {
        NeedTypeArgs(model.GetTypeInfo(node).Type);
        var t = model.GetTypeInfo(node).Type;
        if (t is INamedTypeSymbol cnt && IsUser(cnt)) Need(cnt, true);
        var csym = model.GetSymbolInfo(node).Symbol as IMethodSymbol;
        string args = Args(al, csym);
        string tn = CppType(t);
        bool isPtr = tn.EndsWith("*");
        // 'new T()' for a type parameter: T is a pointer when instantiated with a class (ObjectPool<PIParticleInstance>), and plain T() would just be a null pointer
        if (t is ITypeParameterSymbol && init == null) return "cs::NewT<" + tn + ">()";
        string baseNew = isPtr ? "new " + tn.Substring(0, tn.Length - 1) + "(" + args + ")" : tn + "(" + args + ")";
        if (init == null) return baseNew;
        // new X(args) { a, b }  /  new X(args) { P = v }  ==>  an immediately-invoked lambda that builds the object
        string v = "init" + (finCounter++) + "_";
        string acc = isPtr ? v + "->" : v + ".";
        var sb = new StringBuilder("(" + Cap(node) + "() { auto " + v + " = " + baseNew + "; ");
        bool isColl = init.IsKind(SyntaxKind.CollectionInitializerExpression);
        foreach (var e in init.Expressions)
        {
            if (isColl)
            {
                if (e is InitializerExpressionSyntax pair) sb.Append(acc + "Add(" + string.Join(", ", pair.Expressions.Select(x => E(x))) + "); ");
                else sb.Append(acc + "Add(" + E(e) + "); ");
            }
            else if (e is AssignmentExpressionSyntax asg && asg.Left is IdentifierNameSyntax lid)
            {
                var ms = model.GetSymbolInfo(lid).Symbol;
                if (asg.Right is InitializerExpressionSyntax nested && nested.IsKind(SyntaxKind.ObjectInitializerExpression) && (ms is IFieldSymbol || (ms is IPropertySymbol np && IsUser(np) && IsAuto(np))))
                {
                    // location = { x = 1, y = 2 }   ==>   v.location.x = 1; v.location.y = 2;
                    var mty = ms is IFieldSymbol nf ? nf.Type : ((IPropertySymbol)ms).Type;
                    string inner = acc + Safe(lid.Identifier.Text) + (CppType(mty).EndsWith("*") ? "->" : ".");
                    foreach (var ne in nested.Expressions)
                    {
                        if (ne is AssignmentExpressionSyntax nasg && nasg.Left is IdentifierNameSyntax nlid && !(nasg.Right is InitializerExpressionSyntax))
                        {
                            var nms = model.GetSymbolInfo(nlid).Symbol;
                            if (nms is IPropertySymbol nmp0 && IsUser(nmp0) && !IsAuto(nmp0)) sb.Append(inner + "set_" + Safe(nmp0.Name) + "(" + E(nasg.Right) + "); ");   // property with a setter body (CGPoint.x)
                            else if (nms is IFieldSymbol || (nms is IPropertySymbol nmp && (IsAuto(nmp) || !IsUser(nmp)))) sb.Append(inner + Safe(nlid.Identifier.Text) + " = " + E(nasg.Right) + "; ");
                            else sb.Append(Todo("ObjectInitializerMember", nasg)).Append("; ");
                        }
                        else sb.Append(Todo("ObjectInitializer", ne)).Append("; ");
                    }
                }
                else if (ms is IPropertySymbol mp && IsUser(mp) && !IsAuto(mp)) sb.Append(acc + "set_" + Safe(mp.Name) + "(" + E(asg.Right) + "); ");
                else if (ms is IFieldSymbol || ms is IPropertySymbol) sb.Append(acc + Safe(lid.Identifier.Text) + " = " + E(asg.Right) + "; ");
                else if (ms == null) sb.Append(acc + Safe(lid.Identifier.Text) + " = " + E(asg.Right) + "; ");   // member of an unresolved (XNA shim) type
                else sb.Append(Todo("ObjectInitializerMember", asg)).Append("; ");
            }
            else sb.Append(Todo("ObjectInitializer", e)).Append("; ");
        }
        sb.Append("return " + v + "; }())");
        return sb.ToString();
    }

    // element of an array initializer; numeric elements are cast so that braced init never narrows
    string ArrElem(ITypeSymbol et, ExpressionSyntax e)
    {
        if (et != null && et.SpecialType == SpecialType.System_Object)
        {
            var eti = model.GetTypeInfo(e).Type;
            if (eti != null && !IsUserStruct(eti) && (eti.IsValueType || eti.SpecialType == SpecialType.System_String))
                return "new cs::Boxed<" + CppType(eti) + ">(" + E(e) + ")";
        }
        string s = E(e);
        return et != null && et.SpecialType >= SpecialType.System_SByte && et.SpecialType <= SpecialType.System_Double ? "static_cast<" + CppType(et) + ">(" + s + ")" : s;
    }

    string NewArray(ArrayCreationExpressionSyntax ac)
    {
        var at = model.GetTypeInfo(ac).Type as IArrayTypeSymbol;
        if (at == null || ac.Type.RankSpecifiers.Count == 0) return Todo("ArrayCreation", ac);
        return MakeArray(at, ac.Type.RankSpecifiers[0].Sizes, ac.Initializer, ac);
    }

    // new T[n] / new T[n][] / new T[a, b] / new T[] { ... } / new T[,] { { ... }, { ... } }
    string MakeArray(IArrayTypeSymbol at, SeparatedSyntaxList<ExpressionSyntax> sizes, InitializerExpressionSyntax init, SyntaxNode node)
    {
        string et = CppType(at.ElementType);
        if (at.Rank == 1)
        {
            if (init != null)
                return "cs::MakeArray<" + et + ">({" + string.Join(", ", init.Expressions.Select(x => ArrElem(at.ElementType, x))) + "})";
            if (sizes.Count == 1 && !(sizes[0] is OmittedArraySizeExpressionSyntax))
                return "new cs::Array<" + et + ">(" + E(sizes[0]) + ")";
        }
        else if (at.Rank == 2)
        {
            if (init != null)
            {
                var rows = new List<string>();
                foreach (var r in init.Expressions)
                {
                    if (r is InitializerExpressionSyntax ri) rows.Add("{" + string.Join(", ", ri.Expressions.Select(x => ArrElem(at.ElementType, x))) + "}");
                    else return Todo("ArrayCreation", node);
                }
                return "cs::MakeArray2D<" + et + ">({" + string.Join(", ", rows) + "})";
            }
            if (sizes.Count == 2 && !(sizes[0] is OmittedArraySizeExpressionSyntax))
                return "new cs::Array2D<" + et + ">(" + E(sizes[0]) + ", " + E(sizes[1]) + ")";
        }
        return Todo("ArrayCreation", node);
    }

    // int[] a = { 1, 2 };   the array type comes from the variable being initialized
    string ArrayInit(InitializerExpressionSyntax ie)
    {
        ITypeSymbol t = model.GetTypeInfo(ie).ConvertedType;
        if (!(t is IArrayTypeSymbol) && ie.Parent is EqualsValueClauseSyntax ev && ev.Parent is VariableDeclaratorSyntax vd)
        {
            var ds = model.GetDeclaredSymbol(vd);
            t = ds is ILocalSymbol ls ? ls.Type : ds is IFieldSymbol fs ? fs.Type : null;
        }
        if (t is IArrayTypeSymbol at) return MakeArray(at, default(SeparatedSyntaxList<ExpressionSyntax>), ie, ie);
        return Todo("ArrayInitializer", ie);
    }

    bool IsClassOperator(IMethodSymbol o) =>
        o != null && o.MethodKind == MethodKind.UserDefinedOperator && IsUser(o) && o.ContainingType.TypeKind != TypeKind.Struct;

    // custom property: a custom (non-auto) user property; recv is the C++ receiver prefix ("", "x->", "Type::")
    bool TryCustomProp(ExpressionSyntax e, out IPropertySymbol prop, out string recv)
    {
        prop = null; recv = "";
        e = Unparen(e);
        var ps = model.GetSymbolInfo(e).Symbol as IPropertySymbol;
        if (ps == null || !IsUser(ps) || IsAuto(ps) || ps.IsIndexer) return false;
        if (e is MemberAccessExpressionSyntax m)
        {
            if (!SideEffectFree(m.Expression) && !(model.GetSymbolInfo(m.Expression).Symbol is INamedTypeSymbol)) return false;
            recv = Recv(m.Expression);
        }
        else if (!(e is IdentifierNameSyntax)) return false;
        prop = ps;
        return true;
    }

    // p++ / ++p / p-- / --p on a custom property, only when the value is not used (statement or for-incrementor)
    string PropIncDec(ExpressionSyntax operand, string op, SyntaxNode node)
    {
        if (!TryCustomProp(operand, out var p, out var recv)) return null;
        if (!(node.Parent is ExpressionStatementSyntax || node.Parent is ForStatementSyntax)) return Todo("PropertyIncDec", node);
        string n = Safe(p.Name);
        return recv + "set_" + n + "(" + recv + "get_" + n + "() " + op + " 1)";
    }

    string Prefix(PrefixUnaryExpressionSyntax pu)
    {
        if (pu.OperatorToken.IsKind(SyntaxKind.PlusPlusToken) || pu.OperatorToken.IsKind(SyntaxKind.MinusMinusToken))
        {
            string pi = PropIncDec(pu.Operand, pu.OperatorToken.Text.Substring(0, 1), pu);
            if (pi != null) return pi;
        }
        var osym = model.GetSymbolInfo(pu).Symbol as IMethodSymbol;
        if (IsClassOperator(osym)) return StaticTypeName(osym.ContainingType) + "::" + osym.Name + "(" + E(pu.Operand) + ")";
        return "(" + pu.OperatorToken.Text + E(pu.Operand) + ")";
    }

    static ExpressionSyntax StripObj(ExpressionSyntax x)
    {
        while (true)
        {
            if (x is ParenthesizedExpressionSyntax p) x = p.Expression;
            else if (x is CastExpressionSyntax c && c.Type.ToString() == "object") x = c.Expression;
            else return x;
        }
    }

    string Binary(BinaryExpressionSyntax b)
    {
        var k = b.Kind();
        if (k == SyntaxKind.IsExpression) return IsType(b);
        if (k == SyntaxKind.AsExpression) return AsType(b);
        bool isEq = k == SyntaxKind.EqualsExpression || k == SyntaxKind.NotEqualsExpression;
        bool nullCmp = isEq && (IsNullLit(b.Left) || IsNullLit(b.Right));
        if (isEq && !inHeader && !nullCmp && model.GetTypeInfo(b.Left).Type is INamedTypeSymbol eqL && model.GetTypeInfo(b.Right).Type is INamedTypeSymbol eqR && IsUser(eqL) && IsUser(eqR) &&
            eqL.TypeKind == TypeKind.Class && eqR.TypeKind == TypeKind.Class && !SymbolEqualityComparer.Default.Equals(eqL, eqR)) { Need(eqL, true); Need(eqR, true); }   // pointers of different classes compare through their inheritance chain
        // (object)structValue == null is never true (a boxed struct is never null)
        if (nullCmp && (IsStructBoxCast(b.Left) || IsStructBoxCast(b.Right))) return k == SyntaxKind.EqualsExpression ? "false" : "true";
        var lt = model.GetTypeInfo(b.Left).Type;
        var rt = model.GetTypeInfo(b.Right).Type;
        var tt = model.GetTypeInfo(b).Type;
        if (isEq)
        {
            ExpressionSyntax gl = StripObj(b.Left), gr = StripObj(b.Right);
            ExpressionSyntax gcall = null; TypeOfExpressionSyntax gt = null;
            if (gl is InvocationExpressionSyntax && gr is TypeOfExpressionSyntax t1) { gcall = gl; gt = t1; }
            else if (gr is InvocationExpressionSyntax && gl is TypeOfExpressionSyntax t2) { gcall = gr; gt = t2; }
            if (gcall is InvocationExpressionSyntax gi && gi.ArgumentList.Arguments.Count == 0 && gi.Expression is MemberAccessExpressionSyntax gm && gm.Name.Identifier.Text == "GetType"
                && model.GetTypeInfo(gt.Type).Type is INamedTypeSymbol gts && IsUser(gts) && gts.Arity == 0)
            {
                string gv = E(gm.Expression);
                string tst = "(" + gv + " != nullptr && typeid(*" + gv + ") == typeid(" + CName(gts) + "))";
                Need(gts, true);
                return k == SyntaxKind.EqualsExpression ? tst : "(!" + tst + ")";
            }
        }
        string r = E(b.Right);
        if (k == SyntaxKind.CoalesceExpression)
        {
            var left = Unparen(b.Left);
            if (left is ConditionalAccessExpressionSyntax lca) return CondAccess(lca, r);   // a?.M() ?? d  ==>  (a != nullptr ? a->M() : d)
            string lc = E(b.Left);
            if (lt != null && lt.SpecialType == SpecialType.System_String) return "cs::Coalesce(" + lc + ", " + r + ")";
            if (lt is INamedTypeSymbol lnt && lnt.OriginalDefinition.SpecialType == SpecialType.System_Nullable_T)   // Nullable<T> ?? value
                return "(" + Cap(b) + "() { auto t_ = " + lc + "; return t_.HasValue() ? t_.Value() : static_cast<" + CppType(lnt.TypeArguments[0]) + ">(" + r + "); }())";
            if (SideEffectFree(left)) return "((" + lc + ") ? (" + lc + ") : (" + r + "))";
            return "(" + Cap(b) + "() { auto t_ = " + lc + "; return t_ ? t_ : (" + r + "); }())";
        }
        string l = E(b.Left);
        var osym = model.GetSymbolInfo(b).Symbol as IMethodSymbol;
        // x == null on a class with operator== is a plain pointer compare (it avoids the operator calling itself)
        if (IsClassOperator(osym) && !nullCmp) return StaticTypeName(osym.ContainingType) + "::" + osym.Name + "(" + l + ", " + r + ")";
        if (k == SyntaxKind.AddExpression && tt != null && tt.SpecialType == SpecialType.System_String)
        {
            if (lt == null || lt.SpecialType != SpecialType.System_String) l = "cs::ToStr(" + l + ")";
            if (rt == null || rt.SpecialType != SpecialType.System_String) r = "cs::ToStr(" + r + ")";
        }
        if (k == SyntaxKind.ModuloExpression && tt != null && (tt.SpecialType == SpecialType.System_Single || tt.SpecialType == SpecialType.System_Double))
            return "std::fmod(" + l + ", " + r + ")";
        if (osym != null && osym.MethodKind == MethodKind.UserDefinedOperator && IsUser(osym) && osym.ContainingType.TypeKind == TypeKind.Struct && !nullCmp)
            return "::operator" + b.OperatorToken.Text + "(" + l + ", " + r + ")";
        if (k == SyntaxKind.UnsignedRightShiftExpression)
        {
            string ut = (lt != null && (lt.SpecialType == SpecialType.System_Int64 || lt.SpecialType == SpecialType.System_UInt64)) ? "uint64_t" : "uint32_t";
            string st = ut == "uint64_t" ? "int64_t" : "int32_t";
            if (lt != null && (lt.SpecialType == SpecialType.System_UInt32 || lt.SpecialType == SpecialType.System_UInt64)) return "(" + l + " >> " + r + ")";
            return "static_cast<" + st + ">(static_cast<" + ut + ">(" + l + ") >> (" + r + "))";
        }
        return "(" + l + " " + b.OperatorToken.Text + " " + r + ")";
    }

    // property setter call; when the assignment's value is used (a = b = c) it yields the assigned value
    string SetCall(AssignmentExpressionSyntax a, string setter, ITypeSymbol pt)
    {
        string rhs = E(a.Right);
        if (a.Parent is ExpressionStatementSyntax || (a.Parent is ForStatementSyntax)) return setter + "(" + rhs + ")";
        string v = "sv" + (finCounter++) + "_";
        return "(" + Cap(a) + "() { " + CppType(pt) + " " + v + " = " + rhs + "; " + setter + "(" + v + "); return " + v + "; }())";
    }

    string Assign(AssignmentExpressionSyntax a)
    {
        string op = a.OperatorToken.Text;
        var lsym = model.GetSymbolInfo(a.Left).Symbol;
        if (lsym is IDiscardSymbol) return "(void)(" + E(a.Right) + ")";
        if (lsym is IPropertySymbol p && !(a.Left is ElementAccessExpressionSyntax) && !(IsUser(p) && IsAuto(p)))
        {
            if (IsUser(p) && op == "=")
            {
                string recv = a.Left is MemberAccessExpressionSyntax m ? Recv(m.Expression) : "";
                return SetCall(a, recv + "set_" + Safe(p.Name), p.Type);
            }
            // p += x  ==>  set_p(get_p() + x)
            if (op != "=" && TryCustomProp(a.Left, out var cp, out var crecv))
            {
                string bop = op.Substring(0, op.Length - 1);
                string rr = E(a.Right);
                var rtp = model.GetTypeInfo(a.Right).Type;
                if (bop == "+" && cp.Type.SpecialType == SpecialType.System_String && (rtp == null || rtp.SpecialType != SpecialType.System_String)) rr = "cs::ToStr(" + rr + ")";
                string cn = Safe(cp.Name);
                return crecv + "set_" + cn + "(" + crecv + "get_" + cn + "() " + bop + " " + rr + ")";
            }
            if (!IsUser(p) && op == "=" && a.Left is MemberAccessExpressionSyntax lm && !(model.GetSymbolInfo(lm.Expression).Symbol is INamedTypeSymbol))
                return SetCall(a, Recv(lm.Expression) + "set_" + p.Name, p.Type);
            if (op != "=" && Unparen(a.Left) is MemberAccessExpressionSyntax clm && IsUser(p) && !IsAuto(p) && !p.IsIndexer && IsRef(model.GetTypeInfo(clm.Expression).Type))
            {
                string cbop = op.Substring(0, op.Length - 1), cn2 = Safe(p.Name), ctv = "pr" + (finCounter++) + "_", cv2 = "pv" + (finCounter++) + "_";
                return "(" + Cap(a) + "() { auto " + ctv + " = " + E(clm.Expression) + "; auto " + cv2 + " = (" + ctv + "->get_" + cn2 + "() " + cbop + " " + E(a.Right) + "); " + ctv + "->set_" + cn2 + "(" + cv2 + "); return " + cv2 + "; }())";
            }
            return Todo("PropertyAssign", a);
        }
        var dlt = model.GetTypeInfo(a.Left).Type;
        if (op == ">>>=" && dlt != null)
        {
            bool l64 = dlt.SpecialType == SpecialType.System_Int64 || dlt.SpecialType == SpecialType.System_UInt64;
            string lv = E(a.Left);
            if (dlt.SpecialType == SpecialType.System_UInt32 || dlt.SpecialType == SpecialType.System_UInt64) return "(" + lv + " >>= " + E(a.Right) + ")";
            return "(" + lv + " = static_cast<" + (l64 ? "int64_t" : "int32_t") + ">(static_cast<" + (l64 ? "uint64_t" : "uint32_t") + ">(" + lv + ") >> (" + E(a.Right) + ")))";
        }
        if (op == "%=" && dlt != null && (dlt.SpecialType == SpecialType.System_Single || dlt.SpecialType == SpecialType.System_Double))
            return "(" + E(a.Left) + " = std::fmod(" + E(a.Left) + ", " + E(a.Right) + "))";
        if (op != "=" && op != "??=" && model.GetSymbolInfo(a).Symbol is IMethodSymbol uop && uop.MethodKind == MethodKind.UserDefinedOperator && IsUser(uop))
        {
            string ul = E(a.Left), ur = E(a.Right);
            if (IsClassOperator(uop)) return "(" + ul + " = " + StaticTypeName(uop.ContainingType) + "::" + uop.Name + "(" + ul + ", " + ur + "))";
            return "(" + ul + " = (" + ul + " " + op.Substring(0, op.Length - 1) + " " + ur + "))";
        }
        if ((op == "+=" || op == "-=") && dlt != null && dlt.TypeKind == TypeKind.Delegate && !(model.GetSymbolInfo(a.Left).Symbol is IEventSymbol)) return Todo("DelegateCombine", a);
        string l = E(a.Left), r = E(a.Right);
        var lt = model.GetTypeInfo(a.Left).Type;
        var rt = model.GetTypeInfo(a.Right).Type;
        if (op == "=" && lt != null && lt.SpecialType == SpecialType.System_Object && NeedsPrimBox(a.Right, rt)) r = "new cs::Boxed<" + CppType(rt) + ">(" + r + ")";
        if (op == "+=" && lt != null && lt.SpecialType == SpecialType.System_String && (rt == null || rt.SpecialType != SpecialType.System_String))
            r = "cs::ToStr(" + r + ")";
        var aop = model.GetSymbolInfo(a).Symbol as IMethodSymbol;
        if (op != "=" && IsClassOperator(aop))
            return "(" + l + " = " + StaticTypeName(aop.ContainingType) + "::" + aop.Name + "(" + l + ", " + r + "))";
        return "(" + l + " " + op + " " + r + ")";
    }

    string Element(ElementAccessExpressionSyntax ea)
    {
        var t = model.GetTypeInfo(ea.Expression).Type;
        if (ea.ArgumentList.Arguments.Count == 2 && t is IArrayTypeSymbol a2 && a2.Rank == 2)
            return "(*" + E(ea.Expression) + ")(" + E(ea.ArgumentList.Arguments[0].Expression) + ", " + E(ea.ArgumentList.Arguments[1].Expression) + ")";
        if (ea.ArgumentList.Arguments.Count != 1) return Todo("MultiIndex", ea);
        if (model.GetSymbolInfo(ea).Symbol is IPropertySymbol uix && uix.IsIndexer && IsUser(uix) && !(ea.Parent is AssignmentExpressionSyntax asx && asx.Left == ea))
            return Recv(ea.Expression) + "get_Item(" + E(ea.ArgumentList.Arguments[0].Expression) + ")";
        string idx = E(ea.ArgumentList.Arguments[0].Expression);
        string rcv = E(ea.Expression);
        if (t != null && t.SpecialType == SpecialType.System_String) return rcv + "[" + idx + "]";
        if (IsRef(t)) return "(*" + rcv + ")[" + idx + "]";
        return rcv + "[" + idx + "]";
    }

    // ---------- statements ----------
    void Embedded(StringBuilder sb, StatementSyntax s, int ind)
    {
        string pad = new string(' ', ind * 4);
        if (s is BlockSyntax) { S(sb, s, ind); return; }
        sb.Append(pad).Append("{\n");
        S(sb, s, ind + 1);
        sb.Append(pad).Append("}\n");
    }

    // Wraps S0: pattern and out variables created while translating this statement are declared just before it.
    void S(StringBuilder sb, StatementSyntax s, int ind)
    {
        var saved = pending;
        pending = new List<string>();
        var tmp = new StringBuilder();
        S0(tmp, s, ind);
        var mine = pending;
        pending = saved;
        if (mine.Count == 0) { sb.Append(tmp); return; }
        string pad = new string(' ', ind * 4);
        // In C#, variables declared by 'out var' / 'is T t' in an if, expression statement, local declaration, return or
        // throw are visible for the rest of the enclosing block, so they are declared there too. Loops, switch, using and
        // lock keep them inside the statement. An 'else if' has no block of its own, so it gets one.
        bool leaky = s is IfStatementSyntax || s is ExpressionStatementSyntax || s is LocalDeclarationStatementSyntax
                     || s is ReturnStatementSyntax || s is ThrowStatementSyntax;
        bool scoped = !leaky || s.Parent is ElseClauseSyntax;
        if (scoped) sb.Append(pad).Append("{\n");
        foreach (var d in mine) sb.Append(pad).Append(scoped ? "    " : "").Append(d).Append("\n");
        sb.Append(tmp);
        if (scoped) sb.Append(pad).Append("}\n");
    }

    void S0(StringBuilder sb, StatementSyntax s, int ind)
    {
        string pad = new string(' ', ind * 4);
        switch (s)
        {
            case BlockSyntax b:
                {
                    sb.Append(pad).Append("{\n");
                    var lfs = b.Statements.OfType<LocalFunctionStatementSyntax>().ToList();
                    var doneLf = new HashSet<LocalFunctionStatementSyntax>();
                    foreach (var x in b.Statements)
                    {
                        if (x is LocalFunctionStatementSyntax me) { if (doneLf.Add(me)) LocalFunc(sb, me, ind + 1); continue; }
                        foreach (var lf in lfs)
                        {
                            if (doneLf.Contains(lf)) continue;
                            string nm = lf.Identifier.Text;
                            if (x.DescendantNodes().OfType<IdentifierNameSyntax>().Any(n => n.Identifier.Text == nm)) { doneLf.Add(lf); LocalFunc(sb, lf, ind + 1); }
                        }
                        S(sb, x, ind + 1);
                    }
                    sb.Append(pad).Append("}\n");
                    break;
                }
            case UsingStatementSyntax us:
                {
                    sb.Append(pad).Append("{\n");
                    string ip = pad + "    ";
                    var names = new List<string>();
                    if (us.Declaration != null)
                        foreach (var v in us.Declaration.Variables)
                        {
                            var ls = model.GetDeclaredSymbol(v) as ILocalSymbol;
                            string vn = Safe(v.Identifier.Text);
                            sb.Append(ip).Append(CppType(ls?.Type)).Append(' ').Append(vn);
                            if (v.Initializer != null) sb.Append(" = ").Append(E(v.Initializer.Value));
                            sb.Append(";\n");
                            names.Add(vn);
                        }
                    else if (us.Expression != null)
                    {
                        string vn = "using_" + (finCounter++) + "_";
                        sb.Append(ip).Append("auto ").Append(vn).Append(" = ").Append(E(us.Expression)).Append(";\n");
                        names.Add(vn);
                    }
                    foreach (var vn in names)
                        sb.Append(ip).Append("cs::Finally fin_").Append(finCounter++).Append("([&]() { cs::DisposeObj(").Append(vn).Append("); });\n");
                    Embedded(sb, us.Statement, ind + 1);
                    sb.Append(pad).Append("}\n");
                    break;
                }
            case LocalDeclarationStatementSyntax ld:
                LocalDecl(sb, ld, pad);
                break;
            case ExpressionStatementSyntax es:
                sb.Append(pad).Append(E(es.Expression)).Append(";\n");
                break;
            case IfStatementSyntax i:
                sb.Append(pad).Append("if (").Append(E(i.Condition)).Append(")\n");
                Embedded(sb, i.Statement, ind);
                if (i.Else != null)
                {
                    sb.Append(pad).Append("else\n");
                    if (i.Else.Statement is IfStatementSyntax) S(sb, i.Else.Statement, ind);
                    else Embedded(sb, i.Else.Statement, ind);
                }
                break;
            case ForStatementSyntax f:
                {
                    string init = "";
                    if (f.Declaration != null)
                    {
                        var vars = f.Declaration.Variables;
                        var types = vars.Select(v => CppType((model.GetDeclaredSymbol(v) as ILocalSymbol)?.Type)).Distinct().ToList();
                        if (types.Count == 1 && (vars.Count == 1 || !types[0].EndsWith("*")))
                            init = types[0] + " " + string.Join(", ", vars.Select(v => Safe(v.Identifier.Text) + (v.Initializer != null ? " = " + E(v.Initializer.Value) : "")));
                        else init = Todo("ForMultiDecl", f.Declaration);
                    }
                    else init = string.Join(", ", f.Initializers.Select(E));
                    string cond = f.Condition == null ? "" : E(f.Condition);
                    string inc = string.Join(", ", f.Incrementors.Select(E));
                    sb.Append(pad).Append("for (" + init + "; " + cond + "; " + inc + ")\n");
                    Embedded(sb, f.Statement, ind);
                    break;
                }
            case ForEachStatementSyntax fe:
                {
                    var ct = model.GetTypeInfo(fe.Expression).Type;
                    var vt = (model.GetDeclaredSymbol(fe) as ILocalSymbol)?.Type;
                    bool ok = ct != null && ((ct is INamedTypeSymbol n && !IsUser(n) && (n.Name == "List" || n.Name == "Dictionary" || n.Name == "LinkedList" || n.Name == "Queue" || n.Name == "Stack" || n.Name == "ValueCollection" || n.Name == "KeyCollection" || n.Name == "HashSet" || n.Name == "SortedSet" || n.Name == "SortedDictionary"))
                        || (ct is IArrayTypeSymbol fa && fa.Rank == 1) || ct.SpecialType == SpecialType.System_String || ListDerived(ct));
                    if (!ok) { sb.Append(pad).Append(TodoStmt("ForeachOther", fe)).Append("\n"); break; }
                    if (ct is INamedTypeSymbol fct && IsUser(fct)) Need(fct, true);
                    string coll = E(fe.Expression);
                    if (ct.SpecialType == SpecialType.System_String) coll = "cs::Str::CharsTmp(" + coll + ")";
                    else if (IsRef(ct)) coll = "(*" + coll + ")";
                    var feElem = model.GetForEachStatementInfo(fe).ElementType;
                    if (vt != null && feElem != null && vt.TypeKind == TypeKind.Class && feElem.TypeKind == TypeKind.Class && !SymbolEqualityComparer.Default.Equals(vt, feElem))
                    {
                        // foreach (Derived x in listOfBase): the C# loop casts each element
                        string ev = Safe(fe.Identifier.Text) + "_e";
                        sb.Append(pad).Append("for (auto " + ev + " : " + coll + ")\n").Append(pad).Append("{\n");
                        sb.Append(pad).Append("    " + CppType(vt) + " " + Safe(fe.Identifier.Text) + " = dynamic_cast<" + CppType(vt) + ">(" + ev + ");\n");
                        S(sb, fe.Statement, ind + 1);
                        sb.Append(pad).Append("}\n");
                        break;
                    }
                    sb.Append(pad).Append("for (" + CppType(vt) + " " + Safe(fe.Identifier.Text) + " : " + coll + ")\n");
                    Embedded(sb, fe.Statement, ind);
                    break;
                }
            case WhileStatementSyntax w:
                sb.Append(pad).Append("while (").Append(E(w.Condition)).Append(")\n");
                Embedded(sb, w.Statement, ind);
                break;
            case DoStatementSyntax d:
                sb.Append(pad).Append("do\n");
                Embedded(sb, d.Statement, ind);
                sb.Append(pad).Append("while (").Append(E(d.Condition)).Append(");\n");
                break;
            case SwitchStatementSyntax sw:
                {
                    var tt = model.GetTypeInfo(sw.Expression).Type;
                    bool strSwitch = tt != null && tt.SpecialType == SpecialType.System_String;
                    var strLabels = new List<string>();
                    if (strSwitch)
                    {
                        foreach (var sec0 in sw.Sections)
                            foreach (var lab0 in sec0.Labels)
                                if (lab0 is CaseSwitchLabelSyntax cl0)
                                {
                                    var cv = model.GetConstantValue(cl0.Value);
                                    if (!cv.HasValue || !(cv.Value is string cstr)) { strLabels = null; break; }
                                    strLabels?.Add("\"" + Esc(cstr, false) + "\"");
                                }
                                else if (!(lab0 is DefaultSwitchLabelSyntax)) { strLabels = null; break; }
                        if (strLabels == null) { sb.Append(pad).Append(TodoStmt("SwitchOnString", sw)).Append("\n"); break; }
                    }
                    int strIdx = 0;
                    sb.Append(pad).Append(strSwitch ? "switch (cs::StrSwitch(" + E(sw.Expression) + ", {" + string.Join(", ", strLabels) + "}))\n" : "switch (" + E(sw.Expression) + ")\n").Append(pad).Append("{\n");
                    foreach (var sec in sw.Sections)
                    {
                        foreach (var lab in sec.Labels)
                        {
                            if (lab is CaseSwitchLabelSyntax cl)
                            {
                                string clv = strSwitch ? (strIdx++).ToString() : E(cl.Value);
                                if (!strSwitch && tt != null && tt.TypeKind == TypeKind.Enum && model.GetTypeInfo(cl.Value).Type?.TypeKind != TypeKind.Enum) clv = "static_cast<" + CppType(tt) + ">(" + clv + ")";   // case 0: on an enum-typed value
                                sb.Append(pad + "    case " + clv + ":\n");
                            }
                            else if (lab is DefaultSwitchLabelSyntax) sb.Append(pad + "    default:\n");
                            else sb.Append(pad + "    " + Todo("PatternLabel", lab) + "\n");
                        }
                        sb.Append(pad + "    {\n");
                        foreach (var x in sec.Statements) S(sb, x, ind + 2);
                        sb.Append(pad + "    }\n");
                    }
                    sb.Append(pad + "}\n");
                    break;
                }
            case ReturnStatementSyntax r:
                sb.Append(pad).Append(r.Expression == null ? "return;" : "return " + E(r.Expression) + ";").Append("\n");
                break;
            case BreakStatementSyntax:
                sb.Append(pad).Append("break;\n");
                break;
            case ContinueStatementSyntax:
                sb.Append(pad).Append("continue;\n");
                break;
            case ThrowStatementSyntax ths:
                if (ths.Expression == null) { sb.Append(pad).Append("throw;\n"); break; }
                {
                    // keep the exception type, its literal message and the C# line, so a Vita log says what was thrown and where
                    string tmsg = ths.Expression is ObjectCreationExpressionSyntax toce ? toce.Type.ToString() : "rethrow " + ths.Expression.ToString();
                    if (ths.Expression is ObjectCreationExpressionSyntax toce2 && toce2.ArgumentList != null && toce2.ArgumentList.Arguments.Count > 0
                        && toce2.ArgumentList.Arguments[0].Expression is LiteralExpressionSyntax tlit && tlit.IsKind(SyntaxKind.StringLiteralExpression))
                        tmsg += ": " + tlit.Token.ValueText;
                    tmsg += " @" + System.IO.Path.GetFileName(ths.SyntaxTree.FilePath) + ":" + (ths.GetLocation().GetLineSpan().StartLinePosition.Line + 1);
                    var tesc = new System.Text.StringBuilder();
                    foreach (char tc in tmsg) { if (tc == '\\' || tc == '"') tesc.Append('\\').Append(tc); else if (tc < ' ') tesc.Append(' '); else tesc.Append(tc); }
                    sb.Append(pad).Append("cs::Throw(\"").Append(tesc.ToString()).Append("\");\n");
                }
                break;
            case TryStatementSyntax ts:
                {
                    bool hasFin = ts.Finally != null;
                    int ind2 = ind;
                    if (hasFin)
                    {
                        // finally = a scope guard declared first, so it runs last (also on return/throw)
                        sb.Append(pad).Append("{\n");
                        sb.Append(pad).Append("    cs::Finally fin_").Append(finCounter++).Append("([&]()\n");
                        S(sb, ts.Finally.Block, ind + 1);
                        sb.Append(pad).Append("    );\n");
                        ind2 = ind + 1;
                    }
                    string p2 = new string(' ', ind2 * 4);
                    if (ts.Catches.Count == 0) S(sb, ts.Block, ind2);
                    else
                    {
                        sb.Append(p2).Append("try\n");
                        S(sb, ts.Block, ind2);
                        foreach (var cc in ts.Catches)
                        {
                            if (cc.Filter != null) sb.Append(p2).Append(TodoStmt("CatchFilter", cc.Filter)).Append("\n");
                            string decl = cc.Declaration == null ? "..." : "cs::Exception&" + (cc.Declaration.Identifier.Text.Length > 0 ? " " + Safe(cc.Declaration.Identifier.Text) : "");
                            sb.Append(p2).Append("catch (" + decl + ")\n");
                            S(sb, cc.Block, ind2);
                        }
                    }
                    if (hasFin) sb.Append(pad).Append("}\n");
                    break;
                }
            case EmptyStatementSyntax:
                sb.Append(pad).Append(";\n");
                break;
            case LockStatementSyntax lk:
                st.Add(st.Todo, "Lock (body kept, no locking)");
                Embedded(sb, lk.Statement, ind);
                break;
            case GotoStatementSyntax gt when gt.IsKind(SyntaxKind.GotoStatement) && gt.Expression is IdentifierNameSyntax gid:
                sb.Append(pad).Append("goto ").Append(Safe(gid.Identifier.Text)).Append(";\n");
                break;
            case LabeledStatementSyntax lbl:
                sb.Append(pad).Append(Safe(lbl.Identifier.Text)).Append(":;\n");
                S(sb, lbl.Statement, ind);
                break;
            default:
                sb.Append(pad).Append(TodoStmt(s.Kind().ToString(), s)).Append("\n");
                break;
        }
    }

    void LocalDecl(StringBuilder sb, LocalDeclarationStatementSyntax ld, string pad)
    {
        if (ld.UsingKeyword.Kind() != SyntaxKind.None)
        {
            LocalDeclCore(sb, ld, pad);
            foreach (var v in ld.Declaration.Variables)
                sb.Append(pad).Append("cs::Finally fin_").Append(finCounter++).Append("([&]() { cs::DisposeObj(").Append(Safe(v.Identifier.Text)).Append("); });\n");
            return;
        }
        LocalDeclCore(sb, ld, pad);
    }

    void LocalFunc(StringBuilder sb, LocalFunctionStatementSyntax lf, int ind)
    {
        string pad = new string(' ', ind * 4);
        var ms = model.GetDeclaredSymbol(lf) as IMethodSymbol;
        if (ms == null || ms.TypeParameters.Length > 0) { sb.Append(pad).Append(TodoStmt("LocalFunctionStatement", lf)).Append("\n"); return; }
        string ret = CppType(ms.ReturnType);
        var ps = ms.Parameters.Select(p => CppType(p.Type) + (p.RefKind != RefKind.None ? "&" : "") + " " + Safe(p.Name));
        var sig = ms.Parameters.Select(p => CppType(p.Type) + (p.RefKind != RefKind.None ? "&" : ""));
        sb.Append(pad).Append("std::function<").Append(ret).Append('(').Append(string.Join(", ", sig)).Append(")> ").Append(Safe(lf.Identifier.Text))
          .Append(" = [&](").Append(string.Join(", ", ps)).Append(") -> ").Append(ret).Append("\n");
        if (lf.Body != null) S(sb, lf.Body, ind);
        else sb.Append(pad).Append("{ ").Append(ret == "void" ? "" : "return ").Append(E(lf.ExpressionBody.Expression)).Append("; }\n");
        sb.Append(pad).Append(";\n");
    }

    // (a, b) => expr   /   x => { ... }   ==>   a C++ lambda. Captures by value ([=]: pointers and numbers copy fine, and a lambda stored in a field
    // outlives the frame that created it); a lambda that assigns a local or parameter declared outside it captures by reference ([&]) instead.
    string Lambda(AnonymousFunctionExpressionSyntax lam)
    {
        var ms = model.GetSymbolInfo(lam).Symbol as IMethodSymbol;
        if (ms == null) return Todo("LambdaNoSymbol", lam);
        if (lam.Modifiers.Any(SyntaxKind.AsyncKeyword)) return Todo("AsyncLambda", lam);
        string ret = CppType(ms.ReturnType);
        var ps = ms.Parameters.Select(p => CppType(p.Type) + (p.RefKind != RefKind.None ? "&" : "") + " " + Safe(p.Name));
        string cap = "[=]";
        if (IsNonLocalStatic(lam)) cap = "[]";   // static field initializer: a non-local lambda cannot have a capture-default
        try
        {
            var df = model.AnalyzeDataFlow(lam);
            if (df != null && df.Succeeded)
                foreach (var w in df.WrittenInside)
                    if ((w is ILocalSymbol || w is IParameterSymbol) && w.Locations.Length > 0 && w.Locations[0].IsInSource && !lam.Span.Contains(w.Locations[0].SourceSpan))
                    { cap = "[&]"; st.Add(st.Todo, "Lambda assigns a captured local (captured by reference)"); break; }
        }
        catch (Exception) { }
        var sb = new StringBuilder();
        sb.Append(cap).Append('(').Append(string.Join(", ", ps)).Append(") -> ").Append(ret).Append("\n");
        if (lam.Block != null) S(sb, lam.Block, 1);
        else if (lam.ExpressionBody != null) sb.Append("{ ").Append(ret == "void" ? "" : "return ").Append(E(lam.ExpressionBody)).Append("; }");
        else sb.Append("{ }");
        return sb.ToString();
    }

    void LocalDeclCore(StringBuilder sb, LocalDeclarationStatementSyntax ld, string pad)
    {
        foreach (var v in ld.Declaration.Variables)
        {
            var ls = model.GetDeclaredSymbol(v) as ILocalSymbol;
            string t = CppType(ls?.Type);
            if (ls != null && ls.RefKind != RefKind.None) t += "&";
            sb.Append(pad);
            if (ld.IsConst) sb.Append("const ");
            sb.Append(t).Append(' ').Append(Safe(v.Identifier.Text));
            if (v.Initializer != null)
            {
                string init = E(v.Initializer.Value);
                var it = model.GetTypeInfo(v.Initializer.Value).Type;
                if (ls != null && ls.Type.SpecialType == SpecialType.System_Object && NeedsPrimBox(v.Initializer.Value, it)) init = "new cs::Boxed<" + CppType(it) + ">(" + init + ")";
                sb.Append(" = ").Append(init);
            }
            sb.Append(";\n");
        }
    }

    // ---------- types ----------
    // every type declaration in the file, nested types before the type that contains them (a nested struct may be a
    // by-value member of its outer type, so it has to be defined first)
    void CollectTypes(SyntaxNode n, List<SyntaxNode> into)
    {
        foreach (var c in n.ChildNodes())
        {
            if (c is BaseTypeDeclarationSyntax) { CollectTypes(c, into); into.Add(c); }
            else if (c is DelegateDeclarationSyntax) into.Add(c);
            else if (c is BaseNamespaceDeclarationSyntax) CollectTypes(c, into);
        }
    }

    public (string, string) Run()
    {
        var hb = new StringBuilder();
        var cb = new StringBuilder();
        var decls = new List<SyntaxNode>();
        var deferred = new List<(INamedTypeSymbol outer, string h, string c)>();
        CollectTypes(tree.GetRoot(), decls);
        TypeCount = decls.Count;
        foreach (var d in decls)
        {
            switch (d)
            {
                case EnumDeclarationSyntax ed: EmitEnum(ed, hb); break;
                case TypeDeclarationSyntax td:
                    {
                        var tsym = model.GetDeclaredSymbol(td) as INamedTypeSymbol;
                        if (tsym != null && tsym.ContainingType != null)
                        {
                            usedOuter = false;
                            var h2 = new StringBuilder(); var c2 = new StringBuilder();
                            EmitType(td, h2, c2);
                            if (usedOuter) deferred.Add((tsym.ContainingType, h2.ToString(), c2.ToString()));
                            else { hb.Append(h2); cb.Append(c2); }
                            foreach (var dfr in deferred.Where(x => SymbolEqualityComparer.Default.Equals(x.outer, tsym)).ToList()) { hb.Append(dfr.h); cb.Append(dfr.c); deferred.Remove(dfr); }   // a type nested in a nested type waits for that nested type, not a top-level one
                        }
                        else
                        {
                            EmitType(td, hb, cb);
                            foreach (var dfr in deferred.Where(x => SymbolEqualityComparer.Default.Equals(x.outer, tsym)).ToList()) { hb.Append(dfr.h); cb.Append(dfr.c); deferred.Remove(dfr); }
                        }
                        break;
                    }
                case DelegateDeclarationSyntax: break;   // 'using Name = std::function<...>;' is in forward.h
                default: hb.Append(TodoStmt(d.Kind().ToString(), d)).Append("\n"); break;
            }
        }
        var h = new StringBuilder();
        h.Append("#pragma once\n#include \"cs_runtime.h\"\n#include \"forward.h\"\n");
        bool shimH = !ShimLeaf.Contains(selfHeader) && ShimRx.IsMatch(hb.ToString());
        if (shimH) h.Append("#include \"xna_shim.h\"\n");   // the hand-written XNA shim (platform/xna_shim.h); only leaf headers inside, so no cycles
        foreach (var n in hdrNeeds.OrderBy(x => x)) h.Append("#include \"").Append(n).Append("\"\n");
        h.Append("\n").Append(hb);
        var c = new StringBuilder();
        c.Append("#include \"").Append(selfHeader).Append("\"\n");
        if (!shimH && !ShimLeaf.Contains(selfHeader) && ShimRx.IsMatch(cb.ToString())) c.Append("#include \"xna_shim.h\"\n");
        foreach (var n in cppNeeds.Where(x => !hdrNeeds.Contains(x)).OrderBy(x => x)) c.Append("#include \"").Append(n).Append("\"\n");
        c.Append("\n").Append(cb);
        return (h.ToString(), c.ToString());
    }

    void EmitEnum(EnumDeclarationSyntax ed, StringBuilder hb)
    {
        var sym = model.GetDeclaredSymbol(ed) as INamedTypeSymbol;
        inHeader = true;
        string under = sym != null && sym.EnumUnderlyingType != null ? CppType(sym.EnumUnderlyingType) : "int32_t";
        string n = sym != null ? CName(sym) : ed.Identifier.Text;
        hb.Append("enum class ").Append(n).Append(" : ").Append(under).Append("\n{\n");
        foreach (var m in ed.Members)
        {
            hb.Append("    ").Append(Safe(m.Identifier.Text));
            if (m.EqualsValue != null) hb.Append(" = ").Append(E(m.EqualsValue.Value));
            hb.Append(",\n");
        }
        hb.Append("};\n");
        // C# allows bitwise operators on any enum; enum class needs them spelled out
        hb.Append("inline constexpr ").Append(n).Append(" operator|(").Append(n).Append(" a, ").Append(n).Append(" b) { return (").Append(n).Append(")((").Append(under).Append(")a | (").Append(under).Append(")b); }\n");
        hb.Append("inline constexpr ").Append(n).Append(" operator&(").Append(n).Append(" a, ").Append(n).Append(" b) { return (").Append(n).Append(")((").Append(under).Append(")a & (").Append(under).Append(")b); }\n");
        hb.Append("inline constexpr ").Append(n).Append(" operator^(").Append(n).Append(" a, ").Append(n).Append(" b) { return (").Append(n).Append(")((").Append(under).Append(")a ^ (").Append(under).Append(")b); }\n");
        hb.Append("inline constexpr ").Append(n).Append(" operator~(").Append(n).Append(" a) { return (").Append(n).Append(")(~(").Append(under).Append(")a); }\n");
        foreach (var bop in new[] { "|", "&", "^" })
            hb.Append("inline ").Append(n).Append("& operator").Append(bop).Append("=(").Append(n).Append("& a, ").Append(n).Append(" b) { return a = a ").Append(bop).Append(" b; }\n");
        hb.Append("inline constexpr ").Append(n).Append(" operator+(").Append(n).Append(" a, int b) { return (").Append(n).Append(")((").Append(under).Append(")a + b); }\n");
        hb.Append("inline constexpr ").Append(n).Append(" operator+(int a, ").Append(n).Append(" b) { return (").Append(n).Append(")(a + (").Append(under).Append(")b); }\n");
        hb.Append("inline constexpr ").Append(n).Append(" operator-(").Append(n).Append(" a, int b) { return (").Append(n).Append(")((").Append(under).Append(")a - b); }\n");
        hb.Append("inline constexpr int operator-(").Append(n).Append(" a, ").Append(n).Append(" b) { return (int)((").Append(under).Append(")a - (").Append(under).Append(")b); }\n");
        // an enum mixed with an int in a bitwise operator or a relational comparison (decompiled flag code: '(Buttons)(val | 0x1000)', '(key - 37) > 3')
        foreach (var bop in new[] { "|", "&", "^" })
        {
            hb.Append("inline constexpr ").Append(n).Append(" operator").Append(bop).Append("(").Append(n).Append(" a, int b) { return (").Append(n).Append(")((").Append(under).Append(")a ").Append(bop).Append(" b); }\n");
            hb.Append("inline constexpr ").Append(n).Append(" operator").Append(bop).Append("(int a, ").Append(n).Append(" b) { return (").Append(n).Append(")(a ").Append(bop).Append(" (").Append(under).Append(")b); }\n");
        }
        foreach (var rop in new[] { "<", ">", "<=", ">=" })
        {
            hb.Append("inline constexpr bool operator").Append(rop).Append("(").Append(n).Append(" a, int b) { return (int)a ").Append(rop).Append(" b; }\n");
            hb.Append("inline constexpr bool operator").Append(rop).Append("(int a, ").Append(n).Append(" b) { return a ").Append(rop).Append(" (int)b; }\n");
        }
        // C# lets an enum be compared with an int (typically the literal 0)
        hb.Append("inline constexpr bool operator==(").Append(n).Append(" a, int b) { return (int)a == b; }\n");
        hb.Append("inline constexpr bool operator!=(").Append(n).Append(" a, int b) { return (int)a != b; }\n");
        hb.Append("inline constexpr bool operator==(int a, ").Append(n).Append(" b) { return a == (int)b; }\n");
        hb.Append("inline constexpr bool operator!=(int a, ").Append(n).Append(" b) { return a != (int)b; }\n");
        if (sym != null && ReflectedEnums.Contains(sym.Name))
        {
            // replaces typeof(ResID).GetFields() (see BodyOverrides)
            hb.Append("#include <vector>\n#include <utility>\ninline const std::vector<std::pair<const char*, int>>& EnumFields_").Append(n).Append("()\n{\n    static const std::vector<std::pair<const char*, int>> v = {\n");
            foreach (var fm in sym.GetMembers().OfType<IFieldSymbol>().Where(q => q.HasConstantValue))
                hb.Append("        {\"").Append(fm.Name).Append("\", ").Append(Convert.ToInt64(fm.ConstantValue, CultureInfo.InvariantCulture)).Append("},\n");
            hb.Append("    };\n    return v;\n}\n");
        }
        // enum.ToString() prints the member name in C# (the game builds resource ids with it): a name table per enum for cs::ToStr
        if (sym != null && sym.EnumUnderlyingType != null && sym.EnumUnderlyingType.SpecialType != SpecialType.System_UInt64)
        {
            var seenVals = new HashSet<long>();
            var tb = new StringBuilder();
            foreach (var fm in sym.GetMembers().OfType<IFieldSymbol>().Where(q => q.HasConstantValue))
            {
                long lv = Convert.ToInt64(fm.ConstantValue, CultureInfo.InvariantCulture);
                if (seenVals.Add(lv)) tb.Append("        case ").Append(lv).Append("LL: return \"").Append(fm.Name).Append("\";\n");
            }
            if (tb.Length > 0)
                hb.Append("namespace cs { template <> struct EnumTable<").Append(n).Append("> { static const char* name(int64_t v) { switch (v) {\n").Append(tb).Append("        default: return nullptr; } } }; }\n");
        }
        hb.Append("\n");
    }

    // copyOf: for a struct constructor, a parameter of the struct's own type becomes 'const T&'
    // (C++ forbids a by-value copy constructor; the C# 'Rect(Rect r)' is exactly that).
    string Params(ParameterListSyntax pl, bool defaults, bool header, INamedTypeSymbol copyOf = null)
    {
        inHeader = header;
        var parts = new List<string>();
        foreach (var p in pl.Parameters)
        {
            var ps = model.GetDeclaredSymbol(p) as IParameterSymbol;
            string t = p.Default == null ? CppTypeDecl(ps?.Type) : CppType(ps?.Type);
            if (copyOf != null && ps != null && SymbolEqualityComparer.Default.Equals(ps.Type, copyOf)) t = "const " + t + "&";
            if (p.Modifiers.Any(SyntaxKind.RefKeyword) || p.Modifiers.Any(SyntaxKind.OutKeyword) || p.Modifiers.Any(SyntaxKind.InKeyword)) t += "&";
            string s = t + " " + Safe(p.Identifier.Text);
            if (defaults && p.Default != null) s += " = " + E(p.Default.Value);
            parts.Add(s);
        }
        return string.Join(", ", parts);
    }

    void Body(StringBuilder sb, SyntaxNode body, bool isVoid)
    {
        if (body is BlockSyntax b) S(sb, b, 0);
        else if (body is ArrowExpressionClauseSyntax ar) sb.Append("{\n    ").Append(isVoid ? "" : "return ").Append(E(ar.Expression)).Append(";\n}\n");
        else sb.Append("{\n}\n");
    }

    // headers xna_shim.h itself includes: they must never include it back
    static readonly HashSet<string> ShimLeaf = new HashSet<string> { "XnaEnums.h", "Viewport.h", "VertexPositionColorTexture.h", "GameTime.h", "XnaInput.h", "XnaTouch.h", "MediaState.h", "SoundState.h", "Point.h", "Keys.h", "Matrix.h", "Vector2.h", "Vector3.h", "Vector4.h", "Rectangle.h", "Color.h", "MathHelper.h", "PlayerIndex.h" };
    // classes that platform/xna_shim.h defines; a generated file that mentions one gets #include "xna_shim.h"
    static readonly System.Text.RegularExpressions.Regex ShimRx = new System.Text.RegularExpressions.Regex(
        @"\b(GraphicsResource|Texture|Texture2D|RenderTarget2D|GraphicsDevice|GraphicsDeviceManager|PresentationParameters|SamplerState|SamplerStateCollection|BlendState|DepthStencilState|RasterizerState|XnaEffect|BasicEffect|AlphaTestEffect|EffectPass|EffectTechnique|EffectPassCollection|Enumerator|SpriteBatch|VertexBuffer|IndexBuffer|VertexDeclaration|IVertexType|ContentManager|Game|GameWindow|MediaPlayer|MediaQueue|XnaSong|SoundEffect|SoundEffectInstance|Application|Context|Resources|DisplayMetrics|AssetManager|GameComponent|IGameComponent|GameComponentCollection|GraphicsAdapter|DisplayMode|GraphicsMetrics|GraphicsDeviceInformation|PreparingDeviceSettingsEventArgs|ExitingEventArgs|TextInputEventArgs)\b");

    static readonly HashSet<string> ReflectedEnums = new HashSet<string> { "ResID", "EAchievementType" };   // enums that get an EnumFields_<E>() name table

    // hand-written C++ bodies for methods that use reflection (kept in the project notes)
    static readonly Dictionary<string, string> BodyOverrides = new Dictionary<string, string> {
        // Vita native host (platform/bookworm_native.cpp): the C# bodies in shims_cs/Sexy/VitaHost.cs are placeholders
        ["NativeHost.DecodeImage"] = "{\n    extern cs::Array<uint32_t>* bookworm_decode_image(cs::Array<uint8_t>*, int&, int&);\n    return bookworm_decode_image(theData, theW, theH);\n}",
        ["NativeHost.HoverVolume"] = "{\n    extern float bookworm_hover_volume();\n    return bookworm_hover_volume();\n}",
        ["NativeHost.LoadPacked"] = "{\n    extern ::Texture2D* bookworm_pack_load(::GraphicsDevice*, const cs::String&, const cs::String&, uint32_t);\n    return bookworm_pack_load(theDevice, thePath, theMask, theSalt);\n}",
        ["NativeHost.StorePacked"] = "{\n    extern ::Texture2D* bookworm_pack_store(::GraphicsDevice*, const cs::String&, const cs::String&, uint32_t, const uint32_t*, int, int, int);\n    if (!thePixels) { return nullptr; }\n    return bookworm_pack_store(theDevice, thePath, theMask, theSalt, thePixels->begin(), thePixels->Length(), theW, theH);\n}",
        ["NativeHost.NoteLoad"] = "{\n    extern void bookworm_note_load(const cs::String&);\n    bookworm_note_load(thePath);\n}",
        ["NativeHost.FreeInts"] = "{\n    delete theInts;\n}",
        ["NativeHost.FreePixels"] = "{\n    extern void bookworm_untrack_pixels(const void*);\n    bookworm_untrack_pixels(thePixels);\n    delete thePixels;\n}",
        ["NativeHost.ThreadedLoading"] = "{\n    extern bool bookworm_threaded_loading();\n    return bookworm_threaded_loading();\n}",
        ["NativeHost.WaitUploads"] = "{\n    extern void bookworm_wait_uploads();\n    bookworm_wait_uploads();\n}",
        ["NativeHost.FreePhysObjs"] = "{\n    delete thePhysObjs;\n}",
        ["NativeHost.FreeBalls"] = "{\n    delete theBalls;\n}",
        ["NativeHost.FreeBytes"] = "{\n    delete theBytes;\n}",
        ["NativeHost.FreeFloats"] = "{\n    delete theFloats;\n}",
        ["NativeHost.FreeTriVerts"] = "{\n    delete theVerts;\n}",
        ["NativeHost.FreeBall"] = "{\n    delete theBall->mTrail;\n    delete theBall;\n}",
        ["NativeHost.FreeCollisions"] = "{\n    delete theInfos;\n}",
        ["NativeHost.FreeSyncIds"] = "{\n    delete theDict;\n}",
        ["NativeHost.FreeSyncObjs"] = "{\n    delete theDict;\n}",
        ["NativeHost.FreeDataReader"] = "{\n    delete theReader;\n}",
        ["NativeHost.FreeDataWriter"] = "{\n    delete theWriter;\n}",
        ["NativeHost.FreeVec2List"] = "{\n    delete theList;\n}",
        ["NativeHost.FreeTransform2D"] = "{\n    delete theTransform;\n}",
        ["NativeHost.FreeStringBuilder"] = "{\n    delete theBuilder;\n}",
        ["NativeHost.NextAfterPair"] = "{\n    auto& v = theSet->v;\n    auto it = std::upper_bound(v.begin(), v.end(), theCur, [&](const CollisionPair& a, const CollisionPair& b) { return theSet->cmp(a, b) < 0; });\n    if (it == v.end()) { return false; }\n    theNext = *it;\n    return true;\n}",
        ["EffectMgr.Bury"] = "{\n    static Effect* sGrave[600];\n    static int sPos = 0;\n    Effect* old = sGrave[sPos];\n    sGrave[sPos] = theEffect;\n    sPos = (sPos + 1) % 600;\n    if (old) delete old;\n}",
        ["NativeHost.Premultiply"] = "{\n    extern void bookworm_premultiply(uint32_t*, int, bool);\n    bookworm_premultiply(thePixels->begin(), thePixels->Length(), true);\n}",
        ["NativeHost.Unpremultiply"] = "{\n    extern void bookworm_premultiply(uint32_t*, int, bool);\n    bookworm_premultiply(thePixels->begin(), thePixels->Length(), false);\n}",
        ["NativeHost.MergeAlpha"] = "{\n    extern void bookworm_merge_alpha(uint32_t*, const uint32_t*, int);\n    bookworm_merge_alpha(theColor->begin(), theAlpha->begin(), theColor->Length());\n}",
        ["NativeHost.ExtrudeEdges"] = "{\n    extern void bookworm_extrude_edges(uint32_t*, int, int, const int*, int);\n    bookworm_extrude_edges(thePixels->begin(), theW, theH, theRects->begin(), theCount);\n}",
        ["NativeHost.ResizeBits"] = "{\n    extern void bookworm_resize_bits(const uint32_t*, int, int, uint32_t*, int, int);\n    bookworm_resize_bits(theSrc->begin(), theSrcW, theSrcH, theDst->begin(), theDstW, theDstH);\n}",
        ["NativeHost.GpuConfirm"] = "{\n    extern bool bookworm_gpu_confirm(int);\n    return bookworm_gpu_confirm(theMinPresents);\n}",
        ["NativeHost.ConfirmPresents"] = "{\n    extern int bookworm_confirm_presents();\n    return bookworm_confirm_presents();\n}",
        ["NativeHost.PromptStart"] = "{\n    extern bool bookworm_prompt_start(const cs::String&);\n    return bookworm_prompt_start(theText);\n}",
        ["NativeHost.PromptPoll"] = "{\n    extern int bookworm_prompt_poll();\n    return bookworm_prompt_poll();\n}",
        ["NativeHost.PromptText"] = "{\n    extern cs::String bookworm_prompt_text();\n    return bookworm_prompt_text();\n}",
        ["NativeHost.MusicOpen"] = "{\n    extern int bookworm_music_open(const cs::String&);\n    return bookworm_music_open(thePath);\n}",
        ["NativeHost.MusicPlay"] = "{\n    extern void bookworm_music_play(int, bool);\n    bookworm_music_play(theId, theLoop);\n}",
        ["NativeHost.MusicStop"] = "{\n    extern void bookworm_music_stop();\n    bookworm_music_stop();\n}",
        ["NativeHost.MusicPause"] = "{\n    extern void bookworm_music_pause();\n    bookworm_music_pause();\n}",
        ["NativeHost.MusicResume"] = "{\n    extern void bookworm_music_resume();\n    bookworm_music_resume();\n}",
        ["NativeHost.SnapshotRequest"] = "{\n    extern void bookworm_snapshot_request();\n    bookworm_snapshot_request();\n}",
        ["NativeHost.SnapshotState"] = "{\n    extern int bookworm_snapshot_state();\n    return bookworm_snapshot_state();\n}",
        ["NativeHost.SnapshotDraw"] = "{\n    extern void bookworm_snapshot_draw(int, int);\n    bookworm_snapshot_draw(theOffset, theHeight);\n}",
        ["NativeHost.SnapshotFree"] = "{\n    extern void bookworm_snapshot_free();\n    bookworm_snapshot_free();\n}",
        ["NativeHost.MusicSetVolume"] = "{\n    extern void bookworm_music_volume(float);\n    bookworm_music_volume(theVolume);\n}",
        ["NativeHost.MusicIsStopped"] = "{\n    extern bool bookworm_music_is_stopped();\n    return bookworm_music_is_stopped();\n}",
        ["NativeHost.MusicClose"] = "{\n    extern void bookworm_music_close(int);\n    bookworm_music_close(theId);\n}",
        ["Res.GetAllEnum"] = "{\n    cs::List<cs::String>* list = new cs::List<cs::String>();\n    for (const auto& f : EnumFields_ResID())\n        if (f.second == (int)id) list->Add(cs::String(f.first));\n    return list;\n}",
    };

    void EmitFn(string cls, string ret, string fn, string pDecl, string pDef, string pre, string post, SyntaxNode body, bool isVoid, StringBuilder hb, StringBuilder cb, string ctorInit = "")
    {
        string sp = ret.Length > 0 ? " " : "";
        if (inlineBodies)
        {
            hb.Append("    ").Append(pre).Append(ret).Append(sp).Append(fn).Append("(").Append(pDecl).Append(")").Append(post);
            if (body == null) { hb.Append(";\n"); return; }
            inHeader = true;
            hb.Append(ctorInit).Append("\n");
            Body(hb, body, isVoid);
            hb.Append("\n");
            return;
        }
        hb.Append("    ").Append(pre).Append(ret).Append(sp).Append(fn).Append("(").Append(pDecl).Append(")").Append(post).Append(";\n");
        if (body == null) return;
        inHeader = false;
        cb.Append(ret).Append(sp).Append(cls).Append("::").Append(fn).Append("(").Append(pDef).Append(")").Append(ctorInit).Append("\n");
        if (BodyOverrides.TryGetValue(cls + "." + fn, out var ovr)) { cb.Append(ovr); cb.Append("\n"); return; }
        Body(cb, body, isVoid);
        cb.Append("\n");
    }

    void EmitType(TypeDeclarationSyntax td, StringBuilder hb, StringBuilder cb)
    {
        var sym = model.GetDeclaredSymbol(td) as INamedTypeSymbol;
        if (sym == null || (sym.Arity > 0 && sym.ContainingType != null && sym.ContainingType.Arity > 0) || (sym.ContainingType != null && sym.ContainingType.Arity > 0) || td is RecordDeclarationSyntax)
        {
            hb.Append(TodoStmt(sym != null && sym.Arity > 0 ? "GenericType" : "RecordType", td)).Append("\n");
            return;
        }
        bool generic = sym.Arity > 0;
        curType = sym;
        inlineBodies = generic; forceFull = generic;
        string name = CName(sym);
        bool isIface = td is InterfaceDeclarationSyntax;
        inHeader = true;
        var bases = new List<string>();
        bool libRoot = false;
        if (td.BaseList != null)
        {
            foreach (var bt in td.BaseList.Types)
            {
                var bs = model.GetTypeInfo(bt.Type).Type as INamedTypeSymbol;
                if (bt.Type is GenericNameSyntax gn && gn.Identifier.Text == "ContentTypeReader" && gn.TypeArgumentList.Arguments.Count == 1)
                {
                    bases.Add("public ContentTypeReader<" + CppType(model.GetTypeInfo(gn.TypeArgumentList.Arguments[0]).Type) + ">");
                    libRoot = true;
                    continue;
                }
                if (bs != null && bs.TypeKind == TypeKind.Error && ShimBases.Contains(bs.Name))
                { string xb = XnaName(bs.Name); lock (XnaPtr) XnaPtr.Add(xb); bases.Add("public " + xb); libRoot = true; continue; }   // Game, ContentManager, ...: defined in platform/xna_shim.h
                if (bs == null || bs.TypeKind == TypeKind.Error) { st.Add(st.Unresolved, bt.Type.ToString()); continue; }
                if (IsUser(bs) && bs.TypeKind == TypeKind.Interface && sym.BaseType != null && IsUser(sym.BaseType) && sym.BaseType.AllInterfaces.Any(ii => SymbolEqualityComparer.Default.Equals(ii, bs))) { Need(bs, true); continue; }   // an ancestor class already carries this interface
                if (IsUser(bs)) { Need(bs, true); bases.Add("public " + CName(bs) + (bs.TypeArguments.Length > 0 ? "<" + string.Join(", ", bs.TypeArguments.Select(CppType)) + ">" : "")); }
                else
                {
                    st.Add(st.LibUse, "base " + bs.Name);
                    if (bs.TypeKind == TypeKind.Class && bs.SpecialType != SpecialType.System_Object) { bases.Add("public " + LibName(bs)); libRoot = true; }
                    else if (bs.TypeKind == TypeKind.Interface && (bs.Name == "IAsyncResult" || bs.Name == "IDisposable")) bases.Add("public cs::" + bs.Name);
                }
            }
        }
        // every root class derives from cs::Object so that 'override' on Equals/GetHashCode/ToString is valid
        bool userClassBase = libRoot || td.BaseList != null && td.BaseList.Types.Any(bt2 => model.GetTypeInfo(bt2.Type).Type is INamedTypeSymbol b2 && IsUser(b2) && b2.TypeKind == TypeKind.Class);
        if (sym.TypeKind == TypeKind.Class && !userClassBase) bases.Insert(0, "public cs::Object");
        curIsStruct = sym.TypeKind == TypeKind.Struct;
        if (generic) hb.Append("template <").Append(string.Join(", ", sym.TypeParameters.Select(tp => "class " + tp.Name))).Append(">\n");
        hb.Append("struct ").Append(name);
        if (bases.Count > 0) hb.Append(" : ").Append(string.Join(", ", bases));
        hb.Append("\n{\n");
        if (isIface) hb.Append("    virtual ~").Append(name).Append("() {}\n");
        bool structHasCtor = sym.TypeKind == TypeKind.Struct && (td.ParameterList != null || td.Members.OfType<ConstructorDeclarationSyntax>().Any(c => !c.Modifiers.Any(SyntaxKind.StaticKeyword)));
        primaryInits = td.ParameterList != null ? new List<string>() : null;
        if (structHasCtor) hb.Append("    ").Append(name).Append("() = default;\n");
        var after = new List<(string decl, string def)>();
        if (sym.TypeKind == TypeKind.Class && sym.BaseType != null && IsUser(sym.BaseType) && sym.BaseType.Arity == 0 && sym.Arity == 0)
        {
            var mine = new HashSet<string>(sym.GetMembers().OfType<IMethodSymbol>().Where(q1 => q1.MethodKind == MethodKind.Ordinary && !q1.IsStatic).Select(q1 => MethodName(q1)));
            var inherited = new HashSet<string>();
            for (var anc = sym.BaseType; anc != null && IsUser(anc); anc = anc.BaseType)
                foreach (var q2 in anc.GetMembers().OfType<IMethodSymbol>().Where(q3 => q3.MethodKind == MethodKind.Ordinary && !q3.IsStatic && q3.DeclaredAccessibility != Accessibility.Private)) inherited.Add(MethodName(q2));
            foreach (var nme in mine.Where(inherited.Contains).OrderBy(q4 => q4, StringComparer.Ordinal))
                hb.Append("    using ").Append(CName(sym.BaseType)).Append("::").Append(nme).Append(";\n");
        }
        foreach (var m in td.Members) EmitMember(m, name, isIface, hb, cb, after);
        if (sym.TypeKind == TypeKind.Class && !isIface && sym.Arity == 0)
        {
            // C++ does not let a base-class member implement an interface method of a different base: forward it explicitly
            foreach (var itf in sym.Interfaces.Where(qi => IsUser(qi) && qi.Arity == 0))
                foreach (var im in new[] { itf }.Concat(itf.AllInterfaces.Where(qj => IsUser(qj) && qj.Arity == 0)).SelectMany(qk => qk.GetMembers().OfType<IMethodSymbol>().Where(ql => ql.MethodKind == MethodKind.Ordinary)))
                {
                    var impl = sym.FindImplementationForInterfaceMember(im) as IMethodSymbol;
                    if (impl == null || SymbolEqualityComparer.Default.Equals(impl.ContainingType, sym) || !IsUser(impl.ContainingType) || impl.ContainingType.TypeKind != TypeKind.Class || impl.ContainingType.Arity > 0) continue;
                    if (!sym.GetMembers().OfType<IMethodSymbol>().All(qm => !(qm.Name == impl.Name && qm.Parameters.Length == impl.Parameters.Length))) continue;
                    string ps = string.Join(", ", im.Parameters.Select(qn => CppType(qn.Type) + (qn.RefKind != RefKind.None ? "&" : "") + " " + Safe(qn.Name)));
                    string asg = string.Join(", ", im.Parameters.Select(qo => Safe(qo.Name)));
                    string rt = CppType(im.ReturnType);
                    hb.Append("    ").Append(rt).Append(' ').Append(MethodName(im)).Append('(').Append(ps).Append(") override { ")
                      .Append(rt == "void" ? "" : "return ").Append(CName(impl.ContainingType)).Append("::").Append(MethodName(impl)).Append('(').Append(asg).Append("); }\n");
                    Need(impl.ContainingType, true);
                }
        }
        if (td.ParameterList != null)
        {
            // primary constructor: 'Name(params)' assigns the field/property initializers that were deferred
            inHeader = true;
            hb.Append("    ").Append(name).Append("(").Append(Params(td.ParameterList, true, true)).Append(")\n    {\n");
            foreach (var pi in primaryInits) hb.Append("        ").Append(pi).Append("\n");
            hb.Append("    }\n");
        }
        primaryInits = null;
        hb.Append("};\n");
        foreach (var (decl, def) in after) { hb.Append(decl).Append("\n"); cb.Append(def).Append("\n"); }
        hb.Append("\n");
        inlineBodies = false; forceFull = false;
    }

    void EmitMember(MemberDeclarationSyntax m, string name, bool isIface, StringBuilder hb, StringBuilder cb, List<(string decl, string def)> after)
    {
        switch (m)
        {
            case FieldDeclarationSyntax fd:
                {
                    bool isStatic = fd.Modifiers.Any(SyntaxKind.StaticKeyword);
                    bool isConst = fd.Modifiers.Any(SyntaxKind.ConstKeyword);
                    foreach (var v in fd.Declaration.Variables)
                    {
                        var fs = model.GetDeclaredSymbol(v) as IFieldSymbol;
                        inHeader = true;
                        string t = CppType(fs?.Type);
                        string vn = Safe(v.Identifier.Text);
                        string init = v.Initializer != null ? E(v.Initializer.Value) : null;
                        if (isConst && init != null)
                        {
                            bool prim = fs != null && fs.Type.SpecialType != SpecialType.System_String && fs.Type.IsValueType;
                            hb.Append("    static ").Append(prim ? "constexpr " : "inline const ").Append(t).Append(' ').Append(vn).Append(" = ").Append(init).Append(";\n");
                        }
                        else if (isStatic && inlineBodies)
                        {
                            hb.Append("    inline static ").Append(t).Append(' ').Append(vn);
                            if (init != null) hb.Append(" = ").Append(init);
                            hb.Append(";\n");
                        }
                        else if (isStatic)
                        {
                            hb.Append("    static ").Append(t).Append(' ').Append(vn).Append(";\n");
                            inHeader = false;
                            cb.Append(t).Append(' ').Append(name).Append("::").Append(vn);
                            if (v.Initializer != null) cb.Append(" = ").Append(E(v.Initializer.Value));
                            cb.Append(";\n");
                        }
                        else
                        {
                            hb.Append("    ").Append(t).Append(' ').Append(vn);
                            if (init != null && primaryInits != null) primaryInits.Add(vn + " = " + init + ";");
                            else if (init != null) hb.Append(" = ").Append(init);
                            else hb.Append("{}");   // C# zero-initializes every field; C++ 'new T()' would leave it indeterminate (crashed on the Vita: null checks on garbage pointers)
                            hb.Append(";\n");
                        }
                    }
                    break;
                }
            case EventFieldDeclarationSyntax efd:
                {
                    foreach (var v in efd.Declaration.Variables)
                    {
                        var es = model.GetDeclaredSymbol(v) as IEventSymbol;
                        inHeader = true;
                        hb.Append("    ").Append(efd.Modifiers.Any(SyntaxKind.StaticKeyword) ? "inline static " : "")
                          .Append("cs::Event<").Append(CppType(es?.Type)).Append("> ").Append(Safe(v.Identifier.Text)).Append(";\n");
                    }
                    break;
                }
            case IndexerDeclarationSyntax ixd when ixd.ExpressionBody != null && ixd.ParameterList.Parameters.Count == 1 && !isIface && !ixd.Modifiers.Any(SyntaxKind.AbstractKeyword):
                {
                    var ixs = model.GetDeclaredSymbol(ixd) as IPropertySymbol;
                    inHeader = true;
                    var ip0 = ixs.Parameters[0];
                    hb.Append("    ").Append(CppType(ixs.Type)).Append(" get_Item(").Append(CppType(ip0.Type)).Append(' ').Append(Safe(ip0.Name)).Append(") { return ")
                      .Append(E(ixd.ExpressionBody.Expression)).Append("; }\n");
                    break;
                }
            case PropertyDeclarationSyntax pd:
                {
                    var ps = model.GetDeclaredSymbol(pd) as IPropertySymbol;
                    inHeader = true;
                    if (ps == null || pd.AccessorList == null)
                    {
                        if (ps != null && pd.ExpressionBody != null && !isIface && !pd.Modifiers.Any(SyntaxKind.AbstractKeyword)) { /* expression-bodied: handled below */ }
                        else { hb.Append("    ").Append(TodoStmt("InterfaceOrAbstractProperty", pd)).Append("\n"); break; }
                    }
                    if (isIface || pd.Modifiers.Any(SyntaxKind.AbstractKeyword))
                    {
                        string at0 = CppType(ps.Type), an0 = Safe(pd.Identifier.Text);
                        foreach (var acc0 in pd.AccessorList.Accessors)
                        {
                            if (acc0.Keyword.Kind() == SyntaxKind.GetKeyword) hb.Append("    virtual ").Append(at0).Append(" get_").Append(an0).Append("() = 0;\n");
                            else if (acc0.Keyword.Kind() == SyntaxKind.SetKeyword) hb.Append("    virtual void set_").Append(an0).Append("(").Append(at0).Append(" value) = 0;\n");
                        }
                        break;
                    }
                    string t = CppType(ps.Type);
                    string pn = Safe(pd.Identifier.Text);
                    bool isStatic = pd.Modifiers.Any(SyntaxKind.StaticKeyword);
                    if (IsAuto(ps))
                    {
                        string init = pd.Initializer != null ? E(pd.Initializer.Value) : null;
                        if (isStatic && inlineBodies)
                        {
                            hb.Append("    inline static ").Append(t).Append(' ').Append(pn);
                            if (init != null) hb.Append(" = ").Append(init);
                            hb.Append(";\n");
                        }
                        else if (isStatic)
                        {
                            hb.Append("    static ").Append(t).Append(' ').Append(pn).Append(";\n");
                            inHeader = false;
                            cb.Append(t).Append(' ').Append(name).Append("::").Append(pn);
                            if (pd.Initializer != null) cb.Append(" = ").Append(E(pd.Initializer.Value));
                            cb.Append(";\n");
                        }
                        else
                        {
                            hb.Append("    ").Append(t).Append(' ').Append(pn);
                            if (init != null && primaryInits != null) primaryInits.Add(pn + " = " + init + ";");
                            else if (init != null) hb.Append(" = ").Append(init);
                            hb.Append(";\n");
                        }
                        break;
                    }
                    string pre = isStatic ? "static " : pd.Modifiers.Any(SyntaxKind.VirtualKeyword) ? "virtual " : "";
                    string post = pd.Modifiers.Any(SyntaxKind.OverrideKeyword) ? " override" : "";
                    if (pd.AccessorList != null && pd.AccessorList.Accessors.All(a0 => a0.Body == null && a0.ExpressionBody == null))
                    {
                        // auto property that is virtual/override: backing field + inline accessors
                        string bf = "_" + pn + "_";
                        hb.Append("    ").Append(t).Append(' ').Append(bf);
                        if (pd.Initializer != null) hb.Append(" = ").Append(E(pd.Initializer.Value));
                        hb.Append(";\n");
                        foreach (var a1 in pd.AccessorList.Accessors)
                        {
                            if (a1.Keyword.Kind() == SyntaxKind.GetKeyword) hb.Append("    ").Append(pre).Append(t).Append(" get_").Append(pn).Append("()").Append(post).Append(" { return ").Append(bf).Append("; }\n");
                            else hb.Append("    ").Append(pre).Append("void set_").Append(pn).Append("(").Append(t).Append(" value)").Append(post).Append(" { ").Append(bf).Append(" = value; }\n");
                        }
                        break;
                    }
                    if (pd.ExpressionBody != null)
                        EmitFn(name, t, "get_" + pn, "", "", pre, post, pd.ExpressionBody, false, hb, cb);
                    else if (pd.AccessorList != null)
                    {
                        foreach (var acc in pd.AccessorList.Accessors)
                        {
                            SyntaxNode body = acc.Body ?? (SyntaxNode)acc.ExpressionBody;
                            inHeader = true;
                            if (acc.Keyword.Kind() == SyntaxKind.GetKeyword) EmitFn(name, t, "get_" + pn, "", "", pre, post, body, false, hb, cb);
                            else if (acc.Keyword.Kind() == SyntaxKind.SetKeyword) EmitFn(name, "void", "set_" + pn, t + " value", t + " value", pre, post, body, true, hb, cb);
                            else hb.Append("    ").Append(TodoStmt("PropertyAccessor", acc)).Append("\n");
                        }
                    }
                    break;
                }
            case MethodDeclarationSyntax md:
                {
                    var ms = model.GetDeclaredSymbol(md) as IMethodSymbol;
                    if (ms != null && ms.IsGenericMethod && md.ExplicitInterfaceSpecifier == null)
                    {
                        if (ms.IsExtensionMethod && (ms.Name == "size" || ms.Name == "back" || ms.Name == "front" || ms.Name == "Reserve" || ms.Name == "Resize"))
                        {
                            hb.Append("    // extension method ").Append(ms.Name).Append(" is a member of cs::List in the runtime\n");
                            break;
                        }
                        SyntaxNode gbody = md.Body ?? (SyntaxNode)md.ExpressionBody;
                        bool gvirt = isIface || md.Modifiers.Any(SyntaxKind.AbstractKeyword) || md.Modifiers.Any(SyntaxKind.VirtualKeyword) || md.Modifiers.Any(SyntaxKind.OverrideKeyword);
                        if (gbody == null && (isIface || md.Modifiers.Any(SyntaxKind.AbstractKeyword)) && !md.Modifiers.Any(SyntaxKind.OverrideKeyword) && !ms.IsExtensionMethod)
                        {
                            // abstract generic method: no templates through a vtable, the type arguments travel as std::type_info
                            inHeader = true;
                            string vps = Params(md.ParameterList, true, true);
                            string tis = string.Join(", ", ms.TypeParameters.Select(tp => "const std::type_info& ti_" + tp.Name));
                            hb.Append("    virtual ").Append(CppType(ms.ReturnType)).Append(' ').Append(MethodName(ms)).Append('(').Append(vps).Append(vps.Length > 0 ? ", " : "").Append(tis).Append(") = 0;\n");
                            break;
                        }
                        if (gvirt || gbody == null || inlineBodies) { hb.Append("    ").Append(TodoStmt("GenericMethod", md)).Append("\n"); break; }
                        inHeader = true; bool savedForce = forceFull; forceFull = true; inlineBodies = true;
                        string gret = CppType(ms.ReturnType);
                        string gpD = Params(md.ParameterList, true, true);
                        inHeader = true;
                        string gtp = "template <" + string.Join(", ", ms.TypeParameters.Select(tp => "class " + tp.Name)) + ">";
                        hb.Append("    ").Append(gtp).Append("\n");
                        EmitFn(name, gret, MethodName(ms), gpD, gpD, md.Modifiers.Any(SyntaxKind.StaticKeyword) ? "static " : "", "", gbody, ms.ReturnsVoid, hb, cb);
                        inlineBodies = false; forceFull = savedForce;
                        break;
                    }
                    if (ms == null)
                    {
                        hb.Append("    ").Append(TodoStmt("ExplicitInterfaceMethod", md)).Append("\n");
                        break;
                    }
                    if (md.ExplicitInterfaceSpecifier != null)
                    {
                        // 'T IFoo.M(...)': the interface's pure virtual M is overridden by a plain method called M
                        inHeader = true;
                        string xret = CppTypeDecl(ms.ReturnType);
                        string xD = Params(md.ParameterList, true, true);
                        string xF = Params(md.ParameterList, false, false);
                        EmitFn(name, xret, ms.ExplicitInterfaceImplementations.Length > 0 ? MethodName(ms.ExplicitInterfaceImplementations[0]) : Safe(md.Identifier.Text), xD, xF, "", curIsStruct ? "" : " override", md.Body ?? (SyntaxNode)md.ExpressionBody, ms.ReturnsVoid, hb, cb);
                        break;
                    }
                    inHeader = true;
                    string ret = CppTypeDecl(ms.ReturnType);
                    string pD = Params(md.ParameterList, true, true);
                    string pF = Params(md.ParameterList, false, false);
                    string pre = "", post = "";
                    SyntaxNode body = md.Body ?? (SyntaxNode)md.ExpressionBody;
                    if (md.Modifiers.Any(SyntaxKind.StaticKeyword)) pre = "static ";
                    else if (isIface && body != null) pre = "virtual ";   // C# default interface method: a virtual with a body (implementers need not override it)
                    else if (isIface || md.Modifiers.Any(SyntaxKind.AbstractKeyword)) { pre = "virtual "; post = " = 0"; body = null; }
                    else if (md.Modifiers.Any(SyntaxKind.VirtualKeyword)) pre = "virtual ";
                    else if (md.Modifiers.Any(SyntaxKind.OverrideKeyword)) post = " override";
                    if (curIsStruct && md.Modifiers.Any(SyntaxKind.OverrideKeyword)) post = "";   // structs have no C++ base to override
                    EmitFn(name, ret, MethodName(ms), pD, pF, pre, post, body, ms.ReturnsVoid, hb, cb);
                    break;
                }
            case ConstructorDeclarationSyntax cd:
                {
                    SyntaxNode body = cd.Body ?? (SyntaxNode)cd.ExpressionBody;
                    if (cd.Modifiers.Any(SyntaxKind.StaticKeyword) && inlineBodies) { hb.Append("    ").Append(TodoStmt("GenericStaticCtor", cd)).Append("\n"); break; }
                    if (cd.Modifiers.Any(SyntaxKind.StaticKeyword))
                    {
                        StaticCtors.Add((selfHeader, name));
                        inHeader = true;
                        EmitFn(name, "void", "cctor", "", "", "static ", "", body, true, hb, cb);
                        break;
                    }
                    inHeader = true;
                    var csym = model.GetDeclaredSymbol(cd) as IMethodSymbol;
                    INamedTypeSymbol copyOf = csym != null && csym.ContainingType.TypeKind == TypeKind.Struct ? csym.ContainingType : null;
                    string pD = Params(cd.ParameterList, true, true, copyOf);
                    string pF = Params(cd.ParameterList, false, false, copyOf);
                    string init = "";
                    if (cd.Initializer != null)
                    {
                        var isym = model.GetSymbolInfo(cd.Initializer).Symbol as IMethodSymbol;
                        string target = cd.Initializer.ThisOrBaseKeyword.Kind() == SyntaxKind.BaseKeyword ? (isym != null ? CName(isym.ContainingType) : (curType?.BaseType != null && curType.BaseType.TypeKind == TypeKind.Error && ShimBases.Contains(curType.BaseType.Name) ? XnaName(curType.BaseType.Name) : TodoCount("BaseCtor"))) : name;
                        init = " : " + target + "(" + Args(cd.Initializer.ArgumentList, isym) + ")";
                    }
                    EmitFn(name, "", name, pD, pF, "", "", body, true, hb, cb, init);
                    break;
                }
            case OperatorDeclarationSyntax od:
                {
                    var os = model.GetDeclaredSymbol(od) as IMethodSymbol;
                    inHeader = true;
                    string ret = CppTypeDecl(os?.ReturnType);
                    string pD = Params(od.ParameterList, false, true);
                    string pF = Params(od.ParameterList, false, false);
                    if (os != null && !curIsStruct)
                    {
                        // classes are used through pointers, so a free operator is not valid C++: emit static op_X(...)
                        EmitFn(name, ret, os.Name, pD, pF, "static ", "", od.Body ?? (SyntaxNode)od.ExpressionBody, false, hb, cb);
                        break;
                    }
                    string sig = ret + " operator" + od.OperatorToken.Text + "(";
                    var sb = new StringBuilder();
                    sb.Append(sig).Append(pF).Append(")\n");
                    inFreeOp = true;
                    Body(sb, od.Body ?? (SyntaxNode)od.ExpressionBody, false);
                    inFreeOp = false;
                    after.Add((sig + pD + ");", sb.ToString()));
                    break;
                }
            case ConversionOperatorDeclarationSyntax cvd:
                {
                    var cos = model.GetDeclaredSymbol(cvd) as IMethodSymbol;
                    if (cos == null) { hb.Append("    ").Append(TodoStmt("ConversionOperatorDeclaration", cvd)).Append("\n"); break; }
                    inHeader = true;
                    string cret = CppTypeDecl(cos.ReturnType);
                    string cpD = Params(cvd.ParameterList, false, true);
                    string cpF = Params(cvd.ParameterList, false, false);
                    EmitFn(name, cret, ConvName(cos), cpD, cpF, "static ", "", cvd.Body ?? (SyntaxNode)cvd.ExpressionBody, false, hb, cb);
                    break;
                }
            case DestructorDeclarationSyntax:
                st.Add(st.LibUse, "NOTE finalizer dropped");
                hb.Append("    // finalizer dropped\n");
                break;
            case BaseTypeDeclarationSyntax:
            case DelegateDeclarationSyntax:
                break;   // nested types are emitted separately, before this type
            default:
                hb.Append("    ").Append(TodoStmt(m.Kind().ToString(), m)).Append("\n");
                break;
        }
    }
}
