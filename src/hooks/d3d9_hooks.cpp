/**
 * @file d3d9_hooks.cpp
 * @brief Direct3D 9 hooks.
 *
 * IAT hook on Direct3DCreate9 (the first point where the game's code is decrypted);
 * IDirect3D9::CreateDevice and IDirect3DDevice9::Reset apply the refresh, vsync and window
 * overrides; IDirect3DDevice9::Present runs the dev panel, frame limiter and frame statistics.
 */
#include "platform/common.h"
#include "features/audio/audio.h"
#include "features/lighting/shader_registry.h"
#include "features/lighting/lighting_manager.h"
#include "features/lighting/lighting_menu.h"

IDirect3D9*       g_d3d = nullptr;
IDirect3DDevice9* g_dev = nullptr;
HWND  g_hwnd = nullptr;
UINT  g_bbW = 0, g_bbH = 0, g_refresh = 0;
bool  g_windowed = false;
UINT  g_presentInterval = 0;
DWORD g_renderThread = 0;
ModeInfo g_modes;

typedef IDirect3D9*(WINAPI* Create9_t)(UINT);
typedef HRESULT(STDMETHODCALLTYPE* CreateDevice_t)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD,
                                                   D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
typedef HRESULT(STDMETHODCALLTYPE* Reset_t)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
typedef HRESULT(STDMETHODCALLTYPE* Present_t)(IDirect3DDevice9*, const RECT*, const RECT*, HWND,
                                              const RGNDATA*);

static Create9_t      o_Create9 = nullptr;
static CreateDevice_t o_CreateDevice = nullptr;
static Reset_t        o_Reset = nullptr;
static Present_t      o_Present = nullptr;

typedef void(STDMETHODCALLTYPE* SetGammaRamp_t)(IDirect3DDevice9*, UINT, DWORD, const D3DGAMMARAMP*);
static SetGammaRamp_t o_SetGammaRamp = nullptr;

/// Dev command "forcelost": Present reports D3DERR_DEVICELOST once, then TestCooperativeLevel
/// reports D3DERR_DEVICENOTRESET once, so the game runs its reset routine without an Alt-Tab.
typedef HRESULT(STDMETHODCALLTYPE* TestCoop_t)(IDirect3DDevice9*);
static TestCoop_t o_TestCoop = nullptr;
static volatile LONG s_forceLost = 0;   ///< 1 = next Present reports lost, 2 = next TestCooperativeLevel reports not-reset
/** @brief Arms the forced device loss. */
void D3D9_ForceLost() { s_forceLost = 1; }

