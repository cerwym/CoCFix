/**
 * @file lighting_profile.cpp
 * @brief Lighting profiles: built-ins, ini parsing, loading and saving to disk.
 */
#include "platform/common.h"
#include "features/lighting/lighting_profile.h"
#include "features/lighting/bytecode_transforms.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstring>
#include <map>
#include <shellapi.h>

namespace lighting {
#include "features/lighting/xbox_shaders.inc"

namespace {
const char* const kSourceExts[] = { ".psh", ".vsh", ".hlsl" };   ///< shader source extensions
using Section = std::vector<std::pair<std::string, std::string>>;

/** @brief Widens an ASCII name. */
std::wstring W(const std::string& s) { return std::wstring(s.begin(), s.end()); }
/** @brief Narrows a wide string; non-ASCII characters become '?'. */
std::string A(const std::wstring& s) { std::string r; for (wchar_t c : s) r += c < 128 ? (char)c : '?'; return r; }
std::string Lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
/** @brief Strips leading and trailing whitespace. */
std::string Trim(const std::string& s)
{
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
/** @brief True for .psh, .vsh and .hlsl files; gives the name without extension. */
bool IsSourceFile(const std::string& file, std::string& stem)
{
    std::string l = Lower(file);
    for (auto e : kSourceExts) {
        size_t n = strlen(e);
        if (l.size() > n && l.compare(l.size() - n, n, e) == 0) { stem = file.substr(0, file.size() - n); return true; }
    }
    return false;
}
/** @brief Reads a whole file. */
bool ReadText(const std::wstring& path, std::string& out)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD size = GetFileSize(h, nullptr), got = 0;
    out.resize(size);
    BOOL ok = size == 0 || ReadFile(h, out.data(), size, &got, nullptr);
    CloseHandle(h);
    return ok && got == size;
}
/** @brief Writes a whole file, replacing it. */
bool WriteText(const std::wstring& path, const std::string& text)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    BOOL ok = text.empty() || WriteFile(h, text.data(), (DWORD)text.size(), &put, nullptr);
    CloseHandle(h);
    return ok && put == text.size();
}
/** @brief Parses an ini file into sections; section names are lower-case, `;` and `#` start comments. */
std::map<std::string, Section> ParseIni(const std::string& text)
{
    std::map<std::string, Section> ini;
    std::string sec;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t e = text.find('\n', pos);
        if (e == std::string::npos) e = text.size();
        std::string line = Trim(text.substr(pos, e - pos));
        pos = e + 1;
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') { sec = Lower(Trim(line.substr(1, line.size() - 2))); ini[sec]; continue; }
        size_t eq = line.find('=');
        if (eq != std::string::npos) ini[sec].push_back({ Trim(line.substr(0, eq)), Trim(line.substr(eq + 1)) });
    }
    return ini;
}
const Section* GetSection(const std::map<std::string, Section>& ini, const char* name)
{
    auto it = ini.find(name);
    return it == ini.end() ? nullptr : &it->second;
}
/** @brief Locale-free float parse of the whole string. */
bool ParseFloat(const std::string& s, float& v)
{
    const char* b = s.data();
    const char* e = b + s.size();
    auto r = std::from_chars(b, e, v);
    return !s.empty() && r.ec == std::errc() && r.ptr == e;
}
/** @brief Built-in profile named by a BasedOn value ("PC" or "Xbox"). */
bool BaseFor(const std::string& basedOn, Profile& out)
{
    if (!_stricmp(basedOn.c_str(), "PC")) { out = BuiltInPc(); return true; }
    if (!_stricmp(basedOn.c_str(), "Xbox")) { out = BuiltInXbox(); return true; }
    return false;
}
bool Exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
}  // namespace

