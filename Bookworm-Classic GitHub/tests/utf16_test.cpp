// StreamReader must detect UTF-8 / UTF-8 BOM / UTF-16 LE / UTF-16 BE from the byte-order mark (the game's text/text_EN.txt is UTF-16 LE with CRLF).
#include "cs_runtime.h"
#include "cs_io.h"
#include <cstdio>
#include <cstdlib>
#include <string>
using namespace cs;
static int fails = 0;
static void check(const std::string& name, const std::vector<uint8_t>& bytes) {
    Array<uint8_t>* arr = new Array<uint8_t>((int)bytes.size());
    for (size_t i = 0; i < bytes.size(); i++) (*arr)[(int)i] = bytes[i];
    StreamReader r(new MemoryStream(arr));
    const char* want[] = { "A\xC3\xA9", "\xE2\x82\xAC\xF0\x9F\x98\x80 x", "", "last" };
    int n = 0;
    for (String s = r.ReadLine(); !s.IsNull(); s = r.ReadLine(), n++) {
        if (n >= 4 || std::string(s.c_str()) != want[n]) { printf("FAIL %s line %d: [%s]\n", name.c_str(), n, s.c_str()); fails++; }
    }
    if (n != 4) { printf("FAIL %s: %d lines\n", name.c_str(), n); fails++; }
}
static std::vector<uint8_t> u16(bool le, bool bom) {
    std::vector<uint8_t> v;
    auto put = [&](unsigned u) { if (le) { v.push_back(u & 255); v.push_back(u >> 8); } else { v.push_back(u >> 8); v.push_back(u & 255); } };
    if (bom) put(0xFEFF);
    unsigned units[] = { 'A', 0xE9, '\r', '\n', 0x20AC, 0xD83D, 0xDE00, ' ', 'x', '\r', '\n', '\r', '\n', 'l', 'a', 's', 't' };
    for (unsigned u : units) put(u);
    return v;
}
int main() {
    std::string t = "A\xC3\xA9\r\n\xE2\x82\xAC\xF0\x9F\x98\x80 x\r\n\r\nlast";
    check("utf8", std::vector<uint8_t>(t.begin(), t.end()));
    std::vector<uint8_t> b = { 0xEF, 0xBB, 0xBF }; b.insert(b.end(), t.begin(), t.end());
    check("utf8-bom", b);
    check("utf16le", u16(true, true));
    check("utf16be", u16(false, true));
    if (!fails) puts("utf16_test OK");
    return fails ? 1 : 0;
}