/** @brief TestCooperativeLevel hook: reports not-reset once after a forced loss. */
static HRESULT STDMETHODCALLTYPE hk_TestCoop(IDirect3DDevice9* dev)
{
    if (InterlockedCompareExchange(&s_forceLost, 0, 2) == 2) { Log("d3d9: forced D3DERR_DEVICENOTRESET (test)"); return D3DERR_DEVICENOTRESET; }
    return o_TestCoop(dev);
}
/** @brief Gives the window the exe's own icon group; the game sets no window icon. */
static void ApplyWindowIcon()
{
    if (!g_hwnd) return;
    HINSTANCE exe = GetModuleHandleW(nullptr);
    for (WORD id : { 107, 108 }) {
        HICON big = (HICON)LoadImageW(exe, MAKEINTRESOURCEW(id), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
        HICON sm = (HICON)LoadImageW(exe, MAKEINTRESOURCEW(id), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
        if (!big && !sm) continue;
        if (!big) big = sm;
        if (!sm) sm = big;
        SendMessageW(g_hwnd, WM_SETICON, ICON_BIG, (LPARAM)big);
        SendMessageW(g_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)sm);
        SetClassLongPtrW(g_hwnd, GCLP_HICON, (LONG_PTR)big);       // some shells read the class icon for the taskbar
        SetClassLongPtrW(g_hwnd, GCLP_HICONSM, (LONG_PTR)sm);
        Log("window: icon group %u applied (big %p small %p; window now reports big %p small %p)", (unsigned)id, big, sm,
            (void*)SendMessageW(g_hwnd, WM_GETICON, ICON_BIG, 0), (void*)SendMessageW(g_hwnd, WM_GETICON, ICON_SMALL, 0));
        return;
    }
    Log("window: no icon resource found in the exe");
}

/** @brief SetGammaRamp hook: records the game's ramp (see gamma.cpp), remaps it in exclusive fullscreen, then passes it on. */
static void STDMETHODCALLTYPE hk_SetGammaRamp(IDirect3DDevice9* self, UINT sc, DWORD flags, const D3DGAMMARAMP* r)
{
    Gamma_OnSetRamp(r);
    D3DGAMMARAMP m;
    if (r && !g_windowed && Gamma_RemapForDevice(r, &m)) r = &m;
    o_SetGammaRamp(self, sc, flags, r);
}

/** @brief Applies the windowed, refresh, MSAA and vsync overrides to the present parameters. Picks a refresh rate the adapter offers for the mode. */
static void AdjustPresentParams(IDirect3D9* d3d, UINT adapter, D3DPRESENT_PARAMETERS* pp)
{
    Log("d3d9: game asks %ux%u fmt=%d windowed=%d hz=%u interval=0x%X msaa=%d",
        pp->BackBufferWidth, pp->BackBufferHeight, pp->BackBufferFormat, pp->Windowed,
        pp->FullScreen_RefreshRateInHz, pp->PresentationInterval, pp->MultiSampleType);

    if (g_cfg.windowed && !pp->Windowed) {
        pp->Windowed = TRUE;
        pp->FullScreen_RefreshRateInHz = 0;
        Log("d3d9: forcing borderless window %ux%u", pp->BackBufferWidth, pp->BackBufferHeight);
    }
    if (!pp->Windowed && d3d) {
        D3DFORMAT fmt = D3DFMT_X8R8G8B8;
        UINT n = d3d->GetAdapterModeCount(adapter, fmt);
        UINT bestAtRes = 0, exact = 0;
        DEVMODEW dm = {}; dm.dmSize = sizeof dm;
        EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm);
        bool desktopRes = false;
        for (UINT i = 0; i < n; i++) {
            D3DDISPLAYMODE m;
            if (FAILED(d3d->EnumAdapterModes(adapter, fmt, i, &m))) continue;
            if (m.Width == dm.dmPelsWidth && m.Height == dm.dmPelsHeight) desktopRes = true;
            if (m.Width == pp->BackBufferWidth && m.Height == pp->BackBufferHeight) {
                if (m.RefreshRate > bestAtRes) bestAtRes = m.RefreshRate;
                if (m.RefreshRate == pp->FullScreen_RefreshRateInHz) exact = m.RefreshRate;
            }
        }
        g_modes.count = n;
        g_modes.hasDesktopRes = desktopRes;
        g_modes.maxHzAtRes = bestAtRes;
        Log("d3d9: adapter lists %u X8R8G8B8 modes; desktop %lux%lu %s; max %u Hz at %ux%u",
            n, dm.dmPelsWidth, dm.dmPelsHeight, desktopRes ? "present" : "MISSING", bestAtRes,
            pp->BackBufferWidth, pp->BackBufferHeight);

        UINT want = pp->FullScreen_RefreshRateInHz;
        if (_stricmp(g_cfg.refresh.c_str(), "max") == 0) want = bestAtRes;
        if (bestAtRes == 0) {
            Log("d3d9: WARNING no adapter mode matches %ux%u", pp->BackBufferWidth, pp->BackBufferHeight);
        } else if (!exact || want != pp->FullScreen_RefreshRateInHz) {
            UINT pick = 0;   // highest offered rate not above 'want'
            for (UINT i = 0; i < n; i++) {
                D3DDISPLAYMODE m;
                if (FAILED(d3d->EnumAdapterModes(adapter, fmt, i, &m))) continue;
                if (m.Width == pp->BackBufferWidth && m.Height == pp->BackBufferHeight &&
                    m.RefreshRate <= want && m.RefreshRate > pick) pick = m.RefreshRate;
            }
            if (!pick) pick = bestAtRes;
            Log("d3d9: refresh %u -> %u Hz", pp->FullScreen_RefreshRateInHz, pick);
            pp->FullScreen_RefreshRateInHz = pick;
        }
    }
    Gfx_AdjustMsaa(d3d, adapter, pp);
    if (g_cfg.vsync == 0) pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    else if (g_cfg.vsync == 1) pp->PresentationInterval = D3DPRESENT_INTERVAL_ONE;
}

