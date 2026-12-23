/**
 * @file main.cpp
 * @brief dinput8.dll proxy entry point.
 *
 * The game imports DirectInput8Create from dinput8.dll. Windows searches the exe's folder first,
 * so this DLL loads instead of the system one. Every export is forwarded to the real System32
 * dinput8.dll, and DllMain installs the fixes.
 */
#include "platform/common.h"
#include "features/audio/audio.h"

std::wstring g_dir;
HWND g_prevForeground = nullptr;

/** @brief Sets g_dir to the folder of this DLL, with trailing backslash. */
static void ResolveDir(HMODULE self)
{
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, buf, MAX_PATH);
    std::wstring p(buf, n);
    g_dir = p.substr(0, p.find_last_of(L"\\/") + 1);
}

/** @brief Process attach: loads config and installs the early hooks. */
BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        g_prevForeground = GetForegroundWindow();   // for [Dev] ReturnFocus
        ResolveDir(hinst);
        LogInit(g_dir + L"cocfix.log");
        Log("CoCFix %s loaded into pid %lu", COCFIX_VERSION, GetCurrentProcessId());
        Log("build: commit %s, Windows up %.1f days", COCFIX_COMMIT, GetTickCount64() / 86400000.0);
        ConfigLoad();
        Game_DetectDcotePatch();
        Audio_InstallImportHook();
        FileHooks_Install();        // data-file patches + optional startup trace
        Crash_Install();
        Stability_ApplyAffinity();
        MemWatch_Start();
        // The embedded settings XML is plain text in .rdata; edit it before the game parses it.
        if (!Game_DcotePatched()) Unlocks_ApplyXml();
        if (!Game_DcotePatched()) Unlocks_InstallEarlyHook(); // code patches at the game's CRT start-up
        // Must run before the game reads HKCU\...\Call Of Cthulhu DCoTE\Settings.
        Game_ApplyRegistryDisplay();
        // The import table is already bound here, but SteamStub still encrypts .text, so code
        // patches wait until the game calls Direct3DCreate9.
        D3D9_InstallImportHook();
    }
    return TRUE;
}

// Forwarded exports: each calls the real dinput8.dll.
extern "C" HRESULT WINAPI Proxy_DirectInput8Create(HINSTANCE hinst, DWORD ver, REFIID riid,
                                                   LPVOID* out, LPUNKNOWN outer)
{
    return DInput_Create(hinst, ver, riid, out, outer);
}

extern "C" HRESULT WINAPI Proxy_DllCanUnloadNow()
{
    auto f = (HRESULT(WINAPI*)())DInput_Real("DllCanUnloadNow");
    return f ? f() : S_FALSE;
}

extern "C" HRESULT WINAPI Proxy_DllGetClassObject(REFCLSID c, REFIID r, LPVOID* o)
{
    auto f = (HRESULT(WINAPI*)(REFCLSID, REFIID, LPVOID*))DInput_Real("DllGetClassObject");
    return f ? f(c, r, o) : CLASS_E_CLASSNOTAVAILABLE;
}

extern "C" HRESULT WINAPI Proxy_DllRegisterServer()
{
    auto f = (HRESULT(WINAPI*)())DInput_Real("DllRegisterServer");
    return f ? f() : E_FAIL;
}

extern "C" HRESULT WINAPI Proxy_DllUnregisterServer()
{
    auto f = (HRESULT(WINAPI*)())DInput_Real("DllUnregisterServer");
    return f ? f() : E_FAIL;
}
