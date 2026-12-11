/**
 * @file dinput_hooks.cpp
 * @brief DirectInput 8 pass-through.
 *
 * The game gets the real System32 dinput8 objects. A few device methods are hooked so the game
 * can be cut off from keyboard and mouse while the dev panel has focus, and so synthetic and
 * gamepad input can be merged into the game's reads.
 */
#include "platform/common.h"
#include <vector>

static HMODULE s_real = nullptr;          ///< System32 dinput8.dll
static CRITICAL_SECTION s_cs;             ///< guards the device list and the synthetic input state
static bool s_csInit = false;
static volatile bool s_blocked = false;   ///< input is cut off from the game

/** @brief A device the game created. */
struct DevEntry { IDirectInputDevice8A* dev; bool mouse; DWORD coop; };
static std::vector<DevEntry> s_devs;

typedef HRESULT(WINAPI* DI8Create_t)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
typedef HRESULT(STDMETHODCALLTYPE* DICreateDevice_t)(IDirectInput8A*, REFGUID, LPDIRECTINPUTDEVICE8A*, LPUNKNOWN);
typedef ULONG  (STDMETHODCALLTYPE* Release_t)(IDirectInputDevice8A*);
typedef HRESULT(STDMETHODCALLTYPE* Acquire_t)(IDirectInputDevice8A*);
typedef HRESULT(STDMETHODCALLTYPE* GetState_t)(IDirectInputDevice8A*, DWORD, LPVOID);
typedef HRESULT(STDMETHODCALLTYPE* GetData_t)(IDirectInputDevice8A*, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);
typedef HRESULT(STDMETHODCALLTYPE* SetCoop_t)(IDirectInputDevice8A*, HWND, DWORD);

static DICreateDevice_t o_CreateDevice = nullptr;
static Release_t  o_Release = nullptr;
static Acquire_t  o_Acquire = nullptr, o_Unacquire = nullptr;
static GetState_t o_GetState = nullptr;
static GetData_t  o_GetData = nullptr;
static SetCoop_t  o_SetCoop = nullptr;

/** @brief Loads the real dinput8.dll on first use and returns an export. */
FARPROC DInput_Real(const char* name)
{
    if (!s_real) {
        wchar_t path[MAX_PATH];
        GetSystemDirectoryW(path, MAX_PATH);
        wcscat_s(path, L"\\dinput8.dll");
        s_real = LoadLibraryW(path);
        Log("dinput8: real dll %ls -> %p", path, (void*)s_real);
    }
    return s_real ? GetProcAddress(s_real, name) : nullptr;
}

/** @brief Finds a tracked device, or null. */
static DevEntry* Find(IDirectInputDevice8A* d)
{
    for (auto& e : s_devs) if (e.dev == d) return &e;
    return nullptr;
}

/** @brief Release hook: forgets the device when its last reference goes. */
static ULONG STDMETHODCALLTYPE hk_Release(IDirectInputDevice8A* d)
{
    ULONG r = o_Release(d);
    if (r == 0) {
        EnterCriticalSection(&s_cs);
        for (size_t i = 0; i < s_devs.size(); i++)
            if (s_devs[i].dev == d) { s_devs.erase(s_devs.begin() + i); break; }
        LeaveCriticalSection(&s_cs);
    }
    return r;
}

/** @brief Acquire hook: refuses while input is blocked. */
static HRESULT STDMETHODCALLTYPE hk_Acquire(IDirectInputDevice8A* d)
{
    if (s_blocked) return DIERR_OTHERAPPHASPRIO;
    return o_Acquire(d);
}

// Synthetic input. Held keys and buttons expire at a tick count. Buffered readers
// (GetDeviceData) get press and release events; immediate readers (GetDeviceState) see the
// held state.
static DWORD s_keyUntil[256];       ///< tick count at which each held key expires
static DWORD s_btnUntil[4];         ///< same for mouse buttons
static volatile LONG s_dx = 0, s_dy = 0;   ///< injected mouse motion not yet read
/** @brief A buffered event waiting for the next GetDeviceData. */
struct PendingEvt { bool mouse; DWORD ofs; DWORD data; };
static std::vector<PendingEvt> s_events;
static bool s_keyHeld[256], s_btnHeld[4];
static bool s_loggedState[2], s_loggedData[2];   ///< first-use log done, per device kind