/** @brief Turns a window into a borderless popup covering its monitor. */
static void MakeBorderless(HWND w, UINT width, UINT height)
{
    if (!w) return;
    HMONITOR mon = MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoW(mon, &mi);
    SetWindowLongA(w, GWL_STYLE, WS_POPUP | WS_VISIBLE);
    SetWindowLongA(w, GWL_EXSTYLE, GetWindowLongA(w, GWL_EXSTYLE) & ~(WS_EX_TOPMOST | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE));
    SetWindowPos(w, HWND_NOTOPMOST, mi.rcMonitor.left, mi.rcMonitor.top, width, height,
                 SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
}

/** @brief Stores the back buffer size, refresh rate, windowed flag and present interval. */
static void RecordParams(const D3DPRESENT_PARAMETERS* pp)
{
    g_bbW = pp->BackBufferWidth;
    g_bbH = pp->BackBufferHeight;
    g_refresh = pp->FullScreen_RefreshRateInHz;
    g_windowed = pp->Windowed != FALSE;
    g_presentInterval = pp->PresentationInterval;
}

/** @brief Present hook: per-frame work (gamma pass, panel, ticks, limiter) before the real Present. */
static HRESULT STDMETHODCALLTYPE hk_Present(IDirect3DDevice9* dev, const RECT* src, const RECT* dst,
                                            HWND wnd, const RGNDATA* dirty)
{
    if (dev == g_dev) Limiter_PresentEnter();
    if (dev == g_dev) {
        g_renderThread = GetCurrentThreadId();
        static int s_presents = 0;
        if (g_cfg.returnFocus && (s_presents == 1 || s_presents == 120) && g_prevForeground &&
            IsWindow(g_prevForeground) && GetForegroundWindow() == g_hwnd) {
            SetForegroundWindow(g_prevForeground);
            Log("dev: focus returned to window %p", (void*)g_prevForeground);
        }
        if (s_presents == 0) {
            g_firstPresentAt = Uptime();
            Log("d3d9: first frame presented %.3f s after CoCFix loaded", g_firstPresentAt);
        }
        s_presents++;
        if (s_presents == 2 || s_presents == 300) ApplyWindowIcon();   // after the window is shown
        Gamma_ReapplyDevice(dev);
        Gamma_Apply(dev);      // before the panel and screenshots, so they match what the player sees
        Panel_Render(dev);
        PadLayout_Tick();
        SaveList_Tick();
        MenuDialog_Tick();
        lighting::LightingMenu::Tick();
        Audio_Tick();
        lighting::LightingManager::Get().Tick();
        if (g_cfg.devCommands) DevCmd_Tick(dev);
        Limiter_Wait();
    }
    if (dev == g_dev) { Ui2D_FrameEnd(); PadGame_Frame(); lighting::ShaderRegistry::Get().FrameEnd(); }
    HRESULT hr = o_Present(dev, src, dst, wnd, dirty);
    if (dev == g_dev && InterlockedCompareExchange(&s_forceLost, 2, 1) == 1) { Log("d3d9: forced D3DERR_DEVICELOST from Present (test)"); return D3DERR_DEVICELOST; }
    if (dev == g_dev) Limiter_FramePresented();
    return hr;
}

/** @brief Reset hook: releases the overlay device objects, applies the overrides and records the new parameters. */
static HRESULT STDMETHODCALLTYPE hk_Reset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp)
{
    Log("d3d9: Reset");
    Panel_OnLost();
    Gamma_OnLost(); MenuBg_OnLost();
    if (pp) AdjustPresentParams(g_d3d, D3DADAPTER_DEFAULT, pp);
    if (ResTrack_LiveCount() > 0) ResTrack_LogLive("before Reset");
    HRESULT hr = o_Reset(dev, pp);
    g_lastResetHr = hr;
    InterlockedIncrement(&g_resetCount);
    if (FAILED(hr)) {
        Log("d3d9: Reset FAILED 0x%08lX - the stock game does not handle this and usually crashes next", hr);
        ResTrack_LogLive("after failed Reset");
    }
    if (SUCCEEDED(hr) && pp) {
        RecordParams(pp);
        if (g_cfg.windowed) MakeBorderless(g_hwnd, g_bbW, g_bbH);
        Panel_OnReset();
    }
    Log("d3d9: Reset -> 0x%08lX (%ux%u)", hr, g_bbW, g_bbH);
    return hr;
}

