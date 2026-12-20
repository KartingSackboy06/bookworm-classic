#include "cs_resources.h"
#include "AppResources.h"
#include <cassert>
void cs_register_test(cs::ResourceManager*);
struct P { const char* n; const char* v; };
static const P expected[] = {
#include "expected.inc"
};
int main() {
    // synthetic table: escaping, culture fallback, null on missing
    cs::ResourceManager rm; cs_register_test(&rm);
    cs::CultureInfo en("en-US"), fr("fr-FR"), frca("fr-CA"), de("de-DE"), inv("");
    assert(rm.GetString("HELLO", &en) == "Hello \"World\" \\ back");
    assert(rm.GetString("HELLO", &fr) == "Bonjour");                // fr-FR -> parent fr
    assert(rm.GetString("HELLO", &frca) == "Allo");                 // exact fr-CA wins
    assert(rm.GetString("HELLO", &de) == "Hello \"World\" \\ back"); // no de table -> neutral
    assert(rm.GetString("ONLY_NEUTRAL", &fr) == "neutral only");    // missing in fr -> neutral
    assert(rm.GetString("TRI", &inv) == "what?" "?=is?? this");
    assert(rm.GetString("MULTI", &inv) == "line1\nline2");
    assert(rm.GetString("EMPTY", &inv) == "" && rm.GetString("EMPTY", &inv) != nullptr);
    assert(rm.GetString("ACC", &inv) == "caf\xC3\xA9 \xE2\x84\xA2 & <b>");
    assert(rm.GetString("aLower", &inv) == "lowercase sorts after uppercase");
    assert(rm.GetString("NOPE", &en) == nullptr && rm.GetString("BIN", &en) == nullptr);   // missing / binary entries -> null
    assert(rm.GetString("HELLO") == "Hello \"World\" \\ back");     // null culture -> CurrentUICulture (en-US)
    cs::CultureInfo::SetCurrentUICulture(&fr); assert(rm.GetString("HELLO") == "Bonjour");
    assert(fr.TwoLetterISOLanguageName() == "fr" && cs::CultureInfo::InvariantCulture()->Name() == "");
    assert(cs::Thread::CurrentThread()->CurrentUICulture() == &fr);
    cs::CultureInfo::SetCurrentUICulture(&en);
    // what TextManager does when it switches language
    cs::Thread::CurrentThread()->set_CurrentCulture(&de);
    cs::Thread::CurrentThread()->set_CurrentUICulture(&fr);
    assert(cs::Thread::CurrentThread()->CurrentCulture() == &de && cs::Thread::CurrentThread()->CurrentUICulture() == &fr);
    assert(rm.GetString("HELLO", nullptr) == "Bonjour");
    cs::CultureInfo::SetCurrentUICulture(&en); cs::Thread::CurrentThread()->set_CurrentCulture(&en);

    // the real 865-entry table, through the AppResources replacement TextManager will call
    cs::ResourceManager* app = AppResources::get_ResourceManager();
    int n = 0;
    for (const P& p : expected) { cs::String got = app->GetString(p.n, nullptr); assert(got == p.v); n++; }
    assert(n == 865 && app->GetString("TEXT_STRING_UPDATE_GAME", &en) == "Update Game to communicate with Xbox LIVE");
    AppResources::set_Culture(&fr);
    assert(AppResources::get_Culture() == &fr && (AppResources::get_Culture() ? AppResources::get_Culture() : cs::CultureInfo::CurrentUICulture()) == &fr);
    std::puts("resources_test OK");
}
