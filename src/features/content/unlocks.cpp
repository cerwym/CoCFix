/**
 * @file unlocks.cpp
 * @brief Enables the DCoTEPatch 1.7 retail-only features in memory: XML settings and code patches.
 *
 * Most features are values in the DCoTESettings XML, embedded as plain text in the exe's .rdata
 * (SettingsXml, about 19 KB). The text is edited in place from DllMain, before the game parses it;
 * a value must fit the original text length.
 *
 * Three are code patches (details in docs/PATCHES.md):
 *  - UnlockAllContent (UnlockAllContentPush): push "AllContentUnlocked" becomes push
 *    "StartWithBlackScreen", a tag that exists and is 1. DCoTEPatch used AllowDebugMenu, which
 *    required the debug menu.
 *  - InfiniteAmmo (InfiniteAmmoStore): `mov [edx],esi` (store of the decremented ammo count)
 *    becomes two nops.
 *  - NoFilmEffects (FilmEffectBranch): jump into two int3 code caves that zero film-effect type 1.
 *
 * The code is encrypted by SteamStub while DllMain runs, so the patches are applied on the game's
 * first GetCommandLineA or GetVersionExA call (its CRT start-up), before it reads its settings. Direct3DCreate9 is a fallback trigger.
 */
#include "platform/common.h"
#include "game/addresses.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <intrin.h>

static char* s_xml = nullptr;     ///< start of the embedded DCoTESettings XML
static size_t s_xmlLen = 0;       ///< its length in bytes

/** @brief Locates the XML in the exe's .rdata section. */
static bool FindXml()
{
    if (s_xml) return true;
    auto base = (uint8_t*)GetModuleHandleW(nullptr);
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    static const char open[] = "<DCoTESettings>", close[] = "</DCoTESettings>";
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
        if (memcmp(sec->Name, ".rdata", 6) != 0) continue;
        char* p = (char*)base + sec->VirtualAddress;
        size_t n = sec->Misc.VirtualSize;
        for (size_t k = 0; k + sizeof open < n; k++) {
            if (p[k] != '<' || memcmp(p + k, open, sizeof open - 1) != 0) continue;
            for (size_t e = k; e + sizeof close < n; e++)
                if (p[e] == '<' && memcmp(p + e, close, sizeof close - 1) == 0) {
                    s_xml = p + k;
                    s_xmlLen = e + sizeof close - 1 - k;
                    Log("unlocks: DCoTESettings XML at %p, %zu bytes", (void*)s_xml, s_xmlLen);
                    return true;
                }
        }
    }
    Log("unlocks: DCoTESettings XML not found - XML options disabled");
    return false;
}

/** @brief Finds the n-th `<tag>value</tag>` leaf; returns the value pointer and sets its length, or null. */
static char* FindValue(const std::string& tag, int nth, size_t* len)
{
    std::string o = "<" + tag + ">", c = "</" + tag + ">";
    char* end = s_xml + s_xmlLen;
    int seen = 0;
    for (char* p = s_xml; p + o.size() < end; p++) {
        if (*p != '<' || memcmp(p, o.c_str(), o.size()) != 0) continue;
        if (++seen != nth) continue;
        char* v = p + o.size();
        for (char* q = v; q + c.size() <= end; q++) {
            if (*q == '<') {
                if (memcmp(q, c.c_str(), c.size()) != 0) return nullptr;   // not a leaf
                *len = (size_t)(q - v);
                return v;
            }
        }
        return nullptr;
    }
    return nullptr;
}

/** @brief Writes text into the (read-only) image. */
static bool WriteText(char* at, const char* text, size_t n)
{
    return WriteBytes((uintptr_t)at, text, n);
}

/** @brief True if the whole string parses as a number (trailing spaces allowed). */
static bool IsNumber(const char* s)
{
    char* e = nullptr;
    strtod(s, &e);
    return e && e != s && (*e == 0 || *e == ' ');
}

/** @brief Rewrites a leaf value in place. Numbers are reformatted to fit; the rest is space padded. */
static bool XmlSet(const std::string& tag, int nth, const std::string& value, const char* why)
{
    size_t len = 0;
    char* v = FindValue(tag, nth, &len);
    if (!v) { Log("unlocks: <%s>#%d not found (%s)", tag.c_str(), nth, why); return false; }
    std::string old(v, len);
    std::string nv = value;
    if (nv.size() > len && IsNumber(nv.c_str())) {
        double d = atof(nv.c_str());
        char b[64];
        for (int dec = 6; dec >= 0; dec--) {
            snprintf(b, sizeof b, "%.*f", dec, d);
            if (strlen(b) <= len) break;
        }
        nv = b;
    }
    if (nv.size() > len) {
        Log("unlocks: <%s> value '%s' does not fit in %zu chars (was '%s') - skipped", tag.c_str(),
            value.c_str(), len, old.c_str());
        return false;
    }
    if (IsNumber(nv.c_str()) || nv.empty()) nv.insert(0, len - nv.size(), ' ');   // " 420"
    else nv.append(len - nv.size(), ' ');
    WriteText(v, nv.c_str(), len);
    Log("unlocks: <%s>%s%s '%s' -> '%s'  (%s)", tag.c_str(), nth > 1 ? "#" : "", nth > 1 ? std::to_string(nth).c_str() : "",
        old.c_str(), nv.c_str(), why);
    return true;
}

