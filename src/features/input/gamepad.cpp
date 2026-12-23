/**
 * @file gamepad.cpp
 * @brief XInput gamepad support, implemented as synthetic keyboard and mouse input.
 *
 * The PC build only creates keyboard and mouse devices, so the pad drives those: buttons and the
 * left stick hold keys or mouse buttons, the right stick produces mouse motion. The result is
 * fed through the DirectInput hooks, so the game's own key bindings decide what each key does.
 * Any controller exposed as XInput works, including Steam Input devices.
 */
#include "platform/common.h"
#include "features/input/padscan.h"
#include "game/addresses.h"
#include <cmath>
#include <cstring>

/** @brief Display names of the pad mapping slots, in Config::padMap order. */
const char* const kPadSlotNames[Config::kPadSlots] = {
    "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Back", "Start", "LS click", "RS click",
    "D-pad up", "D-pad down", "D-pad left", "D-pad right",
    "Stick up", "Stick down", "Stick left", "Stick right", "Stick full tilt",
};

// ---- key names -----------------------------------------------------------------------
/** @brief Key name and code: DIK scan code, 0x100+n mouse button, 0x200/0x201 wheel up/down. */
struct KeyName { const char* n; int c; };
static const KeyName kKeys[] = {
    {"ESCAPE",0x01},{"1",0x02},{"2",0x03},{"3",0x04},{"4",0x05},{"5",0x06},{"6",0x07},{"7",0x08},{"8",0x09},
    {"9",0x0A},{"0",0x0B},{"MINUS",0x0C},{"EQUALS",0x0D},{"BACK",0x0E},{"TAB",0x0F},{"Q",0x10},{"W",0x11},
    {"E",0x12},{"R",0x13},{"T",0x14},{"Y",0x15},{"U",0x16},{"I",0x17},{"O",0x18},{"P",0x19},{"LBRACKET",0x1A},
    {"RBRACKET",0x1B},{"RETURN",0x1C},{"LCONTROL",0x1D},{"A",0x1E},{"S",0x1F},{"D",0x20},{"F",0x21},{"G",0x22},
    {"H",0x23},{"J",0x24},{"K",0x25},{"L",0x26},{"SEMICOLON",0x27},{"APOSTROPHE",0x28},{"GRAVE",0x29},
    {"LSHIFT",0x2A},{"BACKSLASH",0x2B},{"Z",0x2C},{"X",0x2D},{"C",0x2E},{"V",0x2F},{"B",0x30},{"N",0x31},
    {"M",0x32},{"COMMA",0x33},{"PERIOD",0x34},{"SLASH",0x35},{"RSHIFT",0x36},{"MULTIPLY",0x37},{"LMENU",0x38},
    {"SPACE",0x39},{"CAPITAL",0x3A},{"F1",0x3B},{"F2",0x3C},{"F3",0x3D},{"F4",0x3E},{"F5",0x3F},{"F6",0x40},
    {"F7",0x41},{"F8",0x42},{"F9",0x43},{"F10",0x44},{"NUMPAD7",0x47},{"NUMPAD8",0x48},{"NUMPAD9",0x49},
    {"SUBTRACT",0x4A},{"NUMPAD4",0x4B},{"NUMPAD5",0x4C},{"NUMPAD6",0x4D},{"ADD",0x4E},{"NUMPAD1",0x4F},
    {"NUMPAD2",0x50},{"NUMPAD3",0x51},{"NUMPAD0",0x52},{"F11",0x57},{"F12",0x58},{"NUMPADENTER",0x9C},
    {"RCONTROL",0x9D},{"RMENU",0xB8},{"HOME",0xC7},{"UP",0xC8},{"PRIOR",0xC9},{"LEFT",0xCB},{"RIGHT",0xCD},
    {"END",0xCF},{"DOWN",0xD0},{"NEXT",0xD1},{"INSERT",0xD2},{"DELETE",0xD3},
    {"MOUSE1",0x100},{"MOUSE2",0x101},{"MOUSE3",0x102},{"MOUSE4",0x103},{"WHEELUP",0x200},{"WHEELDOWN",0x201},
    // friendly aliases
    {"ENTER",0x1C},{"ESC",0x01},{"CTRL",0x1D},{"SHIFT",0x2A},{"ALT",0x38},{"PAGEUP",0xC9},{"PAGEDOWN",0xD1},
};

