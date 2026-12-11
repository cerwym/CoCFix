/**
 * @file game.cpp
 * @brief Knowledge specific to CoCMainWin32.exe: exe identification, registry display settings,
 *        the Camera::SetProjection hook and the rain vertex fix.
 *
 * Addresses come from game/addresses.h. Each site is compared against the expected bytes before
 * it is used; a mismatch disables the feature that needs it.
 */
#include "platform/common.h"
#include "game/addresses.h"
#include "features/lighting/lighting_menu.h"
#include "features/audio/audio.h"
#include "game/dcotepatch.h"
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <intrin.h>

/** @brief The 4:3-ish aspect ratio the game's camera code pushes (bit pattern 0x3FA9ACA5). */
const float kGameAspect = 1.32558119f;
static const uint32_t kGameAspectBits = 0x3FA9ACA5;

ProjStats g_proj;

/** @brief Expected bytes at a virtual address. */
struct Sig { const char* name; uintptr_t va; uint8_t bytes[18]; size_t n; };

/** @brief Camera::SetProjection(float fovDegrees, float aspect), __thiscall, ret 8. */
static const Sig kSetProjection = { "Camera::SetProjection", game::addr::CameraSetProjection,
    { 0xF3,0x0F,0x10,0x44,0x24,0x04, 0xF3,0x0F,0x10,0x4C,0x24,0x08, 0x83,0xEC,0x0C,0x56,0x8B,0xF1 }, 18 };

/** @brief Sites that are only checked, never patched, to recognise the exe. */
static const Sig kIdentity[] = {
    { "aspect push #1",      game::addr::AspectPush1, { 0x68,0xA5,0xAC,0xA9,0x3F }, 5 },
    { "aspect push #2",      game::addr::AspectPush2, { 0x68,0xA5,0xAC,0xA9,0x3F }, 5 },
    { "aspect push #3",      game::addr::AspectPush3, { 0x68,0xA5,0xAC,0xA9,0x3F }, 5 },
    { "Present wrapper",     game::addr::PresentWrapper, { 0x53,0x56,0x57,0x8B,0xF1,0x8B,0x1E }, 7 },
};

/// Present-interval initialiser, the one site where the Steam and GOG exes differ.
/// Steam stores the immediate 0x80000000; GOG stores a register.
static const Sig kIntervalSteam = { "PresentInterval init (Steam)", game::addr::PresentIntervalInit, { 0xC7,0x05,0xE0,0x7F,0x6C,0x00,0x00,0x00,0x00,0x80 }, 10 };
static const Sig kIntervalGog   = { "PresentInterval init (GOG)",   game::addr::PresentIntervalInit, { 0x89,0x3D,0xE0,0x7F,0x6C,0x00,0x90,0x90,0x90,0x90 }, 10 };

/** @brief Formats an address as 0xNNNNNN. */
static std::string Hex(uintptr_t a)
{
    char b[16];
    snprintf(b, sizeof b, "0x%06X", (unsigned)a);
    return b;
}

/// Patch results shown in the panel.
/// Patch results shown in the panel.
static PatchStatus s_status[10];
static int  s_statusCount = 0;
static bool s_recognised = false;
static const char* s_buildName = "unrecognised";
static bool s_codeHooksDone = false;

/** @brief Records and logs the result of one patch. */
/** @brief Records and logs the result of one patch. */
static void AddStatus(const char* name, bool ok, const std::string& note)
{
    if (s_statusCount < (int)(sizeof s_status / sizeof s_status[0]))
        s_status[s_statusCount++] = { name, ok, note };
    Log("patch: %-22s %s %s", name, ok ? "OK  " : "FAIL", note.c_str());
}

/** @brief Returns the patch status table and its length. */
/** @brief Returns the patch status table and its length. */
int  Game_GetPatchStatus(const PatchStatus** out) { *out = s_status; return s_statusCount; }
/** @brief True when the exe matched a known build. */
/** @brief True when the exe matched a known build. */
const char* Game_BuildName() { return s_buildName; }
bool Game_ExeRecognised() { return s_recognised; }

