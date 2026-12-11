/**
 * @file savelist.cpp
 * @brief Every save reachable from the Load and Save menus, newest first.
 *
 * The game's save list (CoCLoadSaveArbiter, scan 0x4BAC20) keeps the first 6 folders the
 * directory scan returns, in alphabetical order, and drops the rest. CoCFix answers that scan's
 * FindFirstFileA/FindNextFileA calls itself: it lists the real folders, leaves out those without
 * a save file, sorts them newest first and reports one window of them. The menu rows and the
 * load/overwrite actions are the game's own; they name the save by folder, so a moved window
 * never loads the wrong save. On the Save screen the window holds 5 saves, so the game always
 * adds its "-- empty --" row for a new save. PgUp/PgDn (LB/RB on a pad) move the window and
 * refresh the menu through the game's own refresh (0x41B4E0).
 */
#include "platform/common.h"
#include "features/content/savelist_core.h"
#include "game/addresses.h"
#include "imgui.h"
#include <algorithm>
#include <cfloat>
#include <intrin.h>
#include <memory>
#include <unordered_map>

namespace {

constexpr size_t kMenuMode = 0x8F8;       ///< storage menu: 0 = load, 1 = save
constexpr size_t kArbiterRescan = 0x8;    ///< arbiter byte: rescan the save folder on the next query
constexpr int kLoadWindow = 6;            ///< the game's list holds 6 saves
constexpr int kSaveWindow = 5;            ///< one row left for "-- empty --" (new save)
constexpr WORD kPadLB = 0x0100, kPadRB = 0x0200;
constexpr int kDikPrior = 0xC9, kDikNext = 0xD1;   ///< DirectInput PgUp/PgDn, for injected keys

using FindFirst_t = HANDLE(WINAPI*)(LPCSTR, LPWIN32_FIND_DATAA);
using FindNext_t = BOOL(WINAPI*)(HANDLE, LPWIN32_FIND_DATAA);
using FindClose_t = BOOL(WINAPI*)(HANDLE);
using MenuFn_t = void(__thiscall*)(void*);

FindFirst_t o_FindFirst;
FindNext_t o_FindNext;
FindClose_t o_FindClose;
MenuFn_t o_Rebuild;                         ///< trampoline to 0x41AEA0
const MenuFn_t kRefresh = (MenuFn_t)game::addr::StorageMenuRefresh;
const MenuFn_t kFinish = (MenuFn_t)game::addr::MenuFinish;
constexpr size_t kLayoutTop = 0x24C, kLayoutBottom = 0x254, kLayoutSpacing = 0x264;   ///< menu layout floats
constexpr size_t kVtShow = 0x24;   ///< menu vtable: create the title, show the items, select a row

/**
 * @brief Rebuilds the visible storage menu with the current window.
 *
 * Repeats what the menu's own open (StorageMenuOpen) does after its sound cue: refresh (clears every
 * item, reloads the title and Back, rebuilds the rows), lay the items out with the storage menu's
 * values, then show them. The refresh alone leaves the menu blank.
 */
void Repage(void* menu)
{
    auto* m = static_cast<uint8_t*>(menu);
    auto& top = *reinterpret_cast<float*>(m + kLayoutTop);
    auto& bottom = *reinterpret_cast<float*>(m + kLayoutBottom);
    using namespace game::addr;
    kRefresh(menu);
    const float t = top, b = bottom;
    *reinterpret_cast<float*>(m + kLayoutSpacing) = *reinterpret_cast<const float*>(StorageLayoutSpacing);
    top = *reinterpret_cast<const float*>(StorageLayoutTop);
    bottom = *reinterpret_cast<const float*>(StorageLayoutBottom);
    kFinish(menu);   // lays the rows out and appends Back
    top = t; bottom = b;
    auto vt = *reinterpret_cast<MenuFn_t* const*>(menu);
    vt[kVtShow / sizeof(void*)](menu);
}

/** @brief A scan answered from our list. */
struct FakeFind { std::vector<WIN32_FIND_DATAA> items; size_t next = 0; };
SRWLOCK s_lock = SRWLOCK_INIT;
std::unordered_map<HANDLE, std::unique_ptr<FakeFind>> s_fakes;

bool s_hooked = false;
bool s_inRebuild = false;     ///< inside the menu rebuild: use the menu's window
bool s_paging = false;        ///< the rebuild was started by a page key: keep the offset
bool s_saveMode = false;
void* s_menu = nullptr;       ///< storage menu last rebuilt
int s_offset = 0, s_total = 0, s_window = kLoadWindow;
bool s_prevUp = false, s_prevDown = false;

void* StorageMenu();

/** @brief Last write time of `<dir><name>\Progress.Data`, or 0 when the folder has no save. */
uint64_t SaveTime(const std::string& dir, const std::string& name)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA((dir + name + "\\Progress.Data").c_str(), GetFileExInfoStandard, &a)) return 0;
    return ((uint64_t)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
}