/** @brief Key code for a name such as "SPACE", "DIK_F1" or "0x39"; 0 if unknown. */
int KeyNameToCode(const char* name)
{
    if (!name || !*name) return 0;
    if (!_strnicmp(name, "DIK_", 4)) name += 4;
    for (auto& k : kKeys) if (!_stricmp(k.n, name)) return k.c;
    if (!_strnicmp(name, "0x", 2)) { int v = (int)strtol(name, nullptr, 16); if (v > 0 && v < 0x104) return v; }
    return 0;
}

/** @brief First table name for @p code, or "" if none. */
const char* KeyCodeToName(int code)
{
    for (auto& k : kKeys) if (k.c == code) return k.n;
    return "";
}

// ---- XInput --------------------------------------------------------------------------
/** @brief Layout of XINPUT_STATE. */
struct XState { DWORD packet; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };
typedef DWORD(WINAPI* XGetState_t)(DWORD, XState*);
/** @brief Layout of XINPUT_VIBRATION. */
struct XVib { WORD left, right; };
typedef DWORD(WINAPI* XSetState_t)(DWORD, XVib*);
static XGetState_t s_xget = nullptr;
static XSetState_t s_xset = nullptr;
static const char* s_api = "none";
static bool s_loaded = false;
static int  s_index = -1;
static PadScan s_scan;

static SRWLOCK s_lock = SRWLOCK_INIT;
static PadInfo s_info = {};
static bool s_virtual = false;
static XState s_vstate = {};
static double s_lastLook = 0;
static float s_accX = 0, s_accY = 0;