static bool s_dcotePatched = false;
bool Game_DcotePatched() { return s_dcotePatched; }

/** @brief True if the file exists. */
/** @brief True if the file exists. */
static bool FileExists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

/** @brief Looks for DCoTEPatch backup files and disables code patches if any exist. */
void Game_DetectDcotePatch()
{
    // g_dir is <game>\Engine\; the backups are named relative to <game>\.
    std::wstring root = g_dir;
    if (root.size() > 1) { root.pop_back(); root = root.substr(0, root.find_last_of(L"\\/") + 1); }
    const auto found = DcotePatchMarkers(root, FileExists);
    if (found.empty()) return;
    s_dcotePatched = true;
    for (const auto& f : found) Log("dcotepatch: backup found: %ls", f.c_str());
    Log("dcotepatch: this game was patched by DCoTEPatch, which CoCFix replaces and does not support; code patches are off");
}

/// Registry key holding the game's display settings.
static const char* kRegKey = "Software\\Bethesda Softworks\\Call Of Cthulhu DCoTE\\Settings";

/** @brief Reads a DWORD value, returning @p def if it is missing or of another type. */
/** @brief Reads a DWORD value, returning @p def if it is missing or of another type. */
static DWORD RegGet(HKEY k, const char* name, DWORD def)
{
    DWORD v = def, sz = sizeof v, type = 0;
    if (RegQueryValueExA(k, name, nullptr, &type, (BYTE*)&v, &sz) != ERROR_SUCCESS || type != REG_DWORD)
        return def;
    return v;
}
/** @brief Writes a DWORD value. */
/** @brief Writes a DWORD value. */
static void RegSet(HKEY k, const char* name, DWORD v)
{
    RegSetValueExA(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v);
}

/** @brief Writes the Resolution / RefreshRate config choices into the game's registry settings. */
/** @brief Writes the Resolution / RefreshRate config choices into the game's registry settings. */
void Game_ApplyRegistryDisplay()
{
    HKEY k;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, kRegKey, 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr,
                        &k, nullptr) != ERROR_SUCCESS) {
        Log("display: cannot open game registry key");
        return;
    }
    DWORD w = RegGet(k, "ScreenWidth", 0), h = RegGet(k, "ScreenHeight", 0);
    DWORD hz = RegGet(k, "RefreshRate", 0), set = RegGet(k, "VideoModeSet", 0);
    Log("display: game settings were %lux%lu @ %lu Hz (VideoModeSet=%lu)", w, h, hz, set);

    DEVMODEW dm = {};
    dm.dmSize = sizeof dm;
    EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm);
    Log("display: desktop is %lux%lu @ %lu Hz", dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency);

    DWORD nw = w, nh = h, nhz = hz;
    const std::string& r = g_cfg.resolution;
    if (_stricmp(r.c_str(), "desktop") == 0) { nw = dm.dmPelsWidth; nh = dm.dmPelsHeight; }
    else if (_stricmp(r.c_str(), "game") != 0) {
        unsigned a = 0, b = 0;
        if (sscanf(r.c_str(), "%ux%u", &a, &b) == 2 && a >= 640 && b >= 480) { nw = a; nh = b; }
        else Log("display: bad Resolution '%s', ignored", r.c_str());
    }
    const std::string& f = g_cfg.refresh;
    if (_stricmp(f.c_str(), "desktop") == 0 || _stricmp(f.c_str(), "max") == 0) nhz = dm.dmDisplayFrequency;
    else if (_stricmp(f.c_str(), "game") != 0) { int v = atoi(f.c_str()); if (v >= 24) nhz = v; }

    if (nw && nh && (nw != w || nh != h || nhz != hz || !set)) {
        RegSet(k, "ScreenWidth", nw);
        RegSet(k, "ScreenHeight", nh);
        RegSet(k, "RefreshRate", nhz);
        RegSet(k, "VideoModeSet", 1);   // skip the old launcher dialog
        Log("display: game settings set to %lux%lu @ %lu Hz", nw, nh, nhz);
    }
    RegCloseKey(k);
}