/** @brief True while a hold has not expired. */
static bool Held(DWORD until) { return until && (int)(until - GetTickCount()) > 0; }

/** @brief Emits release events for expired holds. The caller holds s_cs. */
static void PumpReleases()
{
    for (int k = 0; k < 256; k++)
        if (s_keyHeld[k] && !Held(s_keyUntil[k])) { s_keyHeld[k] = false; s_keyUntil[k] = 0; s_events.push_back({ false, (DWORD)k, 0 }); }
    for (int b = 0; b < 4; b++)
        if (s_btnHeld[b] && !Held(s_btnUntil[b])) { s_btnHeld[b] = false; s_btnUntil[b] = 0; s_events.push_back({ true, (DWORD)(DIMOFS_BUTTON0 + b), 0 }); }
}

/** @brief True if synthetic input is pending for the keyboard or the mouse. */
static bool AnyInjection(bool mouse)
{
    if (mouse) {
        if (s_dx || s_dy) return true;
        for (int b = 0; b < 4; b++) if (s_btnHeld[b]) return true;
    } else {
        for (int k = 0; k < 256; k++) if (s_keyHeld[k]) return true;
    }
    for (auto& e : s_events) if (e.mouse == mouse) return true;
    return false;
}

/** @brief Holds a key for `ms` milliseconds (default 100). */
void DInput_InjectKey(int dik, int ms)
{
    if (dik <= 0 || dik > 255 || !s_csInit) return;
    EnterCriticalSection(&s_cs);
    s_keyUntil[dik] = GetTickCount() + (ms > 0 ? ms : 100);
    if (!s_keyHeld[dik]) { s_keyHeld[dik] = true; s_events.push_back({ false, (DWORD)dik, 0x80 }); }
    LeaveCriticalSection(&s_cs);
}

/** @brief True while synthetic input holds a key (dev commands, the test harness). */
bool DInput_InjectedKeyHeld(int dik)
{
    if (dik <= 0 || dik > 255 || !s_csInit) return false;
    EnterCriticalSection(&s_cs);
    const bool held = s_keyHeld[dik] && Held(s_keyUntil[dik]);
    LeaveCriticalSection(&s_cs);
    return held;
}

/** @brief Adds relative mouse motion. */
void DInput_InjectMouse(int dx, int dy)
{
    if (!s_csInit) return;
    EnterCriticalSection(&s_cs);
    s_dx += dx; s_dy += dy;
    if (dx) s_events.push_back({ true, DIMOFS_X, (DWORD)dx });
    if (dy) s_events.push_back({ true, DIMOFS_Y, (DWORD)dy });
    LeaveCriticalSection(&s_cs);
}

/** @brief Holds a mouse button for `ms` milliseconds (default 100). */
void DInput_InjectButton(int b, int ms)
{
    if (b < 0 || b > 3 || !s_csInit) return;
    EnterCriticalSection(&s_cs);
    s_btnUntil[b] = GetTickCount() + (ms > 0 ? ms : 100);
    if (!s_btnHeld[b]) { s_btnHeld[b] = true; s_events.push_back({ true, (DWORD)(DIMOFS_BUTTON0 + b), 0x80 }); }
    LeaveCriticalSection(&s_cs);
}