/** @brief FindFirstFileA: answers the save-list scan (once every hook is in), passes every other call through. */
HANDLE WINAPI hk_FindFirst(LPCSTR pattern, LPWIN32_FIND_DATAA fd)
{
    const uintptr_t ret = (uintptr_t)_ReturnAddress();
    if (!s_hooked || !pattern || ret < game::addr::SaveScanBegin || ret >= game::addr::SaveScanEnd) return o_FindFirst(pattern, fd);
    std::string dir(pattern);
    if (dir.size() < 4 || dir.compare(dir.size() - 4, 4, "\\*.*") != 0) return o_FindFirst(pattern, fd);
    dir.resize(dir.size() - 3);   // keep the trailing backslash

    std::vector<savelist::Folder> folders;
    std::unordered_map<std::string, WIN32_FIND_DATAA> real;
    WIN32_FIND_DATAA d;
    HANDLE h = o_FindFirst(pattern, &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !strcmp(d.cFileName, ".") || !strcmp(d.cFileName, "..")) continue;
            const uint64_t t = SaveTime(dir, d.cFileName);
            folders.push_back({ d.cFileName, t, t != 0 });
            real[d.cFileName] = d;
        } while (o_FindNext(h, &d));
        o_FindClose(h);
    }

    // The menu's rows and the game's list must stay the same window: the new-save and overwrite
    // actions pick their save by row position in that list. So every scan while the menu is up
    // (not only its own rebuild) reports the menu's window.
    const bool menu = s_inRebuild || StorageMenu();
    const int window = menu && s_saveMode ? kSaveWindow : kLoadWindow;
    const savelist::Plan plan = savelist::BuildPlan(folders, menu ? s_offset : 0, window);
    if (menu) { s_offset = plan.offset; s_total = plan.total; s_window = window; }
    Log("savelist: %d saves in %d folders; reporting %d from #%d (%s)", plan.total, (int)folders.size(),
        (int)plan.names.size(), plan.offset + 1, menu ? (s_saveMode ? "save menu" : "load menu") : "other");

    if (plan.names.empty()) { SetLastError(ERROR_FILE_NOT_FOUND); return INVALID_HANDLE_VALUE; }
    auto fake = std::make_unique<FakeFind>();
    for (const auto& n : plan.names) fake->items.push_back(real[n]);
    *fd = fake->items[0];
    fake->next = 1;
    HANDLE id = (HANDLE)fake.get();
    AcquireSRWLockExclusive(&s_lock);
    s_fakes[id] = std::move(fake);
    ReleaseSRWLockExclusive(&s_lock);
    return id;
}

/** @brief Looks up one of our scans; null for a real handle. */
FakeFind* Fake(HANDLE h)
{
    AcquireSRWLockShared(&s_lock);
    auto it = s_fakes.find(h);
    FakeFind* f = it != s_fakes.end() ? it->second.get() : nullptr;
    ReleaseSRWLockShared(&s_lock);
    return f;
}

BOOL WINAPI hk_FindNext(HANDLE h, LPWIN32_FIND_DATAA fd)
{
    FakeFind* f = Fake(h);
    if (!f) return o_FindNext(h, fd);
    if (f->next >= f->items.size()) { SetLastError(ERROR_NO_MORE_FILES); return FALSE; }
    *fd = f->items[f->next++];
    return TRUE;
}