/**
 * @brief Lowers the stored MultisampleMode to one the adapter supports.
 *
 * The launcher can store a mode the game's own video search rejects, and the game then exits
 * ("Failed to find a suitable video settting"). Call right after Direct3DCreate9, before the
 * game reads the value.
 */
void Game_ValidateMultisample(IDirect3D9* d3d)
{
    HKEY k;
    if (!d3d || RegOpenKeyExA(HKEY_CURRENT_USER, kRegKey, 0, KEY_READ | KEY_WRITE, &k) != ERROR_SUCCESS) return;
    DWORD m = RegGet(k, "MultisampleMode", 0), adapter = RegGet(k, "Adapter", 0);
    if (adapter >= d3d->GetAdapterCount()) adapter = D3DADAPTER_DEFAULT;
    auto ok = [&](DWORD t) {
        if (t == 0) return true;
        if (t > 16) return false;
        DWORD q = 0;
        return SUCCEEDED(d3d->CheckDeviceMultiSampleType(adapter, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, FALSE,
                                                         (D3DMULTISAMPLE_TYPE)t, &q)) &&
               SUCCEEDED(d3d->CheckDeviceMultiSampleType(adapter, D3DDEVTYPE_HAL, D3DFMT_D24S8, FALSE,
                                                         (D3DMULTISAMPLE_TYPE)t, nullptr));
    };
    char sup[64] = "", *p = sup;
    for (DWORD t = 2; t <= 16; t++) if (ok(t)) p += sprintf(p, " %lux", t);
    Log("display: MultisampleMode %lu, adapter supports:%s", m, sup[0] ? sup : " none");
    // The game's enumeration only offers 2x and 4x; 8x and above make it quit.
    DWORD want = m;
    if (want > 4) want = 4;
    while (want > 0 && !ok(want)) want--;
    if (want == 1) want = 0;
    if (want != m) {
        RegSet(k, "MultisampleMode", want);
        Log("display: MultisampleMode %lu -> %lu (the game cannot start with %lu)", m, want, m);
    }
    RegCloseKey(k);
}

/// Original Camera::SetProjection (trampoline).
typedef void(__thiscall* SetProj_t)(void* self, float fov, float aspect);
static SetProj_t o_SetProj = nullptr;

/**
 * @brief Camera::SetProjection hook: applies the aspect and FOV config.
 *
 * Declared __fastcall (ecx = this, edx unused, stack = fov, aspect), which matches __thiscall
 * with ret 8.
 */
static void __fastcall hk_SetProj(void* self, void* /*edx*/, float fov, float aspect)
{
    g_proj.lastFovIn = fov;
    g_proj.lastAspIn = aspect;

    uint32_t bits;
    memcpy(&bits, &aspect, 4);
    // Only the game's own 4:3 constant is changed. Values the camera re-applies from its stored
    // state are already adjusted and pass through, so nothing is applied twice.
    if (bits == kGameAspectBits) {
        if (g_cfg.aspectFix && g_bbW && g_bbH) aspect = (float)g_bbW / (float)g_bbH;
        else aspect = std::nextafter(kGameAspect, 2.0f);  // marks the value as handled; visually identical
        fov *= g_cfg.fovScale;
    }
    g_proj.lastFovOut = fov;
    g_proj.lastAspOut = aspect;
    // Far clip (this+0x164) is recorded for the panel only; the game already uses 50000 units.
    g_proj.lastFar = *(float*)((char*)self + 0x164);
    o_SetProj(self, fov, aspect);
}

