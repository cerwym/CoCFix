/**
 * @file padsdl.cpp
 * @brief Controller access through SDL3.
 *
 * SDL is started on the first poll, on the game's input thread. Its DirectInput backend is off:
 * it would load this very DLL (dinput8.dll) and run back into our own hooks. Raw Input and
 * Windows.Gaming.Input are off so SDL registers nothing that competes with the game's mouse and
 * keyboard; SDL's XInput and HIDAPI backends cover the controllers.
 */
#include "platform/common.h"
#include "features/input/padsdl.h"
#include <SDL3/SDL.h>

static bool         s_tried = false, s_ready = false;
static const int    kMaxPads = 8;
static SDL_Gamepad* s_pads[kMaxPads];                  // every connected pad, so the one in use can be followed
static int          s_npads = 0;
static SDL_Gamepad* s_pad = nullptr;                   // the one being followed
static char         s_name[64] = "none";               // our own copy: the panel reads it, SDL frees its string
static DWORD        s_rumbleSent = 0;                  // left | right << 16
static DWORD        s_rumbleTick = 0;

/** @brief Logs the SDL_* environment variables: a launcher can use them to hide controllers from SDL. */
static void LogSdlEnvironment()
{
    wchar_t* env = GetEnvironmentStringsW();
    if (!env) return;
    int found = 0;
    for (const wchar_t* e = env; *e; e += wcslen(e) + 1)
        if (!_wcsnicmp(e, L"SDL_", 4)) { Log("gamepad: environment %ls", e); found++; }
    FreeEnvironmentStringsW(env);
    if (!found) Log("gamepad: no SDL_ environment variables");
}

/** @brief Logs what SDL sees, whenever the number of devices changes. */
static void LogDevices()
{
    static int s_last = -1;
    int n = 0;
    SDL_JoystickID* ids = SDL_GetJoysticks(&n);
    if (n != s_last) {
        s_last = n;
        Log("gamepad: SDL sees %d joystick(s)", n);
        for (int i = 0; i < n; i++)
            Log("gamepad:   %s (%04x:%04x)%s", SDL_GetJoystickNameForID(ids[i]), SDL_GetJoystickVendorForID(ids[i]),
                SDL_GetJoystickProductForID(ids[i]), SDL_IsGamepad(ids[i]) ? "" : ", not a gamepad");
    }
    SDL_free(ids);
}

/** @brief Loads SDL3.dll and starts its gamepad subsystem, once. */
static bool Start()
{
    if (s_tried) return s_ready;
    s_tried = true;
    if (!LoadLibraryW(L"SDL3.dll")) { Log("gamepad: SDL3.dll not found, no controller support"); return false; }
    LogSdlEnvironment();
    PadClearLauncherHints();
    SDL_SetHint(SDL_HINT_JOYSTICK_DIRECTINPUT, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_WGI, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");                    // hot-plug without our own message pump
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_STEAM, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");   // the mapping handles focus itself
    SDL_SetHint(SDL_HINT_TIMER_RESOLUTION, "0");                   // leave the game's timer resolution alone
    double t0 = Uptime();
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) { Log("gamepad: SDL failed to start: %s", SDL_GetError()); return false; }
    SDL_SetGamepadEventsEnabled(false);                            // polled; nothing drains an event queue
    SDL_SetJoystickEventsEnabled(false);
    int v = SDL_GetVersion();
    Log("gamepad: SDL %d.%d.%d started in %.0f ms", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v),
        SDL_VERSIONNUM_MICRO(v), (Uptime() - t0) * 1000.0);
    s_ready = true;
    return true;
}

/** @brief Closes pads that have gone and opens new ones. */
static void Refresh()
{
    for (int i = 0; i < s_npads;) {
        if (SDL_GamepadConnected(s_pads[i])) { i++; continue; }
        Log("gamepad: disconnected: %s", SDL_GetGamepadName(s_pads[i]));
        if (s_pads[i] == s_pad) { s_pad = nullptr; s_rumbleSent = 0; strncpy_s(s_name, "none", _TRUNCATE); }
        SDL_CloseGamepad(s_pads[i]);
        s_pads[i] = s_pads[--s_npads];
    }
    int n = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&n);
    for (int i = 0; i < n && s_npads < kMaxPads; i++) {
        SDL_Gamepad* open = SDL_GetGamepadFromID(ids[i]);
        bool known = false;
        for (int k = 0; k < s_npads; k++) known |= s_pads[k] == open;
        if (known) continue;
        if (SDL_Gamepad* p = SDL_OpenGamepad(ids[i])) {
            s_pads[s_npads++] = p;
            Log("gamepad: connected: %s (%04x:%04x)", SDL_GetGamepadName(p), SDL_GetGamepadVendor(p),
                SDL_GetGamepadProduct(p));
        }
    }
    SDL_free(ids);
}

/** @brief Reads one pad in the mapping's form. */
static PadState ReadOne(SDL_Gamepad* p)
{
    PadState st = {};
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++)
        if (SDL_GetGamepadButton(p, (SDL_GamepadButton)b)) st.buttons |= PadButtonBit((SDL_GamepadButton)b);
    st.lx = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTX);
    st.ly = PadStickY(SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTY));
    st.rx = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_RIGHTX);
    st.ry = PadStickY(SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_RIGHTY));
    st.lt = PadTrigger(SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
    st.rt = PadTrigger(SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    return st;
}

bool PadSdl_Read(PadState& st)
{
    st = {};
    if (!Start()) return false;
    SDL_UpdateGamepads();
    LogDevices();
    Refresh();
    PadState states[kMaxPads];
    int current = -1;
    for (int i = 0; i < s_npads; i++) {
        states[i] = ReadOne(s_pads[i]);
        if (s_pads[i] == s_pad) current = i;
    }
    int pick = PadPick(states, s_npads, current);
    if (pick < 0) return false;
    if (s_pads[pick] != s_pad) {
        if (s_pad) SDL_RumbleGamepad(s_pad, 0, 0, 0);     // do not leave the other pad's motors running
        s_pad = s_pads[pick];
        s_rumbleSent = 0;
        const char* name = SDL_GetGamepadName(s_pad);
        strncpy_s(s_name, name ? name : "unnamed controller", _TRUNCATE);
        Log("gamepad: using %s", s_name);
    }
    st = states[pick];
    return true;
}

void PadSdl_Rumble(WORD left, WORD right)
{
    if (!s_pad) return;
    DWORD value = left | ((DWORD)right << 16);
    DWORD now = GetTickCount();
    // SDL rumble expires, so a running motor is renewed before the 5 s it is given.
    if (value == s_rumbleSent && (!value || now - s_rumbleTick < 2000)) return;
    SDL_RumbleGamepad(s_pad, left, right, 5000);
    s_rumbleSent = value;
    s_rumbleTick = now;
}

const char* PadSdl_Name() { return s_name; }
int         PadSdl_Id()   { return s_pad ? (int)SDL_GetGamepadID(s_pad) : -1; }
