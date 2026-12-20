// monogame_content.h - the few MonoGame content types the game's own readers touch.  v0.1
// Global namespace, because the translator emits unresolved MonoGame types by bare name.
//
//  * ContentReader is a BinaryReader in MonoGame. Here it is an alias for a BinaryReader pointer, so that translated
//    code such as  ((BinaryReader)(object)input).ReadInt32()  becomes
//    static_cast<cs::BinaryReader*>(static_cast<cs::Object*>(input))->ReadInt32()  and compiles unchanged.
//  * ContentTypeReader<T> is the base of ResourceXmlReader and LevelsXmlReader. T is the C++ type of the result
//    (a pointer for user classes: ContentTypeReader<ResourceManager*>). The hand-written content manager calls Read().
//    NOTE: the translator currently drops unresolved base classes, so it must emit this base (with its type arguments)
//    or the 'override' on Read fails to compile.
//  * TitleContainer.OpenStream: opens a file under a root folder (set once at startup).
#pragma once
#include "cs_io.h"
#include <string>

// The game asks for "Content/<x>" (the Android asset folder). On the Vita the same files live in <root>/assets/<x>
// (ux0:data/zuma/assets), so the first path component "Content" is replaced by "assets". Other paths are left alone.
inline std::string xna_map_content_path(std::string p)
{
    for (auto& c : p) if (c == '\\') c = '/';
    while (!p.empty() && p[0] == '/') p.erase(0, 1);
    if (p == "Content") return "assets";
    if (p.compare(0, 8, "Content/") == 0) return "assets/" + p.substr(8);
    return p;
}

using ContentReader = cs::BinaryReader*;

template <class T>
struct ContentTypeReader : cs::Object {
    virtual T Read(ContentReader input, T existingInstance) = 0;
};

struct TitleContainer {
    static cs::String& Root() { static cs::String root(""); return root; }
    static void SetRoot(const cs::String& r) { Root() = r; }
    static cs::Stream* OpenStream(const cs::String& name) {
        if (name.IsNull()) cs::Throw("ArgumentNullException: name");
        return new cs::FileStream(cs::Path::Combine(Root(), cs::String(xna_map_content_path(name.str()))), cs::FileMode::Open, cs::FileAccess::Read, cs::FileShare::Read);
    }
};