/** @brief Identifies the exe and installs the code hooks and patches. Runs once, after .text is decrypted. */
/** @brief Identifies the exe and installs the code hooks and patches. Runs once, after .text is decrypted. */
void Game_InstallCodeHooks()
{
    if (s_codeHooksDone) return;
    s_codeHooksDone = true;

    if (s_dcotePatched) {
        AddStatus("Exe identity", false, "DCoTEPatch detected - unsupported (restore the original files)");
        if (!g_cfg.devCommands)
            MessageBoxW(nullptr,
                L"This game has been modified by DCoTEPatch.\n\n"
                L"CoCFix replaces DCoTEPatch and does not change any game files, so the two cannot be combined. "
                L"The CoCFix code patches (widescreen, UI, controller, unlocks) are switched off for this run.\n\n"
                L"To fix it: start DCoTEPatch and press \"Restore original files\" (or copy Engine\\CoCMainWin32.original.exe "
                L"over Engine\\CoCMainWin32.exe), then start the game again.",
                L"CoCFix - DCoTEPatch is not supported", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
        return;
    }
    int idOk = 0;
    for (auto& s : kIdentity) {
        bool ok = CheckBytes(s.va, s.bytes, s.n);
        idOk += ok;
        if (!ok) Log("identity: %s at 0x%06X does not match", s.name, (unsigned)s.va);
    }
    const bool steam = CheckBytes(kIntervalSteam.va, kIntervalSteam.bytes, kIntervalSteam.n);
    const bool gog = !steam && CheckBytes(kIntervalGog.va, kIntervalGog.bytes, kIntervalGog.n);
    if (!steam && !gog) Log("identity: PresentInterval init at 0x%06X matches neither the Steam nor the GOG exe", (unsigned)kIntervalSteam.va);
    s_recognised = idOk == (int)(sizeof kIdentity / sizeof kIdentity[0]) && (steam || gog);
    if (s_recognised) s_buildName = gog ? "GOG" : "Steam";
    AddStatus("Exe identity", s_recognised,
              s_recognised ? (gog ? "retail 2006 build (GOG)" : "retail 2006 build (Steam)") : "unknown build - code patches disabled");
    if (!s_recognised) return;

    if (CheckBytes(kSetProjection.va, kSetProjection.bytes, kSetProjection.n)) {
        o_SetProj = (SetProj_t)Detour(kSetProjection.va, 6, (void*)&hk_SetProj);
        AddStatus("Widescreen/FOV hook", o_SetProj != nullptr, "Camera::SetProjection " + Hex(kSetProjection.va));
    } else {
        AddStatus("Widescreen/FOV hook", false, "bytes at " + Hex(kSetProjection.va) + " differ");
    }
    if (g_cfg.rainVertexFix) {
        // Four vertex-build sites store 0.0f (xorps + movss) where the GOG exe stores 1.0f;
        // mov [ebp+d],0x3F800000 fits the same 8 bytes.
        static const struct { uintptr_t va; uint8_t disp; } k[] = {
            { game::addr::RainVertex1, 0xE0 }, { game::addr::RainVertex2, 0x04 },
            { game::addr::RainVertex3, 0x28 }, { game::addr::RainVertex4, 0x4C } };
        int done = 0, n = (int)(sizeof k / sizeof k[0]);
        for (auto& s : k) {
            const uint8_t was[8] = { 0x0F,0x57,0xC0, 0xF3,0x0F,0x11,0x45,s.disp };
            const uint8_t now[8] = { 0xC7,0x45,s.disp, 0x00,0x00,0x80,0x3F, 0x90 };
            static const uint8_t gogLoad[4] = { 0xF3, 0x0F, 0x10, 0x05 };   // movss xmm0,[OneFloat]
            if (CheckBytes(s.va, was, 8)) { if (WriteBytes(s.va, now, 8)) ++done; }
            else if (CheckBytes(s.va, gogLoad, 4) || CheckBytes(s.va, now, 8)) ++done;   // GOG exe: already fixed
        }
        AddStatus("Rain vertex fix", done == n, done == n ? "4 sites set to 1.0f (as GOG)" : "some sites differ");
    }
    Ui2D_InstallCodeHooks();
    GlyphText_InstallCodeHooks();
    PadLayout_InstallCodeHooks();
    SaveList_InstallCodeHooks();
    MenuDialog_InstallCodeHooks();
    lighting::LightingMenu::Install();
    Audio_InstallMenu();
    PadGame_InstallCodeHooks();
    AddStatus("2D pillarbox hooks", g_ui.hooked, g_ui.hooked ? "GUI rect " + Hex(game::addr::GuiDrawRect) + ", text " + Hex(game::addr::GuiDrawText) : "GUI renderer bytes differ");
}
