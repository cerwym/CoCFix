/**
 * @file menudialog.cpp
 * @brief Yes/No dialogs ("Are you sure you want to exit the game?") show without the menu behind them.
 *
 * The menu manager (singleton at 0x6C8560) keeps the open dialog at +0x2C (MenuCurrentA) and the
 * menu under it at +0x30 (MenuCurrentB). A dialog is a menu of its own drawn over that menu, so
 * on PC the question and its Yes/No rows overlap the menu's rows. Menus are retained widgets:
 * 0x417320 creates the title and shows the rows (vtable slot 9 is it, or a rebuild that ends in
 * it, as on the main menu), and slot 10 (0x416B70 in every menu seen) hides the rows and releases
 * the title (+0x238). While a dialog with rows is open, the menu under it is hidden with slot 10,
 * and shown again with 0x417320 when the dialog closes, unless the game already showed it again
 * (its title object is back) or moved to another menu.
 */
#include "platform/common.h"
#include "game/addresses.h"

namespace {

constexpr size_t kItemsBegin = 0x8;      ///< row vector begin
constexpr size_t kItemsEnd = 0xC;        ///< row vector end
constexpr size_t kTitle = 0x238;         ///< title text object, null while hidden
constexpr size_t kTitleId = 0x25C;       ///< title text id, < 0 for none
constexpr size_t kDialogCanBack = 0x8BD; ///< dialog: Escape answers "No"

using Method = void(__thiscall*)(void*);

void* s_hidden = nullptr;   ///< menu hidden under the open dialog
bool s_ok = false;          ///< both functions checked

uint8_t* Ptr(uintptr_t at) { return *reinterpret_cast<uint8_t**>(at); }

/** @brief True if @p menu's vtable has the stock hide at slot 10. */
bool StockShowHide(const uint8_t* menu)
{
    auto vt = *reinterpret_cast<const uintptr_t* const*>(menu);
    return vt && vt[10] == game::addr::MenuHideItems;
}

void Hide(void* menu) { reinterpret_cast<Method>(game::addr::MenuHideItems)(menu); }
void Show(void* menu) { reinterpret_cast<Method>(game::addr::MenuShowItems)(menu); }

int Rows(const uint8_t* m) { return (int)((*reinterpret_cast<uintptr_t const*>(m + kItemsEnd) - *reinterpret_cast<uintptr_t const*>(m + kItemsBegin)) / 4); }

}  // namespace

/** @brief Checks the two functions the feature calls. */
void MenuDialog_InstallCodeHooks()
{
    static const uint8_t kShow[] = { 0x51, 0x56, 0x8B, 0xF1, 0x8B, 0x86, 0x5C, 0x02 };   // push ecx / mov esi,ecx / mov eax,[esi+25C]
    static const uint8_t kHide[] = { 0x56, 0x57, 0x8B, 0xF9, 0x8B, 0x77, 0x08, 0x3B };   // push esi,edi / mov edi,ecx / mov esi,[edi+8]
    s_ok = g_cfg.dialogHidesMenu && CheckBytes(game::addr::MenuShowItems, kShow, sizeof kShow) &&
           CheckBytes(game::addr::MenuHideItems, kHide, sizeof kHide);
    Log("menudialog: yes/no dialogs hide the menu behind them %s", s_ok ? "on" : "off");
}

/** @brief True while a dialog is open whose Escape answers "No" (B does the same). */
bool MenuDialog_CanBack()
{
    const uint8_t* dlg = Ptr(game::addr::MenuCurrentA);
    return dlg && dlg[kDialogCanBack] != 0;
}

/** @brief Per frame (game thread, from Present): hides or restores the menu under a dialog. */
void MenuDialog_Tick()
{
    if (!s_ok) return;
    uint8_t* dlg = Ptr(game::addr::MenuCurrentA);
    uint8_t* menu = Ptr(game::addr::MenuCurrentB);
    static void* s_logged = nullptr;
    if (dlg && dlg != s_logged) {
        s_logged = dlg;
        Log("menudialog: dialog %p (vtable %08X, %d rows) over menu %p (vtable %08X, title id %d, title %p, stock show/hide %d)",
            dlg, *(unsigned*)dlg, Rows(dlg), menu, menu ? *(unsigned*)menu : 0, menu ? *(int*)(menu + kTitleId) : 0,
            menu ? *(void**)(menu + kTitle) : nullptr, menu ? (int)StockShowHide(menu) : 0);
    }
    if (dlg && !s_hidden) {
        // Only a question with rows (Yes / No), over a menu with a title that is showing.
        if (menu && menu != dlg && Rows(dlg) >= 2 && StockShowHide(menu) &&
            *reinterpret_cast<int*>(menu + kTitleId) >= 0 && *reinterpret_cast<void**>(menu + kTitle)) {
            Hide(menu);
            s_hidden = menu;
        }
        return;
    }
    if (!dlg && s_hidden) {
        // Restore only the same menu, still current, and not already shown again by the game.
        if (menu == s_hidden && !*reinterpret_cast<void**>(menu + kTitle)) Show(menu);
        s_hidden = nullptr;
    }
}