/** @brief CreateDevice hook: applies the overrides, captures the device and window, hooks the device methods. */
static HRESULT STDMETHODCALLTYPE hk_CreateDevice(IDirect3D9* self, UINT adapter, D3DDEVTYPE type,
                                                 HWND focus, DWORD flags,
                                                 D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out)
{
    if (pp) AdjustPresentParams(self, adapter, pp);
    if (pp && g_cfg.windowed) MakeBorderless(pp->hDeviceWindow ? pp->hDeviceWindow : focus,
                                             pp->BackBufferWidth, pp->BackBufferHeight);
    HRESULT hr = o_CreateDevice(self, adapter, type, focus, flags, pp, out);
    Log("d3d9: CreateDevice(adapter %u, flags 0x%lX) -> 0x%08lX", adapter, flags, hr);
    if (FAILED(hr) || !out || !*out || !pp) return hr;

    g_dev = *out;
    g_hwnd = pp->hDeviceWindow ? pp->hDeviceWindow : focus;
    ApplyWindowIcon();
    RecordParams(pp);
    Log("d3d9: device %ux%u @ %u Hz, %s, interval 0x%X", g_bbW, g_bbH, g_refresh,
        g_windowed ? "windowed" : "fullscreen", g_presentInterval);

    void** vt = *(void***)g_dev;
    VTableHook(vt, 16, (void*)&hk_Reset, (void**)&o_Reset);
    VTableHook(vt, 17, (void*)&hk_Present, (void**)&o_Present);
    VTableHook(vt, 3, (void*)&hk_TestCoop, (void**)&o_TestCoop);
    VTableHook(vt, 21, (void*)&hk_SetGammaRamp, (void**)&o_SetGammaRamp);
    ResTrack_Install(g_dev);
    lighting::ShaderRegistry::Get().Install(g_dev);   // before Ui2D_Install: owns the shader slots
    Ui2D_Install(g_dev);
    MenuBg_Install(g_dev);
    Gfx_Install(g_dev);
    Panel_Init(g_dev, g_hwnd);
    lighting::LightingManager::Get().Init();
    return hr;
}

/** @brief Direct3DCreate9 hook: applies the code patches (.text is decrypted by now) and hooks CreateDevice. */
static IDirect3D9* WINAPI hk_Direct3DCreate9(UINT sdk)
{
    // SteamStub has decrypted .text by now. These calls are idempotent; they normally run
    // earlier from the CRT start-up hook.
    Unlocks_ApplyCode();
    Game_InstallCodeHooks();
    IDirect3D9* d3d = o_Create9(sdk);
    Log("d3d9: Direct3DCreate9(%u) -> %p", sdk, (void*)d3d);
    if (d3d) {
        g_d3d = d3d;
        Game_ValidateMultisample(d3d);
        VTableHook(*(void***)d3d, 16, (void*)&hk_CreateDevice, (void**)&o_CreateDevice);
    }
    return d3d;
}

/** @brief Hooks Direct3DCreate9 in the exe's import table. */
void D3D9_InstallImportHook()
{
    if (o_Create9) return;
    bool ok = IATHook(GetModuleHandleW(nullptr), "d3d9.dll", "Direct3DCreate9",
                      (void*)&hk_Direct3DCreate9, (void**)&o_Create9);
    HMODULE d3d9 = GetModuleHandleW(L"d3d9.dll");
    void* real = d3d9 ? (void*)GetProcAddress(d3d9, "Direct3DCreate9") : nullptr;
    Log("d3d9: IAT hook Direct3DCreate9 %s (IAT held %p, d3d9 export %p)",
        ok ? "installed" : "FAILED", (void*)o_Create9, real);
    if (!ok) o_Create9 = nullptr;
    else if (o_Create9 != real && real) {
        // The IAT entry is not bound yet or was redirected by something else: call the export directly.
        Log("d3d9: IAT entry was not the d3d9 export, using the export as original");
        o_Create9 = (Create9_t)real;
    }
}