std::vector<Macro> Profile::Macros() const
{
    std::vector<Macro> m;
    for (auto& p : params) m.push_back({ p.name, p.isBool ? (p.value != 0 ? "1" : "0") : FormatFloat(p.value) });
    return m;
}
Param* Profile::FindParam(const std::string& n) { for (auto& p : params) if (p.name == n) return &p; return nullptr; }
const Param* Profile::FindParam(const std::string& n) const { for (auto& p : params) if (p.name == n) return &p; return nullptr; }
ShaderSource* Profile::FindSource(const std::string& s) { for (auto& x : sources) if (x.shader == s) return &x; return nullptr; }
const ShaderSource* Profile::FindSource(const std::string& s) const { for (auto& x : sources) if (x.shader == s) return &x; return nullptr; }
bool Profile::HasTransform(const std::string& id) const { return std::find(transforms.begin(), transforms.end(), id) != transforms.end(); }
void Profile::SetTransform(const std::string& id, bool on)
{
    auto it = std::find(transforms.begin(), transforms.end(), id);
    if (on && it == transforms.end()) transforms.push_back(id);
    else if (!on && it != transforms.end()) transforms.erase(it);
}

/** @brief Shortest round-trip float text, locale-free. */
std::string FormatFloat(float v)
{
    char b[32];
    auto r = std::to_chars(b, b + sizeof b, v);
    return std::string(b, r.ptr);
}

/** @brief See lighting_profile.h. PC uses the game's shaders unchanged, so it has no content. */
Profile BuiltInPc()
{
    Profile p;
    p.name = "PC";
    p.builtIn = true;
    return p;
}

Profile BuiltInXbox()
{
    Profile p;
    p.name = "Xbox";
    p.builtIn = true;
    p.params = {
        { "RAMP_OVERRIDE", 0.0f, 0.0f, 1.0f, true, "Override the engine's lightmap ramp" },
        { "RAMP", 0.97f, 0.0f, 1.0f, false, "Lightmap ramp (lower = brighter shadows)" },
        { "OVERBRIGHT", 1.0f, 0.0f, 2.0f, false, "Character overbright (0 = PC)" },
        { "SPECULAR", 1.0f, 0.0f, 1.0f, true, "Character specular" },
        { "SPEC_POWER", 16.0f, 1.0f, 64.0f, false, "Specular power" },
        { "SPEC_STRENGTH", 1.0f, 0.0f, 4.0f, false, "Specular strength" },
        { "SIGNED_NDL", 1.0f, 0.0f, 1.0f, true, "Xbox N.L (back faces dip below ambient)" },
    };
    p.sources = {
        { "BackgroundDiffuseLmap", "BackgroundDiffuseLmap.psh", kXboxLmapPsh },
        { "BackgroundDiffuseLmapDetail", "BackgroundDiffuseLmapDetail.psh", kXboxLmapDetailPsh },
    };
    for (const char* s : { "SkinningBump_0", "SkinningBump_0_Damage", "SkinningBumpSpec_16", "SkinningBumpSpec_16_Damage" })
        p.sources.push_back({ s, std::string(s) + ".hlsl", kXboxSkinningHlsl });
    p.transforms = { "vlight_normalize" };
    return p;
}

Profile CloneProfile(const Profile& from, const std::string& newName)
{
    Profile p = from;
    p.name = newName;
    p.basedOn = from.builtIn ? from.name : from.basedOn;
    p.builtIn = false;
    return p;
}

bool ValidProfileName(const std::string& n)
{
    if (n.empty() || n.size() > 32 || n.front() == ' ' || n.back() == ' ') return false;
    for (char c : n)
        if (!(((unsigned char)c < 128 && isalnum((unsigned char)c)) || c == ' ' || c == '_' || c == '-')) return false;
    return _stricmp(n.c_str(), "PC") != 0 && _stricmp(n.c_str(), "Xbox") != 0;
}

bool ValidMacroName(const std::string& n)
{
    if (n.empty() || n.size() > 32 || isdigit((unsigned char)n[0])) return false;
    for (char c : n) if (!(((unsigned char)c < 128 && isalnum((unsigned char)c)) || c == '_')) return false;
    return true;
}

