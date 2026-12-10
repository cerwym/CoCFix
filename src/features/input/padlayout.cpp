/**
 * @file padlayout.cpp
 * @brief Controller layout presets taken from the Xbox version.
 *
 * The PC build still contains the Xbox CONTROLLERSETUP menu, which stores a layout choice
 * (Cthulhu/Alternate Type 1/2) in the layout singleton, but nothing opens it or reads the value.
 * The "Advanced Options" entry of CONTROLLEROPTIONSWIN32 is redirected to CONTROLLERSETUP and
 * renamed "Controller Layout".
 *
 * Meaning of the values, from the Xbox executable:
 *  - 1, 3 ("Alternate"): left stick X turns, right stick X strafes.
 *  - 0, 2 ("Cthulhu"): left stick X strafes, right stick X turns.
 *  - 0, 1 ("Type 1"): LT aims, X jumps.
 *  - 2, 3 ("Type 2"): LT jumps, X aims.
 *
 * The stick part is applied live in Pad_Poll. The button part rewrites the X and LT slots of the
 * pad mapping when the choice changes.
 */
#include "platform/common.h"
#include "game/addresses.h"
#include "game/gametext.h"

static bool s_menuLinked = false;
static int  s_seen = -1;                  ///< last layout value seen in the game's singleton
/** @brief GetTickCount() when the layout screen last asked GetText for its names. */
volatile DWORD g_layoutScreenSeen = 0;

/** @brief Display name of layout @p v (0..3), or "?" when out of range. */
const char* PadLayout_Name(int v)
{
    static const char* const n[4] = { "Cthulhu Type 1", "Alternate Type 1", "Cthulhu Type 2", "Alternate Type 2" };
    return v >= 0 && v < 4 ? n[v] : "?";
}

/** @brief Points the Controller Options "Advanced Options" entry at the layout screen. */
void PadLayout_InstallCodeHooks()
{
    GameText_Register(kTextControllerLayout, "Controller Layout");
    // CONTROLLEROPTIONSWIN32: push 0xF61 (Advanced Options text id) / push "CONTROLLERSETUPADVANCED"
    static const uint8_t kText[] = { 0x68, 0x61, 0x0F, 0x00, 0x00 };
    static const uint8_t kLink[] = { 0x68, 0x80, 0xC0, 0x62, 0x00 };
    static const uint8_t kName[] = "CONTROLLERSETUP";
    using namespace game::addr;
    if (CheckBytes(ControllerOptionsTextPush, kText, sizeof kText) &&
        CheckBytes(ControllerOptionsLinkPush, kLink, sizeof kLink) &&
        CheckBytes(ControllerSetupName, kName, sizeof kName)) {
        uint32_t id = kTextControllerLayout, name = ControllerSetupName;
        s_menuLinked = WriteBytes(ControllerOptionsTextPush + 1, &id, 4) &&
                       WriteBytes(ControllerOptionsLinkPush + 1, &name, 4);
    }
    Log("pad: Xbox controller layout screen %s", s_menuLinked ? "linked from Controller Options" : "NOT linked (bytes differ)");
}

/** @brief Applies the button part of layout @p v to the pad mapping. */
static void ApplyButtons(int v)
{
    bool type2 = v >= 2;
    g_cfg.padMap[2] = type2 ? "~@AIM" : "@JUMP";   // X
    g_cfg.padMap[6] = type2 ? "@JUMP" : "@AIM";    // LT
}

/** @brief Per frame: keeps the game's layout value and the configured one in step. */
void PadLayout_Tick()
{
    if (!s_menuLinked || !(*(volatile uint8_t*)game::addr::ControllerLayoutFlags & 1)) return;   // bit 0: singleton constructed
    volatile int* p = (volatile int*)game::addr::ControllerLayoutValue;
    if (s_seen < 0) { *p = g_cfg.padLayout; s_seen = g_cfg.padLayout; return; }
    int v = *p;
    if (v == s_seen) return;
    // The game resets the value when it loads its options. Only a change made while the layout
    // screen is showing (it asks GetText for the layout names) comes from the player.
    if (v < 0 || v > 3 || GetTickCount() - g_layoutScreenSeen > 500) { *p = g_cfg.padLayout; s_seen = g_cfg.padLayout; return; }
    s_seen = v;
    g_cfg.padLayout = v;
    ApplyButtons(v);
    ConfigSave();
    Log("pad: controller layout -> %s (X = %s, LT = %s, sticks %s)", PadLayout_Name(v), g_cfg.padMap[2].c_str(),
        g_cfg.padMap[6].c_str(), (v & 1) ? "move/turn + strafe/look" : "move/strafe + turn/look");
}

/** @brief Selects layout @p v from the panel, as if chosen in the game's menu. */
void PadLayout_Set(int v)
{
    if (v < 0 || v > 3) return;
    g_cfg.padLayout = v;
    ApplyButtons(v);
    if (s_seen >= 0) { *(volatile int*)game::addr::ControllerLayoutValue = v; s_seen = v; }
    ConfigSave();
}