/** @brief Loads the newest available XInput DLL and resolves its entry points. */
static void LoadXInput()
{
    s_loaded = true;
    const wchar_t* dlls[] = { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" };
    for (auto d : dlls) {
        if (HMODULE m = LoadLibraryW(d)) {
            s_xget = (XGetState_t)GetProcAddress(m, "XInputGetState");
            s_xset = (XSetState_t)GetProcAddress(m, "XInputSetState");
            if (s_xget) {
                static char name[32];
                WideCharToMultiByte(CP_ACP, 0, d, -1, name, sizeof name, nullptr, nullptr);
                s_api = name;
                char path[MAX_PATH] = "";
                GetModuleFileNameA(m, path, MAX_PATH);
                Log("gamepad: using %s (%s)", name, path);
                return;
            }
        }
    }
    Log("gamepad: no XInput DLL found");
}

static void LoadCurve();

/** @brief Reads the current pad state (virtual pad if enabled), scanning for a controller when none is bound. */
static bool ReadPad(XState& st)
{
    if (s_virtual) { st = s_vstate; s_info.index = -1; return true; }
    if (!s_loaded) { LoadXInput(); LoadCurve(); }
    if (!s_xget) return false;
    if (s_index >= 0 && s_xget(s_index, &st) == ERROR_SUCCESS) return true;
    // Scanning disconnected slots is slow on some systems; do it at most twice a second.
    DWORD now = GetTickCount();
    if (s_index >= 0) { Log("gamepad: controller %d disconnected", s_index); s_index = -1; }
    if (!s_scan.Due(now)) return false;
    // Log the result of each slot whenever it changes, so a pad that Windows sees but XInput does not is diagnosable.
    static DWORD s_lastErr[4] = { 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF };
    for (int i = 0; i < 4; i++) {
        DWORD r = s_xget(i, &st);
        if (r == ERROR_SUCCESS) {
            s_index = i;
            Log("gamepad: controller %d connected", i);
            return true;
        }
        if (r != s_lastErr[i]) {
            s_lastErr[i] = r;
            Log("gamepad: %s slot %d: XInputGetState returned %lu%s", s_api, i, r,
                r == ERROR_DEVICE_NOT_CONNECTED ? " (device not connected)" : "");
        }
    }
    return false;
}

// ---- Xbox stick curve ----------------------------------------------------------------------
// IoTables\LeftStickForward.iot: uint32 count, float xmin, float xmax, then count floats. Maps
// stick deflection 0..32768 to forward speed 0..32768, with its own dead band at the start.
static float s_curve[1024];
static int   s_curveN = 0;
static float s_curveMax = 32768.0f;

/** @brief Loads the stick curve file from the game root; the response stays linear if it is missing. */
static void LoadCurve()
{
    char path[MAX_PATH];
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (char* p = strrchr(path, '\\')) *p = 0;              // ...\Engine
    if (char* p = strrchr(path, '\\')) *p = 0;              // game root
    strcat_s(path, "\\IoTables\\LeftStickForward.iot");
    FILE* f = nullptr;
    if (fopen_s(&f, path, "rb") || !f) { Log("gamepad: %s not found, linear stick response", path); return; }
    uint32_t n = 0; float x0 = 0, x1 = 0;
    if (fread(&n, 4, 1, f) == 1 && fread(&x0, 4, 1, f) == 1 && fread(&x1, 4, 1, f) == 1 &&
        n >= 2 && n <= 1024 && x1 > x0 && fread(s_curve, 4, n, f) == n) {
        s_curveN = (int)n;
        s_curveMax = x1;
        g_padGame.curveLoaded = true;
        Log("gamepad: stick curve LeftStickForward.iot (%u points, 50%% tilt -> %.0f%% speed)", n,
            100.0f * s_curve[n / 2] / x1);
    }
    fclose(f);
}

/** @brief Maps stick deflection 0..1 to speed 0..1 through the curve (identity if not loaded). */
static float StickCurve(float m)
{
    if (s_curveN < 2) return m;
    float x = fminf(fmaxf(m, 0.0f), 1.0f) * (s_curveN - 1);
    int i = (int)x;
    if (i >= s_curveN - 1) return s_curve[s_curveN - 1] / s_curveMax;
    float t = x - i;
    return (s_curve[i] * (1 - t) + s_curve[i + 1] * t) / s_curveMax;
}

static volatile float s_moveScale = -1.0f;
static volatile LONG  s_motors = 0;        // left | right << 16, from the rumble mixer
static LONG  s_sentMotors = -1;
static volatile float s_lean = NAN;
/** @brief Speed factor for the game's speed getter, or a negative value when not in use. */
float Pad_MoveScale() { return s_moveScale; }
/** @brief Lean target -1..1 while in lean mode, NaN otherwise. */
float Pad_LeanAmount() { return s_lean; }
/** @brief Sets the motor speeds that Pad_Poll sends to the controller. */
void  Pad_SetMotors(WORD l, WORD r) { InterlockedExchange(&s_motors, (LONG)(l | ((DWORD)r << 16))); }

/** @brief Normalises a raw stick axis to -1..1. */
static float Axis(SHORT v) { return v < 0 ? v / 32768.0f : v / 32767.0f; }

/** @brief Radial dead zone, rescaled so output starts at 0 at the edge of the dead zone. */
static void Stick(float x, float y, float dz, float* ox, float* oy)
{
    float m = sqrtf(x * x + y * y);
    if (m <= dz) { *ox = *oy = 0; return; }
    float s = (fminf(m, 1.0f) - dz) / (1.0f - dz) / m;
    *ox = x * s;
    *oy = y * s;
}

/** @brief Replaces the physical pad with fixed values (development aid). */
void Pad_SetVirtual(bool on, WORD buttons, float lx, float ly, float rx, float ry, float lt, float rt)
{
    AcquireSRWLockExclusive(&s_lock);
    s_virtual = on;
    auto ax = [](float f) { f = fmaxf(-1.0f, fminf(1.0f, f)); return (SHORT)(f * 32767.0f); };
    s_vstate.buttons = buttons;
    s_vstate.lx = ax(lx); s_vstate.ly = ax(ly); s_vstate.rx = ax(rx); s_vstate.ry = ax(ry);
    s_vstate.lt = (BYTE)(fmaxf(0, fminf(1, lt)) * 255); s_vstate.rt = (BYTE)(fmaxf(0, fminf(1, rt)) * 255);
    ReleaseSRWLockExclusive(&s_lock);
    Log("gamepad: virtual pad %s (buttons 0x%04X, L %.2f %.2f, R %.2f %.2f, T %.2f %.2f)",
        on ? "on" : "off", buttons, lx, ly, rx, ry, lt, rt);
}

/** @brief Thread-safe copy of the latest pad state for the panel. */
PadInfo Pad_GetInfo()
{
    AcquireSRWLockShared(&s_lock);
    PadInfo i = s_info;
    ReleaseSRWLockShared(&s_lock);
    return i;
}

// ---- game actions -------------------------------------------------------------------------
// A slot can name a game action ("@USE") instead of a key. It is resolved on every poll through
// the game's live binding table (KeyBindings: 29 entries of 17 bytes: index, keyboard flag, code,
// trigger flags, GIMSG id), so the pad follows the keys set in Options > Controls.
// Mouse codes in that table: 4/5 wheel up/down, 6.. buttons. Weapon cycling (WeaponCycle) is
// hard-wired to the mouse wheel, so PREVWEAPON/NEXTWEAPON map to wheel steps.
/** @brief A game action: name, GIMSG id used in the binding table, and a fixed key code (0 = look it up). */
struct Action { const char* n; uint32_t msg; int fixed; };
static const int kLeanModeCode = 0x300;   // pseudo key code for the lean modifier
static const Action kActions[] = {
    {"FORWARD", 0x190, 0}, {"BACKWARD", 0x191, 0}, {"STRAFELEFT", 0x192, 0}, {"STRAFERIGHT", 0x193, 0},
    {"USE", 0x1A2, 0}, {"CROUCH", 0x19A, 0}, {"JUMP", 0x198, 0}, {"AIM", 0x19B, 0}, {"FIRE", 0x19D, 0},
    {"RELOAD", 0x1A8, 0}, {"INVENTORY", 0x24A, 0}, {"QUICKHEAL", 0x249, 0}, {"SKIP", 0x236, 0},
    {"SNEAK", 0x254, 0}, {"LEANLEFT", 0x1A0, 0}, {"LEANRIGHT", 0x1A1, 0}, {"LOOKSTRAFE", 0x253, 0},
    {"HIDEWEAPON", 0x25D, 0},
    {"WEAPON1", 0x258, 0}, {"WEAPON2", 0x259, 0}, {"WEAPON3", 0x257, 0}, {"WEAPON4", 0x255, 0},
    {"WEAPON5", 0x256, 0}, {"WEAPON6", 0x25B, 0}, {"WEAPON7", 0x25A, 0}, {"WEAPON8", 0x25C, 0},
    {"PREVWEAPON", 0x1AB, 0x200}, {"NEXTWEAPON", 0x1AC, 0x201},
    // Xbox lean modifier (GIMSG_PLAYERLEANMODIFIER). The PC build ignores the message and never
    // reads LockingLeanMode, so the mode is implemented here (see Pad_Poll).
    {"LEANMODE", 0x1A9, kLeanModeCode},
};

#pragma pack(push, 1)
/** @brief One entry of the game's key-binding table. */
struct GameBind { uint32_t index; uint8_t keyboard; uint32_t code; uint32_t flags; uint32_t msg; };
#pragma pack(pop)
static_assert(sizeof(GameBind) == 17, "binding entry");

/** @brief Looks up an action by name (case-insensitive). */
static const Action* FindAction(const char* name)
{
    for (auto& a : kActions) if (!_stricmp(a.n, name)) return &a;
    return nullptr;
}

/** @brief Key code (DIK, 0x100+n mouse button, 0x200/0x201 wheel) the game binds to an action; 0 if none. */
static int ActionCode(const Action* a)
{
    if (a->fixed) return a->fixed;
    auto t = (const GameBind*)game::addr::KeyBindings;
    if (IsBadReadPtr(t, sizeof(GameBind) * 29) || t[0].msg != 0x190) return 0;   // table not set up
    for (int i = 0; i < 29; i++) {
        if (t[i].msg != a->msg || (t[i].flags & 0x4000)) continue;   // 0x4000 = release binding
        if (t[i].keyboard) return t[i].code > 0 && t[i].code < 256 ? (int)t[i].code : 0;
        if (t[i].code == 4) return 0x200;
        if (t[i].code == 5) return 0x201;
        if (t[i].code >= 6 && t[i].code < 10) return 0x100 + (int)(t[i].code - 6);
        return 0;
    }
    return 0;
}

/** @brief Name of the key bound to a game action ("" if unbound or unknown). */
const char* Pad_ActionKeyName(const char* action)
{
    const Action* a = FindAction(action);
    if (a && a->fixed == kLeanModeCode) return "lean mode";
    return a ? KeyCodeToName(ActionCode(a)) : "";
}

/** @brief Key code for one token: "@ACTION" or a key name. */
static int TokenCode(const std::string& one)
{
    if (!one.empty() && one[0] == '@') {
        const Action* a = FindAction(one.c_str() + 1);
        return a ? ActionCode(a) : 0;
    }
    return KeyNameToCode(one.c_str());
}

/**
 * @brief Presses the keys named by a slot string into @p out.
 *
 * The string may join several keys or actions with '+', e.g. "@USE+RETURN". A leading '~'
 * (toggle) is skipped here; see Slot.
 */
static void Press(PadOutput& out, const std::string& names)
{
    size_t s = names.size() && names[0] == '~' ? 1 : 0;
    while (s <= names.size()) {
        size_t e = names.find('+', s);
        if (e == std::string::npos) e = names.size();
        int c = TokenCode(names.substr(s, e - s));
        if (c == kLeanModeCode) out.leanMode = true;
        else if (c == 0x200) out.wheelUp = true;
        else if (c == 0x201) out.wheelDown = true;
        else if (c >= 0x100) out.buttons[(c - 0x100) & 3] = true;
        else if (c > 0) out.keys[c] = true;
        s = e + 1;
    }
}

static bool s_slotDown[Config::kPadSlots], s_latched[Config::kPadSlots];

/** @brief Applies slot @p i's mapping for this frame. A leading '~' makes it a toggle (press once to hold, again to release). */
static void Slot(PadOutput& out, int i, bool down)
{
    const std::string& m = g_cfg.padMap[i];
    if (!m.empty() && m[0] == '~') {
        if (down && !s_slotDown[i]) s_latched[i] = !s_latched[i];
        s_slotDown[i] = down;
        if (s_latched[i]) Press(out, m);
        return;
    }
    s_slotDown[i] = down;
    s_latched[i] = false;
    if (down) Press(out, m);
}

/** @brief True when every '+'-joined name in @p names is a known key or action. */
bool KeyComboValid(const char* names)
{
    std::string n(names);
    size_t s = n.size() && n[0] == '~' ? 1 : 0;
    while (s <= n.size()) {
        size_t e = n.find('+', s);
        if (e == std::string::npos) e = n.size();
        std::string one = n.substr(s, e - s);
        bool ok = !one.empty() && one[0] == '@' ? FindAction(one.c_str() + 1) != nullptr : KeyNameToCode(one.c_str()) != 0;
        if (!ok) return false;
        s = e + 1;
    }
    return true;
}

/** @brief Polls the pad and fills @p out with the keys, mouse buttons, wheel steps and mouse motion for this frame. */
void Pad_Poll(PadOutput& out)
{
    memset(&out, 0, sizeof out);
    if (!g_cfg.padEnabled) return;
    AcquireSRWLockExclusive(&s_lock);
    XState st = {};
    bool ok = ReadPad(st);
    double now = Uptime();
    double dt = s_lastLook > 0 ? now - s_lastLook : 0;
    s_lastLook = now;
    if (dt > 0.1) dt = 0.1;

    s_info.connected = ok;
    s_info.index = s_virtual ? -1 : s_index;
    s_info.api = s_virtual ? "virtual (dev)" : s_api;
    if (!ok) { s_info.buttons = 0; s_moveScale = -1.0f; s_lean = NAN; s_sentMotors = -1; ReleaseSRWLockExclusive(&s_lock); return; }

    // Vibration: the rumble the game asked for this frame (see padgame.cpp).
    LONG mot = s_motors;
    if (!g_cfg.rumble || g_cfg.rumbleStrength <= 0) mot = 0;
    if (mot != s_sentMotors && s_xset && !s_virtual && s_index >= 0) {
        XVib v;
        v.left  = (WORD)fminf(65535.0f, (mot & 0xFFFF) * g_cfg.rumbleStrength);
        v.right = (WORD)fminf(65535.0f, ((DWORD)mot >> 16) * g_cfg.rumbleStrength);
        s_xset(s_index, &v);
        s_sentMotors = mot;
    }

    float lx, ly, rx, ry;
    Stick(Axis(st.lx), Axis(st.ly), g_cfg.padDeadzone, &lx, &ly);
    Stick(Axis(st.rx), Axis(st.ry), g_cfg.padDeadzone, &rx, &ry);
    if (g_cfg.padLayout & 1) { float t = lx; lx = rx; rx = t; }   // Xbox "Alternate": left stick turns, right strafes
    float lt = st.lt / 255.0f, rt = st.rt / 255.0f;
    s_info.lx = lx; s_info.ly = ly; s_info.rx = rx; s_info.ry = ry;
    s_info.lt = lt; s_info.rt = rt; s_info.buttons = st.buttons;

    if (st.buttons || lt >= g_cfg.triggerPoint || rt >= g_cfg.triggerPoint || lx || ly || rx || ry) Input_Note(DEV_PAD);
    static const WORD bits[12] = { 0x1000, 0x2000, 0x4000, 0x8000, 0x0100, 0x0200, 0, 0, 0x0020, 0x0010, 0x0040, 0x0080 };
    for (int i = 0; i < 12; i++) if (bits[i]) Slot(out, i, (st.buttons & bits[i]) != 0);
    // B goes back (Escape) while a menu shows "Back" with the B glyph, or answers "No" in a dialog. Only a press that starts
    // there counts, so a B held for crouching does not back out of a menu that opens meanwhile.
    static bool s_bPrev = false, s_bBack = false;
    const bool bDown = (st.buttons & 0x2000) != 0;
    s_bBack = bDown && (s_bBack || (!s_bPrev && (GlyphText_BackShown() || MenuDialog_CanBack())));
    s_bPrev = bDown;
    if (s_bBack) out.keys[0x01] = true;
    Slot(out, 6, lt >= g_cfg.triggerPoint);
    Slot(out, 7, rt >= g_cfg.triggerPoint);
    Slot(out, 12, (st.buttons & 0x0001) != 0);
    Slot(out, 13, (st.buttons & 0x0002) != 0);
    Slot(out, 14, (st.buttons & 0x0004) != 0);
    Slot(out, 15, (st.buttons & 0x0008) != 0);
    // Left stick -> movement keys for the direction (8 sectors), plus an analogue walking speed:
    // the speed getter is scaled by the deflection through the Xbox curve (padgame.cpp). Full
    // tilt also presses the run key.
    float lm = sqrtf(lx * lx + ly * ly);
    float raw = fminf(1.0f, sqrtf(Axis(st.lx) * Axis(st.lx) + Axis(st.ly) * Axis(st.ly)));
    float speed = g_cfg.analogMove ? StickCurve(raw) : 1.0f;
    // Lean mode (Xbox lean modifier): sideways tilt leans instead of strafing; forward and back
    // still walk. The lean keys tell the game the player is leaning; the tilt becomes the lean
    // target through the smoother hook (padgame.cpp).
    float side = 0.0f;
    if (out.leanMode) { side = lx; lx = 0.0f; lm = fabsf(ly); }
    if (side < -0.05f) Press(out, "@LEANLEFT");
    if (side >  0.05f) Press(out, "@LEANRIGHT");
    s_lean = out.leanMode ? fmaxf(-1.0f, fminf(1.0f, side)) : NAN;
    if (lm > 0 && speed > 0.02f) {
        const float th = 0.38f;            // sin(22.5 deg): 8 equal sectors
        Slot(out, 16, ly / lm >  th);
        Slot(out, 17, ly / lm < -th);
        Slot(out, 18, lx / lm < -th);
        Slot(out, 19, lx / lm >  th);
        Slot(out, 20, !out.leanMode && lm > 0.92f);
        s_moveScale = g_cfg.analogMove ? fmaxf(out.leanMode ? StickCurve(fabsf(Axis(st.ly))) : speed, 0.15f) : -1.0f;
    } else {
        for (int i = 16; i <= 20; i++) Slot(out, i, false);
        s_moveScale = -1.0f;
    }

    // Right stick -> mouse motion, with the fraction carried over so slow turns stay smooth.
    float mag = sqrtf(rx * rx + ry * ry);
    if (mag > 0) {
        float k = powf(fminf(mag, 1.0f), g_cfg.lookCurve) / mag;
        const float base = 1100.0f;   // mouse counts per second at full tilt, LookSpeed 1.0
        s_accX += (float)(rx * k * base * g_cfg.lookSpeed * dt);
        s_accY += (float)(-ry * k * base * g_cfg.lookSpeed * dt * (g_cfg.invertY ? -1 : 1));
    }
    out.dx = truncf(s_accX); s_accX -= out.dx;
    out.dy = truncf(s_accY); s_accY -= out.dy;
    ReleaseSRWLockExclusive(&s_lock);
}
