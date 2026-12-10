/**
 * @file padgame.cpp
 * @brief Hooks into the Xbox controller code that is still present in the PC build.
 *
 *  - Analogue movement: the player speed getter is scaled by the left stick's deflection, shaped
 *    by the original curve IoTables\LeftStickForward.iot (see gamepad.cpp). Direction still comes
 *    from the movement keys the pad presses.
 *  - Rumble: heartbeat, weapons and scripted shakes write motor speeds into XINPUT_VIBRATION-style
 *    structs {WORD left, right} through two setters; only the final XInputSetState call was
 *    removed. Every struct's latest values are recorded and the strongest are sent to the pad.
 *  - Analogue lean: the lean smoother's target is replaced by the stick tilt in lean mode.
 */
#include "platform/common.h"
#include "game/addresses.h"
#include <intrin.h>

PadGameStats g_padGame;   ///< counters shown in the panel

// ---- analogue movement ---------------------------------------------------------------------
static const uint8_t kSpeed[] = { 0x83, 0xEC, 0x08, 0x80, 0xB9, 0x29, 0x01, 0x00, 0x00, 0x00 };
typedef float(__thiscall* Speed_t)(void*);
static Speed_t o_Speed = nullptr;

/** @brief Player speed getter hook: scales the result by the stick deflection. */
static float __fastcall hk_Speed(void* self, void*)
{
    float v = o_Speed(self);
    float k = Pad_MoveScale();
    g_padGame.moveScale = k;
    if (k >= 0.0f && k < 1.0f) v *= k;
    return v;
}

// ---- rumble --------------------------------------------------------------------------------
static const uint8_t kSetMotor[] = { 0x66, 0x8B, 0x44, 0x24, 0x04 };   // mov ax, [esp+4]
typedef void(__thiscall* SetMotor_t)(void*, DWORD);
static SetMotor_t o_SetRight = nullptr, o_SetLeft = nullptr;

/** @brief A vibration struct that has been written recently. */
struct Source {
    void*     vib;      ///< the {WORD left, right} struct
    uintptr_t caller;   ///< return address of the last write
    double    t;        ///< Uptime() of the last write
};
static Source s_src[32];
static int s_nsrc = 0;
static const double kHold = 2.0;     // a source not rewritten for this long is treated as stopped
static uintptr_t s_callers[32];      // distinct callers already logged
static int s_ncallers = 0;

/**
 * @brief True when @p c lies in a loader that fills rumble definitions.
 *
 * The setters are also used to fill rumble definitions (loaded tables, save games). Those
 * structs never drive the motors, so writes from the loaders are not sources.
 */
static bool IsLoader(uintptr_t c)
{
    using namespace game::addr;
    return (c >= RumbleLoaderABegin && c < RumbleLoaderAEnd) || (c >= RumbleLoaderBBegin && c < RumbleLoaderBEnd);
}

/** @brief Records a write to the vibration struct @p vib made from @p caller. */
static void Touch(void* vib, uintptr_t caller)
{
    bool known = false;
    for (int i = 0; i < s_ncallers; i++) if (s_callers[i] == caller) { known = true; break; }
    if (!known && s_ncallers < 32) {
        s_callers[s_ncallers++] = caller;
        Log("rumble: motor set from 0x%06X (struct %p, now %u/%u)%s", (unsigned)caller, vib,
            ((WORD*)vib)[0], ((WORD*)vib)[1], IsLoader(caller) ? " - loader, ignored" : "");
    }
    if (IsLoader(caller)) return;
    double now = Uptime();
    for (int i = 0; i < s_nsrc; i++)
        if (s_src[i].vib == vib) { s_src[i].t = now; s_src[i].caller = caller; return; }
    int slot = -1;
    for (int i = 0; i < s_nsrc && slot < 0; i++) if (now - s_src[i].t > kHold) slot = i;
    if (slot < 0) slot = s_nsrc < 32 ? s_nsrc++ : 0;
    s_src[slot] = { vib, caller, now };
}