BOOL WINAPI hk_FindClose(HANDLE h)
{
    if (!Fake(h)) return o_FindClose(h);
    AcquireSRWLockExclusive(&s_lock);
    s_fakes.erase(h);
    ReleaseSRWLockExclusive(&s_lock);
    return TRUE;
}

/** @brief Storage menu rebuild (0x41AEA0): sets the window for this menu and forces a rescan. */
void __fastcall hk_Rebuild(void* menu, void*)
{
    if (!s_paging) s_offset = 0;   // opened or refreshed by the game (after a save, a delete): newest first
    s_menu = menu;
    s_saveMode = *reinterpret_cast<const int*>(static_cast<uint8_t*>(menu) + kMenuMode) == 1;
    *reinterpret_cast<volatile uint8_t*>(game::addr::SaveArbiter + kArbiterRescan) = 1;
    s_inRebuild = true;
    o_Rebuild(menu);
    s_inRebuild = false;
}

/** @brief The storage menu, when it is the visible menu; otherwise null. */
/**
 * @brief The Load/Save menu as the current menu, also while a dialog (overwrite question) is open.
 *
 * The menu manager keeps the open dialog in MenuCurrentA and the menu under it in MenuCurrentB.
 */
void* StorageMenu()
{
    void* b = *reinterpret_cast<void* const*>(game::addr::MenuCurrentB);
    static void* s_logged = nullptr;
    if (s_menu && s_menu != s_logged) {
        s_logged = s_menu;
        Log("savelist: storage menu %p (current %p, vtable %p)", s_menu, b, *reinterpret_cast<void* const*>(s_menu));
    }
    if (!b || b != s_menu) return nullptr;
    return *reinterpret_cast<void* const*>(b) == (void*)game::addr::StorageMenuVtable ? b : nullptr;
}

/** @brief The Load/Save menu when it is on screen with no dialog over it (paging and the overlay). */
void* VisibleStorageMenu()
{
    return *reinterpret_cast<void* const*>(game::addr::MenuCurrentA) ? nullptr : StorageMenu();
}

/** @brief True when the game window has focus. */
bool Focused() { return g_hwnd && GetForegroundWindow() == g_hwnd; }

}  // namespace

/** @brief Installs the scan and rebuild hooks (after decryption). */
void SaveList_InstallCodeHooks()
{
    if (!g_cfg.saveList) { Log("savelist: off ([Fixes] SaveList=0)"); return; }
    using namespace game::addr;
    static const uint8_t kScan[] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x81, 0xEC, 0x20, 0x0F, 0x00, 0x00 };
    static const uint8_t kRebuild[] = { 0x81, 0xEC, 0x40, 0x01, 0x00, 0x00 };
    static const uint8_t kRefreshStart[] = { 0x56, 0x8B, 0xF1 };
    // the menu's open path from its refresh call to its show call (see Repage)
    static const uint8_t kShowTail[] = {
        0xE8, 0xBB, 0xFE, 0xFF, 0xFF, 0xF3, 0x0F, 0x10, 0x86, 0x4C, 0x02, 0x00, 0x00, 0xF3, 0x0F, 0x11, 0x44, 0x24, 0x08,
        0xF3, 0x0F, 0x10, 0x86, 0x54, 0x02, 0x00, 0x00, 0xF3, 0x0F, 0x11, 0x44, 0x24, 0x0C, 0xF3, 0x0F, 0x10, 0x05, 0x10,
        0xCA, 0x62, 0x00, 0xF3, 0x0F, 0x11, 0x86, 0x64, 0x02, 0x00, 0x00, 0xF3, 0x0F, 0x10, 0x05, 0x0C, 0xC7, 0x62, 0x00,
        0xF3, 0x0F, 0x11, 0x86, 0x4C, 0x02, 0x00, 0x00, 0xF3, 0x0F, 0x10, 0x05, 0x08, 0xC7, 0x62, 0x00, 0x8B, 0xCE, 0xF3,
        0x0F, 0x11, 0x86, 0x54, 0x02, 0x00, 0x00, 0xE8, 0xF8, 0xC3, 0xFF, 0xFF, 0xF3, 0x0F, 0x10, 0x44, 0x24, 0x08, 0x8B,
        0x16, 0xF3, 0x0F, 0x11, 0x86, 0x4C, 0x02, 0x00, 0x00, 0xF3, 0x0F, 0x10, 0x44, 0x24, 0x0C, 0x8B, 0xCE, 0xF3, 0x0F,
        0x11, 0x86, 0x54, 0x02, 0x00, 0x00, 0xFF, 0x52, 0x24 };
    const bool bytes = CheckBytes(SaveScanBegin, kScan, sizeof kScan) && CheckBytes(StorageMenuRebuild, kRebuild, sizeof kRebuild) &&
                       CheckBytes(StorageMenuRefresh, kRefreshStart, sizeof kRefreshStart) &&
                       CheckBytes(StorageMenuShowTail, kShowTail, sizeof kShowTail);
    if (!bytes) { Log("savelist: NOT installed (save menu code differs)"); return; }
    HMODULE exe = GetModuleHandleW(nullptr);
    int n = 0;
    n += IATHook(exe, "kernel32.dll", "FindFirstFileA", (void*)&hk_FindFirst, (void**)&o_FindFirst);
    n += IATHook(exe, "kernel32.dll", "FindNextFileA", (void*)&hk_FindNext, (void**)&o_FindNext);
    n += IATHook(exe, "kernel32.dll", "FindClose", (void*)&hk_FindClose, (void**)&o_FindClose);
    if (n != 3) { Log("savelist: NOT installed (%d/3 import hooks)", n); return; }
    o_Rebuild = (MenuFn_t)Detour(StorageMenuRebuild, sizeof kRebuild, (void*)&hk_Rebuild);
    s_hooked = o_Rebuild != nullptr;
    Log("savelist: %s", s_hooked ? "every save listed, newest first (PgUp/PgDn, LB/RB to page)" : "NOT installed (detour failed)");
}