/** @brief Replaces text with a shorter or equal string, space padded. */
static bool XmlReplace(const char* from, const char* to, const char* why)
{
    size_t fl = strlen(from), tl = strlen(to);
    if (tl > fl) return false;
    for (char* p = s_xml; p + fl <= s_xml + s_xmlLen; p++) {
        if (memcmp(p, from, fl) != 0) continue;
        std::string t(to);
        t.append(fl - tl, ' ');
        WriteText(p, t.c_str(), fl);
        Log("unlocks: '%s' -> '%s'  (%s)", from, to, why);
        return true;
    }
    Log("unlocks: text '%s' not found (%s)", from, why);
    return false;
}

/** @brief Applies the XML-based options and the [GameSettings] overrides. */
void Unlocks_ApplyXml()
{
    if (!FindXml()) return;
    const Config& c = g_cfg;
    if (c.debugMenu)       XmlSet("AllowDebugMenu", 1, "1", "DebugMenu");
    if (c.devConsole)      XmlSet("ReleaseMode", 1, "0", "DevConsole");
    if (c.godMode)         XmlSet("GodMode", 1, "1", "GodMode");
    if (c.startInFlyMode)  XmlSet("StartInFlyMode", 1, "1", "StartInFlyMode");
    if (c.reachArm)        XmlSet("UseReachArm", 1, "1", "ReachArm");
    if (c.skipIntroVideos) XmlSet("SkipVideos", 1, "1", "SkipIntroVideos");
    if (c.pickStartMap)    XmlSet("GameStartLevel", 1, "", "PickStartMap");
    if (c.allowLegalSkip)  XmlReplace("<VideoNoSkip>legal.xmv</VideoNoSkip>", "<Video>legal.xmv</Video>", "AllowLegalSkip");
    for (auto& kv : c.gameSettings) {
        std::string tag = kv.first;
        int nth = 1;
        size_t h = tag.find('#');
        if (h != std::string::npos) { nth = atoi(tag.c_str() + h + 1); tag.resize(h); if (nth < 1) nth = 1; }
        XmlSet(tag, nth, kv.second, "[GameSettings]");
    }
}

/** @brief Lists every leaf tag in the XML with its value and occurrence number. */
int Unlocks_ListXml(std::vector<XmlSetting>& out)
{
    out.clear();
    if (!FindXml()) return 0;
    std::vector<std::pair<std::string, int>> counts;
    const char* end = s_xml + s_xmlLen;
    for (const char* p = s_xml; p < end; p++) {
        if (*p != '<' || p[1] == '/' || p[1] == '!') continue;
        const char* ne = p + 1;
        while (ne < end && *ne != '>' && *ne != ' ' && *ne != '<') ne++;
        if (ne >= end || *ne != '>') continue;
        const char* v = ne + 1;
        const char* q = v;
        while (q < end && *q != '<') q++;
        std::string tag(p + 1, ne);
        if (q + 2 + tag.size() >= end || q[1] != '/' || memcmp(q + 2, tag.c_str(), tag.size()) != 0) continue;
        int n = 1;
        bool found = false;
        for (auto& cnt : counts) if (cnt.first == tag) { n = ++cnt.second; found = true; break; }
        if (!found) counts.push_back({ tag, 1 });
        std::string val(v, q);
        while (!val.empty() && val.front() == ' ') val.erase(0, 1);
        while (!val.empty() && val.back() == ' ') val.pop_back();
        out.push_back({ tag, val, n });
        p = q;
    }
    return (int)out.size();
}

/** @brief One code patch: applied when its option is set and the original bytes match. */
struct CodePatch {
    const char* name;      ///< log name
    bool Config::* opt;    ///< enabling option
    uintptr_t va;          ///< address
    uint8_t orig[16];      ///< expected original bytes
    uint8_t now[16];       ///< replacement bytes
    int n;                 ///< length of both
};