/** @brief GetDeviceState hook: merges synthetic and gamepad input into the game's state. */
static HRESULT STDMETHODCALLTYPE hk_GetState(IDirectInputDevice8A* d, DWORD size, LPVOID data)
{
    if (s_blocked) { if (data) memset(data, 0, size); return DI_OK; }
    HRESULT hr = o_GetState(d, size, data);
    EnterCriticalSection(&s_cs);
    auto e = Find(d);
    bool mouse = e && e->mouse;
    if (!s_loggedState[mouse]) { s_loggedState[mouse] = true; Log("dinput8: game polls %s with GetDeviceState(%lu)", mouse ? "mouse" : "keyboard", size); }
    PumpReleases();

    // Note keyboard / mouse use (for button glyphs) from real input, before the pad is merged.
    {
        bool used = AnyInjection(mouse);   // the dev harness's synthetic input counts as keyboard / mouse
        if (FAILED(hr) || !data) {}
        else if (!mouse && size >= 256) { for (DWORD k = 0; k < 256 && !used; k++) used = (((BYTE*)data)[k] & 0x80) != 0; }
        else if (mouse && size >= sizeof(DIMOUSESTATE)) {
            auto ms = (DIMOUSESTATE*)data;
            used = used || abs(ms->lX) + abs(ms->lY) > 3 || ms->lZ != 0;
            for (int b = 0; b < 4; b++) used |= (ms->rgbButtons[b] & 0x80) != 0;
        }
        if (used) Input_Note(DEV_KEYBOARD);
    }

    // The gamepad is polled on every read; its mouse motion accumulates until the mouse is read.
    static PadOutput s_pad;
    static float s_padDx = 0, s_padDy = 0;
    static LONG s_padDz = 0;
    static bool s_wheelUp = false, s_wheelDown = false;
    Pad_Poll(s_pad);
    s_padDx += s_pad.dx; s_padDy += s_pad.dy;
    if (s_pad.wheelUp && !s_wheelUp) s_padDz += WHEEL_DELTA;          // one notch per press
    if (s_pad.wheelDown && !s_wheelDown) s_padDz -= WHEEL_DELTA;
    s_wheelUp = s_pad.wheelUp; s_wheelDown = s_pad.wheelDown;
    bool padActive = false;
    if (mouse) {
        padActive = s_padDx != 0 || s_padDy != 0 || s_padDz != 0;
        for (int b = 0; b < 4; b++) padActive |= s_pad.buttons[b];
    } else {
        for (int k = 0; k < 256 && !padActive; k++) padActive = s_pad.keys[k];
    }

    if (data && (AnyInjection(mouse) || padActive)) {
        if (FAILED(hr)) memset(data, 0, size);
        if (!mouse && size >= 256) {
            for (int k = 0; k < 256; k++) if (s_keyHeld[k] || s_pad.keys[k]) ((BYTE*)data)[k] = 0x80;
        } else if (mouse && size >= sizeof(DIMOUSESTATE)) {
            auto ms = (DIMOUSESTATE*)data;
            ms->lX += s_dx + (LONG)s_padDx; ms->lY += s_dy + (LONG)s_padDy; ms->lZ += s_padDz;
            s_dx = s_dy = 0; s_padDx = s_padDy = 0; s_padDz = 0;
            for (int b = 0; b < 4; b++) if (s_btnHeld[b] || s_pad.buttons[b]) ms->rgbButtons[b] = 0x80;
        }
        // A state reader does not use buffered events.
        for (size_t i = 0; i < s_events.size();) if (s_events[i].mouse == mouse) s_events.erase(s_events.begin() + i); else i++;
        hr = DI_OK;
    }
    LeaveCriticalSection(&s_cs);
    return hr;
}

/** @brief GetDeviceData hook: appends synthetic events to the game's buffered reads. */
static HRESULT STDMETHODCALLTYPE hk_GetData(IDirectInputDevice8A* d, DWORD cb, LPDIDEVICEOBJECTDATA od,
                                            LPDWORD inout, DWORD flags)
{
    if (s_blocked) { if (inout) *inout = 0; return DI_OK; }
    DWORD cap = inout ? *inout : 0;
    HRESULT hr = o_GetData(d, cb, od, inout, flags);
    EnterCriticalSection(&s_cs);
    auto e = Find(d);
    bool mouse = e && e->mouse;
    if (!s_loggedData[mouse]) { s_loggedData[mouse] = true; Log("dinput8: game reads %s with GetDeviceData", mouse ? "mouse" : "keyboard"); }
    PumpReleases();
    if (od && inout && !(flags & DIGDD_PEEK) && cb >= sizeof(DIDEVICEOBJECTDATA) && AnyInjection(mouse)) {
        DWORD n = FAILED(hr) ? 0 : *inout;
        for (size_t i = 0; i < s_events.size() && n < cap;) {
            if (s_events[i].mouse != mouse) { i++; continue; }
            auto rec = (DIDEVICEOBJECTDATA*)((BYTE*)od + (size_t)n * cb);
            memset(rec, 0, cb);
            rec->dwOfs = s_events[i].ofs;
            rec->dwData = s_events[i].data;
            rec->dwTimeStamp = GetTickCount();
            n++;
            s_events.erase(s_events.begin() + i);
        }
        if (mouse) s_dx = s_dy = 0;
        *inout = n;
        hr = DI_OK;
    }
    LeaveCriticalSection(&s_cs);
    return hr;
}

