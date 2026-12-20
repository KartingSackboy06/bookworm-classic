// AppResources.h - hand-written replacement for ZumasRevenge/AppResources.cs (exclude that file from translation).
// The 864 string properties in the original are never used directly: the game goes through
// TextManager.getString -> AppResources.ResourceManager.GetString(name, culture). So only the three members
// TextManager touches are provided. The string tables are generated from the .resx files (see tools/gen_resources.py).
#pragma once
#include "cs_resources.h"

void cs_register_app_resources(cs::ResourceManager* rm);   // defined in the generated AppResources_data.cpp

struct AppResources {
    static cs::ResourceManager* get_ResourceManager() {
        static cs::ResourceManager* rm = [] { auto* r = new cs::ResourceManager(); cs_register_app_resources(r); return r; }();
        return rm;
    }
    static cs::CultureInfo*& CultureRef() { static cs::CultureInfo* c = nullptr; return c; }
    static cs::CultureInfo* get_Culture() { return CultureRef(); }
    static void set_Culture(cs::CultureInfo* c) { CultureRef() = c; }
};