/** @brief Loads `Engine\cocfix_lighting\<name>\profile.ini` and its source files over the BasedOn built-in. */
bool LoadProfile(const std::wstring& root, const std::string& name, Profile& out, std::string& err)
{
    if (!ValidProfileName(name)) { err = "invalid profile name '" + name + "'"; return false; }
    std::wstring dir = root + W(name) + L"\\";
    std::string text;
    if (!ReadText(dir + L"profile.ini", text)) { err = "cannot read " + name + "\\profile.ini"; return false; }
    auto ini = ParseIni(text);
    std::string basedOn = "Xbox";
    if (auto s = GetSection(ini, "profile"))
        for (auto& kv : *s) if (!_stricmp(kv.first.c_str(), "BasedOn")) basedOn = kv.second;
    Profile p;
    if (!BaseFor(basedOn, p)) { err = "BasedOn must be PC or Xbox, not '" + basedOn + "'"; return false; }
    p.basedOn = p.name;
    p.name = name;
    p.builtIn = false;
    if (auto s = GetSection(ini, "params")) {
        for (auto& kv : *s) {
            Param* q = p.FindParam(kv.first);
            float v;
            if (!q) { Log("lighting: profile %s: unknown parameter %s ignored", name.c_str(), kv.first.c_str()); continue; }
            if (!ParseFloat(kv.second, v)) { err = "parameter " + kv.first + ": not a number: " + kv.second; return false; }
            q->value = std::clamp(v, q->min, q->max);
        }
    }
    if (auto s = GetSection(ini, "userparams")) {
        for (auto& kv : *s) {
            float v[3] = {};
            std::string rest = kv.second;
            bool ok = ValidMacroName(kv.first) && !p.FindParam(kv.first);
            for (int i = 0; i < 3 && ok; i++) {
                size_t c = rest.find(',');
                if (i < 2 && c == std::string::npos) { ok = false; break; }
                ok = ParseFloat(Trim(i < 2 ? rest.substr(0, c) : rest), v[i]);
                if (i < 2) rest = rest.substr(c + 1);
            }
            if (!ok || v[1] > v[2]) { err = "user parameter " + kv.first + ": expected a new NAME=value,min,max"; return false; }
            p.params.push_back({ kv.first, std::clamp(v[0], v[1], v[2]), v[1], v[2], false, kv.first, true });
        }
    }
    if (auto s = GetSection(ini, "transforms")) {
        for (auto& kv : *s) {
            if (!FindTransform(kv.first)) { Log("lighting: profile %s: unknown transform %s ignored", name.c_str(), kv.first.c_str()); continue; }
            p.SetTransform(kv.first, kv.second != "0");
        }
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"*").c_str(), &fd);
    std::vector<std::string> seen;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::string file = A(fd.cFileName), stem;
            if (!IsSourceFile(file, stem)) continue;
            if (std::find(seen.begin(), seen.end(), Lower(stem)) != seen.end()) { FindClose(h); err = "two source files for " + stem; return false; }
            seen.push_back(Lower(stem));
            std::string src;
            if (!ReadText(dir + fd.cFileName, src)) { FindClose(h); err = "cannot read " + file; return false; }
            if (ShaderSource* s = p.FindSource(stem)) { s->file = file; s->text = src; }
            else p.sources.push_back({ stem, file, src });
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    out = std::move(p);
    return true;
}

