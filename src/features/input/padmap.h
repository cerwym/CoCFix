/**
 * @file padmap.h
 * @brief SDL gamepad values in the form the pad mapping uses (the XInput bit layout and axis directions).
 */
#pragma once
#include <windows.h>
#include <SDL3/SDL_gamepad.h>
#include <initializer_list>

/** @brief One reading of a controller. Sticks: right and up positive. */
struct PadState { WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };

/** @brief The mapping's bit for an SDL button, 0 for buttons it does not use. Positions, not labels. */
inline WORD PadButtonBit(SDL_GamepadButton b)
{
    switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP:        return 0x0001;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:      return 0x0002;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:      return 0x0004;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:     return 0x0008;
    case SDL_GAMEPAD_BUTTON_START:          return 0x0010;
    case SDL_GAMEPAD_BUTTON_BACK:           return 0x0020;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:     return 0x0040;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:    return 0x0080;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:  return 0x0100;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return 0x0200;
    case SDL_GAMEPAD_BUTTON_SOUTH:          return 0x1000;
    case SDL_GAMEPAD_BUTTON_EAST:           return 0x2000;
    case SDL_GAMEPAD_BUTTON_WEST:           return 0x4000;
    case SDL_GAMEPAD_BUTTON_NORTH:          return 0x8000;
    default:                                return 0;
    }
}

/** @brief SDL's stick Y is positive downwards; the mapping's is positive upwards. */
inline SHORT PadStickY(Sint16 v) { return v == -32768 ? 32767 : (SHORT)-v; }

/** @brief SDL trigger 0..32767 to 0..255. */
inline BYTE PadTrigger(Sint16 v) { return v <= 0 ? 0 : (BYTE)(v * 255 / 32767); }

/** @brief True when a person is using the pad: a button, or a stick or trigger well beyond drift. */
inline bool PadInUse(const PadState& p)
{
    auto far_ = [](SHORT v) { return v > 16000 || v < -16000; };
    return p.buttons || p.lt > 64 || p.rt > 64 || far_(p.lx) || far_(p.ly) || far_(p.rx) || far_(p.ry);
}

/** @brief Index of the pad to follow among @p n: the current one (-1: none) until another is used and it is not. */
inline int PadPick(const PadState* pads, int n, int current)
{
    if (n <= 0) return -1;
    if (current >= n) current = -1;
    if (current >= 0 && PadInUse(pads[current])) return current;
    for (int i = 0; i < n; i++)
        if (PadInUse(pads[i])) return i;
    return current >= 0 ? current : 0;
}

/** @brief Removes SDL settings a launcher may pass in the environment to hide controllers. */
inline void PadClearLauncherHints()
{
    // Steam sets these so games see only its virtual pad, which needs its overlay inside the game process. We read the
    // controllers ourselves, so nothing may be hidden. Call before the first SDL call: SDL copies the environment.
    for (const wchar_t* name : { L"SDL_GAMECONTROLLER_IGNORE_DEVICES", L"SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT",
                                 L"SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD", L"SDL_JOYSTICK_HIDAPI_STEAMXBOX" })
        SetEnvironmentVariableW(name, nullptr);
}