/** @brief The patch list. NoFilmEffects has three parts (DCoTEPatch 1.7 bytes). */
static const CodePatch kCode[] = {
    { "UnlockAllContent", &Config::unlockAllContent, game::addr::UnlockAllContentPush,
      { 0x68, 0x78, 0x14, 0x64, 0x00 }, { 0x68, 0xC0, 0x13, 0x64, 0x00 }, 5 },
    { "InfiniteAmmo", &Config::infiniteAmmo, game::addr::InfiniteAmmoStore,
      { 0x89, 0x32, 0x75, 0x28 }, { 0x90, 0x90, 0x75, 0x28 }, 4 },
    { "NoFilmEffects", &Config::noFilmEffects, game::addr::FilmEffectCave2,
      { 0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC },
      { 0x83,0xFA,0x01, 0x75,0x02, 0x31,0xD2, 0xC3 }, 8 },          // cmp edx,1; jne +2; xor edx,edx; ret
    { "NoFilmEffects", &Config::noFilmEffects, game::addr::FilmEffectCave1,
      { 0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC,0xCC },
      { 0x9C, 0xE8,0xFC,0x00,0x00,0x00, 0x89,0x54,0x24,0x18, 0x9D, 0xEB,0x85 }, 13 },  // pushfd; call; mov [esp+18],edx; popfd; jmp back
    { "NoFilmEffects", &Config::noFilmEffects, game::addr::FilmEffectBranch,
      { 0x89,0x54,0x24,0x14, 0x74,0x0F }, { 0xEB,0x6E, 0x74,0x11, 0x90,0x90 }, 6 },
};

static bool s_codeDone = false;                  ///< code patches have been attempted
static const char kStringCheck[] = "StartWithBlackScreen";

/** @brief Applies the enabled code patches once the code is decrypted. */
void Unlocks_ApplyCode()
{
    if (s_codeDone || Game_DcotePatched()) return;
    // Wait until the code is decrypted (identity check on the present wrapper).
    static const uint8_t present[] = { 0x53, 0x56, 0x57, 0x8B, 0xF1, 0x8B, 0x1E };
    if (!CheckBytes(game::addr::PresentWrapper, present, sizeof present)) return;
    s_codeDone = true;

    for (size_t i = 0; i < sizeof kCode / sizeof kCode[0]; i++) {
        const CodePatch& p = kCode[i];
        if (!(g_cfg.*p.opt)) continue;
        if (p.va == game::addr::UnlockAllContentPush && !CheckBytes(game::addr::StartWithBlackScreenStr, (const uint8_t*)kStringCheck, sizeof kStringCheck)) {
            Log("unlocks: %s skipped, tag string not where expected", p.name);
            continue;
        }
        if (CheckBytes(p.va, p.now, p.n)) { Log("unlocks: %s at 0x%06X already applied", p.name, (unsigned)p.va); continue; }
        if (!CheckBytes(p.va, p.orig, p.n)) { Log("unlocks: %s at 0x%06X - bytes differ, skipped", p.name, (unsigned)p.va); continue; }
        bool ok = WriteBytes(p.va, p.now, p.n);
        Log("unlocks: %s patched at 0x%06X %s", p.name, (unsigned)p.va, ok ? "ok" : "FAILED");
    }
}

// Early hooks on the game's CRT start-up calls.
typedef LPSTR(WINAPI* GetCmdLine_t)();
typedef BOOL(WINAPI* GetVerEx_t)(LPOSVERSIONINFOA);
static GetCmdLine_t o_GetCmdLine;
static GetVerEx_t   o_GetVerEx;

/** @brief Applies the code patches from the first call made by the game's own code. */
static void Early(uintptr_t ret)
{
    if (s_codeDone) return;
    if (ret < game::addr::CodeSectionBegin || ret > game::addr::CodeSectionEnd) return;   // game code only
    Unlocks_ApplyCode();                    // no-op until .text is decrypted
    if (s_codeDone) Game_InstallCodeHooks();
}

static LPSTR WINAPI hk_GetCmdLine()      { Early((uintptr_t)_ReturnAddress()); return o_GetCmdLine(); }
static BOOL WINAPI hk_GetVerEx(LPOSVERSIONINFOA v) { Early((uintptr_t)_ReturnAddress()); return o_GetVerEx(v); }

/** @brief Hooks GetCommandLineA and GetVersionExA in the exe import table. */
void Unlocks_InstallEarlyHook()
{
    HMODULE exe = GetModuleHandleW(nullptr);
    bool a = IATHook(exe, "kernel32.dll", "GetCommandLineA", (void*)&hk_GetCmdLine, (void**)&o_GetCmdLine);
    bool b = IATHook(exe, "kernel32.dll", "GetVersionExA", (void*)&hk_GetVerEx, (void**)&o_GetVerEx);
    Log("unlocks: early hooks GetCommandLineA %s, GetVersionExA %s", a ? "ok" : "missing", b ? "ok" : "missing");
}