/** @brief Writes profile.ini and any source that differs from the base; removes stale source files. */
bool SaveProfile(const std::wstring& root, const Profile& p, std::string& err)
{
    if (p.builtIn) { err = "built-in profiles are read-only"; return false; }
    if (!ValidProfileName(p.name)) { err = "invalid profile name '" + p.name + "'"; return false; }
    Profile base;
    if (!BaseFor(p.basedOn, base)) { err = "BasedOn must be PC or Xbox"; return false; }
    std::wstring dir = root + W(p.name) + L"\\";
    CreateDirectoryW(root.c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    std::string ini =
        "; CoCFix lighting profile. A source file named after a game shader (.psh/.vsh = assembly,\n"
        "; .hlsl = HLSL with '// entry: main  profile: ps_2_0' on line 1) replaces that shader.\n"
        "; Files equal to the base profile's are not stored.\n"
        "[Profile]\nName=" + p.name + "\nBasedOn=" + base.name + "\n\n[Params]\n";
    for (auto& q : p.params) if (!q.user) ini += q.name + "=" + FormatFloat(q.value) + "\n";
    ini += "\n[UserParams]\n; NAME=value,min,max -> a slider and a #define for the sources\n";
    for (auto& q : p.params)
        if (q.user) ini += q.name + "=" + FormatFloat(q.value) + "," + FormatFloat(q.min) + "," + FormatFloat(q.max) + "\n";
    ini += "\n[Transforms]\n";
    for (auto& t : AllTransforms()) ini += std::string(t.id) + "=" + (p.HasTransform(t.id) ? "1" : "0") + "\n";
    if (!WriteText(dir + L"profile.ini", ini)) { err = "cannot write " + p.name + "\\profile.ini"; return false; }
    std::vector<std::string> keep;
    for (auto& s : p.sources) {
        const ShaderSource* b = base.FindSource(s.shader);
        if (b && b->file == s.file && b->text == s.text) continue;
        if (!WriteText(dir + W(s.file), s.text)) { err = "cannot write " + s.file; return false; }
        keep.push_back(Lower(s.file));
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::string f = A(fd.cFileName), stem;
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && IsSourceFile(f, stem) &&
                std::find(keep.begin(), keep.end(), Lower(f)) == keep.end())
                DeleteFileW((dir + fd.cFileName).c_str());
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return true;
}

/** @brief Renames the profile directory and rewrites its ini. */
bool RenameProfile(const std::wstring& root, const std::string& from, const std::string& to, std::string& err)
{
    if (!ValidProfileName(to)) { err = "invalid profile name '" + to + "'"; return false; }
    if (Exists(root + W(to))) { err = "a profile named " + to + " already exists"; return false; }
    Profile p;
    if (!LoadProfile(root, from, p, err)) return false;
    if (!MoveFileW((root + W(from)).c_str(), (root + W(to)).c_str())) {
        err = "cannot rename " + from + " (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    p.name = to;
    return SaveProfile(root, p, err);
}

/** @brief Deletes the profile directory, to the recycle bin by default. */
bool DeleteProfile(const std::wstring& root, const std::string& name, std::string& err, bool toRecycleBin)
{
    if (!ValidProfileName(name)) { err = "invalid profile name '" + name + "'"; return false; }
    std::wstring dir = root + W(name);
    if (!Exists(dir)) { err = "no profile named " + name; return false; }
    std::wstring from = dir;
    from.push_back(L'\0');                                // double-NUL terminated list
    SHFILEOPSTRUCTW op = {};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI | (toRecycleBin ? FOF_ALLOWUNDO : 0);
    int r = SHFileOperationW(&op);
    if (r != 0 || op.fAnyOperationsAborted) { err = "cannot delete " + name + " (" + std::to_string(r) + ")"; return false; }
    return true;
}

/** @brief Sorted names of valid profile directories containing a profile.ini. */
std::vector<std::string> ListUserProfiles(const std::wstring& root)
{
    std::vector<std::string> out;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((root + L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        std::wstring wn = fd.cFileName;
        std::string n = A(wn);
        if (W(n) != wn || !ValidProfileName(n)) continue;   // non-ASCII, reserved or invalid
        if (!Exists(root + wn + L"\\profile.ini")) continue;
        out.push_back(n);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace lighting