/** @brief Per frame: pages the visible Load/Save list on PgUp/PgDn or LB/RB. */
void SaveList_Tick()
{
    if (!s_hooked) return;
    void* menu = VisibleStorageMenu();
    const PadInfo info = Pad_GetInfo();
    const bool focus = Focused();
    // A real pad counts only while the game has focus; the dev virtual pad (harness) always does.
    const WORD pad = (focus || info.index < 0) ? info.buttons : 0;
    const bool up = (focus && (GetAsyncKeyState(VK_PRIOR) & 0x8000)) || (pad & kPadLB) || DInput_InjectedKeyHeld(kDikPrior);
    const bool down = (focus && (GetAsyncKeyState(VK_NEXT) & 0x8000)) || (pad & kPadRB) || DInput_InjectedKeyHeld(kDikNext);
    const int delta = (down && !s_prevDown) - (up && !s_prevUp);
    s_prevUp = up; s_prevDown = down;
    if (!menu || !delta) return;
    const int next = savelist::Step(s_offset, delta, s_total, s_window);
    if (next == s_offset) return;
    s_offset = next;
    s_paging = true;
    Repage(menu);
    s_paging = false;
}

/** @brief True when the page indicator should be drawn (the list is longer than one window). */
bool SaveList_WantOverlay() { return s_hooked && s_total > s_window && VisibleStorageMenu(); }

/** @brief Draws "Saves 7-12 of 31" and the page keys under the list (inside an ImGui frame). */
void SaveList_DrawOverlay()
{
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    const int last = std::min(s_total, s_offset + s_window);
    char text[96];
    snprintf(text, sizeof text, "Saves %d-%d of %d     %s", s_offset + 1, last, s_total,
             Input_Active() == DEV_PAD ? "LB / RB: more saves" : "PgUp / PgDn: more saves");
    const float size = ds.y * 0.03f;
    ImFont* f = ImGui::GetFont();
    const ImVec2 ts = f->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    const ImVec2 p((ds.x - ts.x) * 0.5f, ds.y * 0.855f);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    dl->AddText(f, size, ImVec2(p.x + size * 0.06f, p.y + size * 0.06f), IM_COL32(0, 0, 0, 200), text);
    dl->AddText(f, size, p, IM_COL32(255, 255, 255, 235), text);
}