/** @brief Right-motor setter hook. */
static void __fastcall hk_SetRight(void* vib, void*, DWORD v)
{
    o_SetRight(vib, v);
    Touch(vib, (uintptr_t)_ReturnAddress());
}

/** @brief Left-motor setter hook. */
static void __fastcall hk_SetLeft(void* vib, void*, DWORD v)
{
    o_SetLeft(vib, v);
    Touch(vib, (uintptr_t)_ReturnAddress());
}

// ---- analogue lean ---------------------------------------------------------------------------
// LeanUpdate sets the lean target from the lean keys (right - left: -1, 0 or 1) into the smoother
// at player+0x220 (target at smoother+0x18) and steps it with the call at LeanSmoothCall. That
// call is redirected so the target is the stick's tilt while the pad is in lean mode.
static const uintptr_t kLeanCall = game::addr::LeanSmoothCall;
static const uintptr_t kSmoother = game::addr::Smoother;
typedef float(__thiscall* Smooth_t)(void*, float);

/** @brief Replacement for the smoother call in the lean routine; sets the target from the stick, then calls the smoother. */
static float __fastcall hk_LeanSmooth(void* sm, void*, float dt)
{
    float a = Pad_LeanAmount();
    float* f = (float*)sm;
    if (a == a && f[6] != 0.0f) {         // lean mode, and the game sees a lean key (not NaN)
        f[6] = a;                          // smoother target
        *(float*)((uint8_t*)sm - 0x220 + 0x2B0) = a;
    }
    g_padGame.lean = f[5];
    return ((Smooth_t)kSmoother)(sm, dt);
}

/** @brief Per frame: sends the strongest recent rumble values to the pad. */
void PadGame_Frame()
{
    if (!o_SetLeft) return;
    double now = Uptime();
    WORD l = 0, r = 0;
    for (int i = 0; i < s_nsrc; i++) {
        if (now - s_src[i].t > kHold) continue;
        const WORD* w = (const WORD*)s_src[i].vib;
        if (IsBadReadPtr(w, 4)) { s_src[i].t = 0; continue; }
        if (w[0] > l) l = w[0];
        if (w[1] > r) r = w[1];
    }
    g_padGame.motorL = l;
    g_padGame.motorR = r;
    Pad_SetMotors(l, r);
}

/** @brief Installs the speed, rumble and lean hooks; each is skipped if its bytes differ. */
void PadGame_InstallCodeHooks()
{
    using namespace game::addr;
    if (CheckBytes(PlayerSpeed, kSpeed, sizeof kSpeed)) {
        o_Speed = (Speed_t)Detour(PlayerSpeed, sizeof kSpeed, (void*)&hk_Speed);
        g_padGame.speedHook = o_Speed != nullptr;
    }
    if (CheckBytes(RumbleSetRight, kSetMotor, sizeof kSetMotor) && CheckBytes(RumbleSetLeft, kSetMotor, sizeof kSetMotor)) {
        o_SetRight = (SetMotor_t)Detour(RumbleSetRight, sizeof kSetMotor, (void*)&hk_SetRight);
        o_SetLeft  = (SetMotor_t)Detour(RumbleSetLeft, sizeof kSetMotor, (void*)&hk_SetLeft);
        g_padGame.rumbleHook = o_SetRight && o_SetLeft;
    }
    const uint8_t call[5] = { 0xE8, 0xA6, 0x8C, 0x0D, 0x00 };   // call Smoother
    if (CheckBytes(kLeanCall, call, sizeof call)) {
        int32_t rel = (int32_t)((uintptr_t)&hk_LeanSmooth - (kLeanCall + 5));
        g_padGame.leanHook = WriteBytes(kLeanCall + 1, &rel, 4);
    }
    Log("gamepad: analogue movement hook %s, rumble hooks %s, analogue lean %s",
        g_padGame.speedHook ? "ok" : "FAILED (bytes differ)", g_padGame.rumbleHook ? "ok" : "FAILED (bytes differ)",
        g_padGame.leanHook ? "ok" : "FAILED (bytes differ)");
}
