/**
 * @file addresses.h
 * @brief Every address in CoCMainWin32.exe that CoCFix reads, hooks or patches.
 *
 * All values are virtual addresses in the unpacked image (base 0x400000, no relocations).
 * This is the only place in the source where such numbers may appear; code refers to them by
 * name. The same list is documented, with the reason for each entry, in docs/PATCHES.md, and the
 * unit test `Addresses_AreDocumented` fails if the two disagree.
 *
 * Kinds: `Code` is the first byte of a hooked or patched function or instruction. `Site` is an
 * instruction that is only checked or whose operand is rewritten. `Data` is a variable or table in the
 * image. `Range` marks the start of an address range; its end follows as a separate entry.
 */
#pragma once
#include <cstdint>

namespace game::addr {

/**
 * @brief X-macro list of all known addresses: `X(name, address, kind, description)`.
 *
 * Add new entries here and in docs/PATCHES.md, nowhere else.
 */
#define COCFIX_ADDRESSES(X) \
    /* Start-up, device and exe identity */ \
    X(PresentIntervalInit,    0x40638D, Site,  "Stores the D3D present interval (Steam: immediate 0x80000000, GOG: register)") \
    X(IntelVendorBranch,      0x4053D0, Site,  "Intel-vendor branch in 0x4050C0 (Steam 75, GOG EB); read in notes only") \
    X(PresentWrapper,         0x457040, Code,  "Present wrapper; its prologue is the exe identity check") \
    X(DeviceResetBegin,       0x456680, Range, "Start of the device-reset routine (stock Alt-Tab crash)") \
    X(DeviceResetEnd,         0x456900, Range, "End of the device-reset routine") \
    X(BackBufferUseBegin,     0x464550, Range, "Start of code that uses the back buffer after a failed reset") \
    X(BackBufferGetter,       0x46458D, Site,  "Getter that dereferences the released back buffer") \
    X(BackBufferUseEnd,       0x4645A4, Range, "End of that code (0x46458D is the getter that crashes)") \
    X(VendorCheck,            0x4050C0, Code,  "Function holding the Intel-vendor branch") \
    X(VendorFlag,             0x6C7FEB, Data,  "Vendor flag set by that function") \
    X(PresentIntervalVar,     0x6C7FE0, Data,  "Variable the interval initialiser writes") \
    /* Camera and 3D */ \
    X(CameraSetProjection,    0x4347C0, Code,  "Camera::SetProjection(fov, aspect), __thiscall, ret 8") \
    X(AspectPush1,            0x4352C4, Site,  "push 0x3FA9ACA5 (4:3-ish aspect), identity check only") \
    X(AspectPush2,            0x435511, Site,  "push 0x3FA9ACA5, identity check only") \
    X(AspectPush3,            0x5D7EF6, Site,  "push 0x3FA9ACA5, identity check only") \
    X(OneFloat,               0x6296A8, Data,  "Constant 1.0f (GOG loads the rain vertex value from here)") \
    X(RainVertex1,            0x469CFF, Site,  "Rain vertex build, stores 0.0f on Steam") \
    X(RainVertex2,            0x469E90, Site,  "Rain vertex build") \
    X(RainVertex3,            0x46A01F, Site,  "Rain vertex build") \
    X(RainVertex4,            0x46A19A, Site,  "Rain vertex build") \
    /* 2D GUI and text */ \
    X(GuiDrawRect,            0x4E1210, Code,  "HfeGuiFontTextureImpl textured rectangle (pixel rect + uv rect)") \
    X(GuiDrawText,            0x4E0A50, Code,  "Text draw: string origin plus prebuilt glyph quads") \
    X(GuiBuildText,           0x4E1560, Code,  "BuildText: one 4-vertex quad per glyph") \
    X(GetText,                0x4B3DB0, Code,  "Localised string lookup GetText(table, id)") \
    X(TextTable,              0x79CA38, Data,  "String table object passed to GetText") \
    X(DialogOpen,             0x41F5D0, Code,  "Modal dialog open (sub esp,0x20C)") \
    X(CodeSectionBegin,       0x401000, Range, "Start of .text") \
    X(CodeSectionEnd,         0x628000, Range, "End of .text") \
    /* Menus */ \
    X(MenuSetBodyRect,        0x416400, Code,  "Stores a menu's body rectangle") \
    X(MenuSetTitleRect,       0x416440, Code,  "Stores a menu's title rectangle") \
    X(MenuBuildBackground,    0x416750, Code,  "Builds the menu background quads from the two rectangles") \
    X(MenuCreateItem,         0x417910, Code,  "Creates a menu row by type name") \
    X(MenuFinish,             0x417A70, Code,  "Finishes a menu (appends Back)") \
    X(MenuItemSetLayout,      0x4197F0, Code,  "Sets a row's layout") \
    X(MenuItemNormalise,      0x419820, Code,  "Gives a row its normalised rectangle") \
    X(MenuItemSetTextId,      0x419A30, Code,  "Sets a row's text id") \
    X(MenuItemRefresh,        0x41C210, Code,  "Rereads a row's binding") \
    X(MenuItemBind,           0x41C360, Code,  "Binds a row to an int") \
    X(MenuItemActivate,       0x41C66E, Site,  "Row rereads its binding on activation") \
    X(MenuItemAddChoice,      0x41C9D0, Code,  "Adds a choice to an enum row") \
    X(MenuRowPitch,           0x6B67F0, Data,  "Row pitch (float)") \
    X(MenuManager,            0x6C8560, Data,  "Menu manager singleton (CoCStateMenuManager)") \
    X(MenuCurrentA,           0x6C858C, Data,  "Menu manager +0x2C: the open dialog, null when none") \
    X(MenuCurrentB,           0x6C8590, Data,  "Menu manager +0x30: the current menu (under any dialog)") \
    X(MenuShowItems,          0x417320, Code,  "Menu show: create the title, show the rows (end of vtable slot 9)") \
    X(MenuHideItems,          0x416B70, Code,  "Menu vtable slot 10: hide the rows, release the title") \
    /* Save list */ \
    X(SaveScanBegin,          0x4BAC20, Range, "Save-list scan: FindFirstFileA over the save folder, keeps 6 entries") \
    X(SaveScanEnd,            0x4BAEAE, Range, "End of the save-list scan") \
    X(SaveArbiter,            0x79CDF8, Data,  "CoCLoadSaveArbiter singleton; byte +8 asks for a rescan") \
    X(StorageMenuRebuild,     0x41AEA0, Code,  "Load/Save menu rebuild (sub esp,0x140): one row pair per listed save") \
    X(StorageMenuRefresh,     0x41B4E0, Code,  "Load/Save menu refresh: mounts storage, rebuilds, selects the first row") \
    X(SaveMenuOpen,           0x4B49E0, Code,  "Opens the in-game Save screen (INGAMESAVEGAME); dev command savemenu") \
    X(StorageMenuOpen,        0x41B5D0, Code,  "Load/Save menu open (vtable slot 11): refresh, finish with the storage layout, show") \
    X(StorageMenuShowTail,    0x41B620, Site,  "Load/Save menu open from its refresh call to its show call; repeated when paging") \
    X(StorageLayoutSpacing,   0x62CA10, Data,  "Float 0.75: menu +0x264 while the storage menu is finished") \
    X(StorageLayoutTop,       0x62C70C, Data,  "Float 0.435: menu +0x24C while the storage menu is finished") \
    X(StorageLayoutBottom,    0x62C708, Data,  "Float 0.565: menu +0x254 while the storage menu is finished") \
    X(StorageMenuVtable,      0x62C8B4, Data,  "Vtable of the Load/Save (storage) menu") \
    X(VideoOptionsBuilder,    0x411F80, Code,  "Video Options menu builder") \
    X(VideoOptionsFinishSite, 0x412101, Site,  "mov ecx,esi / call finish / push esi / push name") \
    X(VideoOptionsFinishDisp, 0x412104, Site,  "Displacement of the call to the finisher") \
    X(VideoOptionsFinishEnd,  0x412108, Site,  "Address after that call (displacement base)") \
    X(VideoOptionsOpen,       0x41DA20, Code,  "Stock open function stored in the vtable") \
    X(VideoOptionsVtable,     0x62CC5C, Data,  "Video Options menu vtable") \
    X(VideoOptionsOpenSlot,   0x62CC78, Data,  "Vtable slot 7: address of the open function") \
    X(VideoOptionsName,       0x62BF70, Data,  "String \"VIDEOOPTIONS\"") \
    X(SoundOptionsFinishSite, 0x4123CE, Site,  "Call site at the end of the Sound Options builder") \
    X(SoundOptionsFinishDisp, 0x4123DB, Site,  "Displacement of the call to the finisher") \
    X(SoundOptionsFinishEnd,  0x4123DF, Site,  "Address after that call (displacement base)") \
    X(SoundOptionsName,       0x62BF60, Data,  "String \"SOUNDOPTIONS\"") \
    /* Audio */ \
    X(SoundInitSite,          0x438553, Site,  "Sound system init call sequence") \
    X(SoundInitReturn,        0x438567, Site,  "Return address of the init call") \
    X(SoundReloadSite,        0x43857F, Site,  "Reload of the system pointer after init") \
    X(SoundInitThunk,         0x43961C, Site,  "Import thunk the init call goes through") \
    X(SoundSystemOwner,       0x6F4920, Data,  "Owning pointer to the sound system") \
    /* Controller */ \
    X(ControllerOptionsBuilder, 0x4117C0, Code, "CONTROLLEROPTIONSWIN32 menu builder") \
    X(ControllerOptionsTextPush, 0x4117EA, Site, "push <text id> for Advanced Options (operand at +1)") \
    X(ControllerOptionsLinkPush, 0x4117F8, Site, "push <menu name> for Advanced Options (operand at +1)") \
    X(ControllerSetupBuilder, 0x411AE0, Code,  "CONTROLLERSETUP menu builder (the Xbox layout screen)") \
    X(ControllerSetupName,    0x62BF80, Data,  "String \"CONTROLLERSETUP\"") \
    X(ControllerLayoutInit,   0x41CE80, Code,  "Creates the layout singleton") \
    X(ControllerLayoutObject, 0x6E5078, Data,  "Layout singleton") \
    X(ControllerLayoutValue,  0x6E507C, Data,  "Layout choice 0..3 (singleton + 4)") \
    X(ControllerLayoutFlags,  0x6E50B0, Data,  "Bit 0: the singleton has been constructed") \
    X(KeyBindings,            0x79F0F0, Data,  "Live key-binding table, 29 entries of 17 bytes") \
    X(WeaponCycle,            0x4CDE30, Code,  "Weapon cycling, hard-wired to the mouse wheel") \
    X(PlayerSpeed,            0x53F5C0, Code,  "Player speed getter (crawl, walk, run, climb)") \
    X(RumbleSetRight,         0x4CD870, Code,  "Right-motor rumble setter") \
    X(RumbleSetLeft,          0x4CD880, Code,  "Left-motor rumble setter") \
    X(RumbleLoaderABegin,     0x4CC900, Range, "Loader code that fills rumble definitions") \
    X(RumbleLoaderAEnd,       0x4CCD00, Range, "End of that loader") \
    X(RumbleLoaderBBegin,     0x475700, Range, "Save-game loader that fills rumble definitions") \
    X(RumbleLoaderBEnd,       0x475900, Range, "End of that loader") \
    X(LeanUpdate,             0x53E1F0, Code,  "Sets the lean target from the lean keys") \
    X(LeanSmoothCall,         0x53E2C5, Site,  "call 0x616F70 inside the lean routine") \
    X(Smoother,               0x616F70, Code,  "Smoother stepped by the lean routine") \
    /* Unlocks and content */ \
    X(UnlockAllContentPush,   0x4AD496, Site,  "push \"AllContentUnlocked\"") \
    X(StartWithBlackScreenStr, 0x6413C0, Data, "String \"StartWithBlackScreen\", the replacement tag") \
    X(InfiniteAmmoStore,      0x42A5A7, Site,  "mov [edx],esi: stores the decremented ammo count") \
    X(FilmEffectBranch,       0x604DE2, Site,  "Film-effect branch redirected to the caves") \
    X(FilmEffectCave1,        0x604E52, Site,  "int3 padding used as code cave 1") \
    X(FilmEffectCave2,        0x604F54, Site,  "int3 padding used as code cave 2") \
    X(SettingsXml,            0x6425F0, Data,  "DCoTESettings XML text in .rdata (about 19 KB)") \
    /* Diagnostics */ \
    X(StreamLoaderCrash,      0x6103A5, Site,  "mov eax,[edi]: crash when a stream file fails to open")

/** @brief Kind of an address entry, see the file comment. */
enum class Kind { Code, Site, Data, Range };

/** @brief One row of the address table. */
struct Entry {
    const char* name;         ///< identifier used in code
    uintptr_t   address;      ///< virtual address
    Kind        kind;         ///< what it is
    const char* description;  ///< one line, repeated in docs/PATCHES.md
};

/// @cond
#define COCFIX_ADDR_CONST(n, a, k, d) inline constexpr uintptr_t n = a;
COCFIX_ADDRESSES(COCFIX_ADDR_CONST)
#undef COCFIX_ADDR_CONST
/// @endcond

/** @brief All entries, for tooling and the documentation test. */
inline constexpr Entry kAll[] = {
#define COCFIX_ADDR_ENTRY(n, a, k, d) { #n, a, Kind::k, d },
    COCFIX_ADDRESSES(COCFIX_ADDR_ENTRY)
#undef COCFIX_ADDR_ENTRY
};

}  // namespace game::addr