/** @brief SetCooperativeLevel hook: records the flags. */
static HRESULT STDMETHODCALLTYPE hk_SetCoop(IDirectInputDevice8A* d, HWND w, DWORD flags)
{
    EnterCriticalSection(&s_cs);
    if (auto e = Find(d)) e->coop = flags;
    bool mouse = Find(d) && Find(d)->mouse;
    LeaveCriticalSection(&s_cs);
    Log("dinput8: %s SetCooperativeLevel(0x%lX)", mouse ? "mouse" : "keyboard", flags);
    return o_SetCoop(d, w, flags);
}

/** @brief CreateDevice hook: hooks the keyboard and mouse device methods. */
static HRESULT STDMETHODCALLTYPE hk_DICreateDevice(IDirectInput8A* di, REFGUID g,
                                                   LPDIRECTINPUTDEVICE8A* out, LPUNKNOWN outer)
{
    HRESULT hr = o_CreateDevice(di, g, out, outer);
    if (FAILED(hr) || !out || !*out) return hr;
    bool mouse = IsEqualGUID(g, GUID_SysMouse) != 0;
    bool kbd = IsEqualGUID(g, GUID_SysKeyboard) != 0;
    Log("dinput8: CreateDevice(%s) -> %p", mouse ? "SysMouse" : kbd ? "SysKeyboard" : "other",
        (void*)*out);
    void** vt = *(void***)*out;
    VTableHook(vt, 2,  (void*)&hk_Release,  (void**)&o_Release);
    VTableHook(vt, 7,  (void*)&hk_Acquire,  (void**)&o_Acquire);
    o_Unacquire = (Acquire_t)vt[8];
    VTableHook(vt, 9,  (void*)&hk_GetState, (void**)&o_GetState);
    VTableHook(vt, 10, (void*)&hk_GetData,  (void**)&o_GetData);
    VTableHook(vt, 13, (void*)&hk_SetCoop,  (void**)&o_SetCoop);
    EnterCriticalSection(&s_cs);
    s_devs.push_back({ *out, mouse, 0 });
    LeaveCriticalSection(&s_cs);
    return hr;
}

/** @brief DirectInput8Create entry: forwards to the real DLL and hooks CreateDevice. */
HRESULT DInput_Create(HINSTANCE hinst, DWORD ver, REFIID riid, LPVOID* out, LPUNKNOWN outer)
{
    if (!s_csInit) { InitializeCriticalSection(&s_cs); s_csInit = true; }
    auto real = (DI8Create_t)DInput_Real("DirectInput8Create");
    if (!real) return DIERR_GENERIC;
    HRESULT hr = real(hinst, ver, riid, out, outer);
    Log("dinput8: DirectInput8Create(ver 0x%lX) -> 0x%08lX", ver, hr);
    if (SUCCEEDED(hr) && out && *out && IsEqualIID(riid, IID_IDirectInput8A))
        VTableHook(*(void***)*out, 3, (void*)&hk_DICreateDevice, (void**)&o_CreateDevice);
    return hr;
}

/** @brief Cuts the game off from (or reconnects it to) keyboard and mouse. Unacquires devices when blocking. */
void DInput_SetBlocked(bool blocked)
{
    if (!s_csInit || s_blocked == blocked) { s_blocked = blocked; return; }
    s_blocked = blocked;
    EnterCriticalSection(&s_cs);
    for (auto& e : s_devs) {
        if (blocked) { if (o_Unacquire) o_Unacquire(e.dev); }   // frees an exclusive mouse
        else if (o_Acquire) o_Acquire(e.dev);
    }
    LeaveCriticalSection(&s_cs);
}
