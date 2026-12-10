/**
 * @file lighting_menu.cpp
 * @brief Adds a Lighting (PC / Xbox / Custom) choice row to the Video Options menu.
 *
 * The call to the menu finisher is redirected so the row is created before the Back entry, and the
 * menu's open function is hooked through its vtable to keep the chart widgets clear of the extra row.
 */
#include "platform/common.h"
#include "game/addresses.h"
#include "game/gametext.h"
#include "game/native_menu_layout.h"
#include "features/lighting/lighting_manager.h"
#include "features/lighting/lighting_menu.h"

namespace lighting {
namespace {
/// Text ids registered for the row and its choices (outside the game's own id range).
constexpr int kLighting = 0x7F02, kPc = 0x7F03, kXbox = 0x7F04, kCustom = 0x7F05;
constexpr int kRowTextIdOffset = 0x13C;    ///< menu row field holding its text id
constexpr int kChartGroupOffset = 0x8C0;   ///< Video Options menu field: chart group widget
constexpr int kCaptionOffset = 0x8CC;      ///< Video Options menu field: chart caption widget
int s_value = 1, s_lastValue = 1;          ///< bound row value and the last value applied
bool s_linked = false;                     ///< row installed

using Create = void* (__thiscall*)(void*, const char*);
using SetInt = void (__thiscall*)(void*, int);
using Bind = void (__thiscall*)(void*, int*);
using Layout = void (__thiscall*)(void*, int, int, int);
using Finish = void (__thiscall*)(void*);
using OnOpen = void (__thiscall*)(void*, unsigned);
OnOpen s_openVideo = nullptr;   ///< original open function from the vtable
float s_footerShift = 0;        ///< vertical shift applied to the chart widgets

/**
 * @brief Replacement for the Video Options open function.
 *
 * Each activation creates a chart group and a caption at fixed normalised positions. Both are
 * moved by the footer shift so the chart keeps its layout relative to the extra row.
 */
void __fastcall OpenVideoOptions(void* menu, void*, unsigned inGame)
{
    s_openVideo(menu, inGame);
    auto moveWidget = [menu](int offset, float x, float y) {
        void* widget = *reinterpret_cast<void**>(static_cast<char*>(menu) + offset);
        if (widget) {
            using SetPos = void (__thiscall*)(void*, float, float);
            auto vtable = *reinterpret_cast<void***>(widget);
            reinterpret_cast<SetPos>(vtable[1])(widget, x, y + s_footerShift);
        }
    };
    moveWidget(kChartGroupOffset, .30f, .50f);
    moveWidget(kCaptionOffset, .15f, .75f);
}

/**
 * @brief Replacement for the Video Options finisher.
 *
 * ECX holds the menu built by VideoOptionsBuilder. The row is added before the original finisher
 * appends Back.
 */
void __fastcall FinishVideoOptions(void* menu, void*)
{
    s_footerShift = 0;
    auto* item = native_menu::CanGrow(menu, 1, .90f)
        ? reinterpret_cast<Create>(game::addr::MenuCreateItem)(menu, "TEXTOPTIONENUM") : nullptr;
    if (item) {
        reinterpret_cast<SetInt>(game::addr::MenuItemSetTextId)(item, kLighting);
        const auto addChoice = reinterpret_cast<SetInt>(game::addr::MenuItemAddChoice);
        addChoice(item, kPc);
        addChoice(item, kXbox);
        addChoice(item, kCustom);
        s_value = s_lastValue = static_cast<int>(LightingManager::Get().GetMode());
        reinterpret_cast<Bind>(game::addr::MenuItemBind)(item, &s_value);
        reinterpret_cast<Layout>(game::addr::MenuItemSetLayout)(item, -1, -2, -2);
        s_footerShift = native_menu::GrowForExtraRows(menu, 1, .90f);
    }
    reinterpret_cast<Finish>(game::addr::MenuFinish)(menu);
}

/**
 * @brief Refreshes the visible row label after the mode was changed elsewhere.
 *
 * The native row only rereads its binding on activation (MenuItemActivate). The row is looked up
 * in the live menu list each time instead of keeping a pointer past its lifetime.
 */
void RefreshVisibleChoice()
{
    auto* menu = *reinterpret_cast<char**>(game::addr::MenuCurrentA);
    if (!menu) menu = *reinterpret_cast<char**>(game::addr::MenuCurrentB);
    if (!menu || *reinterpret_cast<uintptr_t*>(menu) != game::addr::VideoOptionsVtable) return;
    auto items = *reinterpret_cast<char***>(menu + 8);    // item vector begin
    auto end = *reinterpret_cast<char***>(menu + 12);     // item vector end
    for (; items != end; ++items) {
        if (*reinterpret_cast<int*>(*items + kRowTextIdOffset) == kLighting) {
            reinterpret_cast<SetInt>(game::addr::MenuItemRefresh)(*items, s_value);
            return;
        }
    }
}
}  // namespace

/** @brief Checks the exe against known bytes and links the row into Video Options. */
void LightingMenu::Install()
{
    if (s_linked) return;
    // mov ecx,esi; call finish; push esi; push "VIDEOOPTIONS"
    static const uint8_t site[] = {0x8B,0xCE,0xE8,0x68,0x59,0,0,0x56,0x68,0x70,0xBF,0x62,0};
    static const uint8_t name[] = "VIDEOOPTIONS";
    struct Fingerprint { uintptr_t address; uint8_t bytes[8]; };
    static const Fingerprint functions[] = {
        {game::addr::MenuCreateItem,{0x83,0xEC,0x18,0x8B,0x44,0x24,0x1C,0x56}},
        {game::addr::MenuItemSetTextId,{0x8B,0x44,0x24,0x04,0x89,0x81,0x3C,0x01}},
        {game::addr::MenuItemAddChoice,{0x56,0x8B,0xF1,0x8D,0x44,0x24,0x08,0x50}},
        {game::addr::MenuItemBind,{0x8B,0x44,0x24,0x04,0x85,0xC0,0x89,0x81}},
        {game::addr::MenuItemRefresh,{0x56,0x8B,0xF1,0x8B,0x8E,0x6C,0x01,0}},
        {game::addr::MenuItemSetLayout,{0x8B,0x44,0x24,0x04,0x8B,0x54,0x24,0x08}},
        {game::addr::MenuFinish,{0x81,0xEC,0,0x01,0,0,0x56,0x68}},
    };
    bool matches = CheckBytes(game::addr::VideoOptionsFinishSite, site, sizeof site) &&
                   CheckBytes(game::addr::VideoOptionsName, name, sizeof name);
    for (const auto& fn : functions) matches = matches && CheckBytes(fn.address, fn.bytes, sizeof fn.bytes);
    const uintptr_t expectedOpen = game::addr::VideoOptionsOpen;
    if (matches && CheckBytes(game::addr::VideoOptionsOpenSlot, reinterpret_cast<const uint8_t*>(&expectedOpen), sizeof expectedOpen)
            && VTableHook(reinterpret_cast<void**>(game::addr::VideoOptionsVtable), 7, reinterpret_cast<void*>(&OpenVideoOptions),
                          reinterpret_cast<void**>(&s_openVideo))) {
        GameText_Register(kLighting, "Lighting");
        GameText_Register(kPc, "PC");
        GameText_Register(kXbox, "Xbox");
        GameText_Register(kCustom, "Custom");
        const uint32_t displacement = reinterpret_cast<uintptr_t>(&FinishVideoOptions) - game::addr::VideoOptionsFinishEnd;
        s_linked = WriteBytes(game::addr::VideoOptionsFinishDisp, &displacement, sizeof displacement);
    }
    Log("lighting: Video Options item %s", s_linked ? "linked" : "unavailable");
}

/** @brief Per-frame: applies a changed row value, or pulls the row back to the manager's mode. */
void LightingMenu::Tick()
{
    if (!s_linked) return;
    auto& manager = LightingManager::Get();
    if (s_value != s_lastValue && s_value >= 0 && s_value <= 2) {
        manager.SetMode(static_cast<Mode>(s_value));
        s_lastValue = s_value;
    } else if (s_value != static_cast<int>(manager.GetMode())) {
        s_value = s_lastValue = static_cast<int>(manager.GetMode());
        RefreshVisibleChoice();
    }
}

/** @brief True when the row is installed. */
bool LightingMenu::Linked() { return s_linked; }
}  // namespace lighting
