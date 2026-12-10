// The address table in src/game/addresses.h and docs/PATCHES.md must list the same addresses.
#include "game/addresses.h"
#include "test.h"
#include <fstream>
#include <regex>
#include <set>
#include <sstream>

static std::string ReadPatchesDoc()
{
    wchar_t b[MAX_PATH];
    GetModuleFileNameW(nullptr, b, MAX_PATH);
    std::wstring p(b);
    for (int up = 0; up < 3; up++)                    // out\build\cocfix_tests.exe -> repo root
        p = p.substr(0, p.find_last_of(L"\\"));
    std::ifstream f(p + L"\\docs\\PATCHES.md", std::ios::binary);
    std::stringstream ss; ss << f.rdbuf();
    return ss.str();
}

static std::set<std::string> DocAddresses(const std::string& doc)
{
    std::set<std::string> out;
    std::regex re("0x([0-9A-Fa-f]{6})(?![0-9A-Fa-f])");
    for (std::sregex_iterator it(doc.begin(), doc.end(), re), end; it != end; ++it) {
        std::string a = (*it)[1];
        for (auto& c : a) c = (char)toupper((unsigned char)c);
        if (a != "400000") out.insert(a);      // the image base is not an entry
    }
    return out;
}

TEST(Addresses_AreUnique)
{
    std::set<uintptr_t> seen;
    for (const auto& e : game::addr::kAll) CHECK(seen.insert(e.address).second);
}

TEST(Addresses_AreDocumented)
{
    const std::string doc = ReadPatchesDoc();
    CHECK(!doc.empty());
    const auto inDoc = DocAddresses(doc);
    std::set<std::string> inCode;
    for (const auto& e : game::addr::kAll) {
        char buf[16]; std::snprintf(buf, sizeof buf, "%06X", (unsigned)e.address);
        inCode.insert(buf);
        if (!inDoc.count(buf)) { std::printf("  in addresses.h, missing from PATCHES.md: %s 0x%s\n", e.name, buf); g_failures++; }
    }
    for (const auto& a : inDoc)
        if (!inCode.count(a)) { std::printf("  in PATCHES.md, missing from addresses.h: 0x%s\n", a.c_str()); g_failures++; }
}
