/**
 * @file common.h
 * @brief Declarations shared by all CoCFix modules, grouped by the source file that defines them.
 */
#pragma once
#include <windows.h>
#include <d3d9.h>
#include <dinput.h>
#include <cstdint>
#include <string>
#include <vector>
#include <utility>

#define COCFIX_VERSION "1.1.0"
/// The version shown to people. CMakeLists.txt sets it to <next>-pr<N>.<commit> or -dev.<commit> for builds that
/// are not releases.
#ifndef COCFIX_BUILD_VERSION
#define COCFIX_BUILD_VERSION COCFIX_VERSION
#endif
/// Config file version. Bump when a default changes in a way old ini files must not keep.
#define COCFIX_CONFIG_VERSION 9

// ---- log.cpp -------------------------------------------------------------
/** @brief Opens the log file and initialises the lock. */
void LogInit(const std::wstring& path);
/** @brief printf-style log line with a time stamp, written to the file and the in-memory ring. */
void Log(const char* fmt, ...);
/**
 * @brief Copies the most recent log lines (for the panel).
 * @param out Array of at least @p max strings.
 * @return Number of lines copied.
 */
int  LogSnapshot(std::string* out, int max);

// ---- config.cpp ----------------------------------------------------------
/** @brief All settings of cocfix.ini. Section names are given in the comments. */
struct Config {
    // [General]
    int   panelKey     = VK_F10;   ///< virtual-key code that toggles the dev panel
    bool  fpsOverlay   = false;    ///< small FPS counter when the panel is closed
    bool  showPacing   = false;    ///< frame-time graph under the FPS counter
    bool  showLog      = false;    ///< log window, click-through while the panel is closed
    // [FrameLimiter]
    bool  limiterOn    = true;     ///< frame limiter enabled
    float targetFps    = 60.0f;    ///< limiter target in frames per second
    // [Display]  (applied at game start / device creation)
    std::string resolution = "desktop";  ///< desktop | game | WxH
    std::string refresh    = "desktop";  ///< desktop | game | max | `<Hz>`
    int   vsync        = 0;              ///< 0 off, 1 on, -1 leave the game's choice
    /// Borderless window. Always on: exclusive fullscreen is not offered because the stock game
    /// can crash after Alt-Tab when the device Reset fails (see crash.cpp, restrack.cpp).
    bool  windowed     = true;
    // [Widescreen]
    bool  aspectFix    = true;           ///< replace the hard-coded 4:3 aspect with the real one (Hor+)
    float fovScale     = 1.0f;           ///< multiplier on the game's vertical FOV
    bool  uiPillarbox  = true;           ///< menus, HUD and text in a centred 4:3 band
    float cursorScale = 0.0f;            ///< menu cursor size: 0 = automatic (larger above 720p), 1 = game size
    bool  pillarboxVideos = true;        ///< intro and cutscene videos (640x480) in 4:3 with black bars
    // [Graphics]
    int   anisotropy   = 16;             ///< 0/1 = game's filtering, 2..16 = anisotropic
    int   msaa         = 0;              ///< 0 = game's setting (max 4x), 2..16 = override
    // [Lighting]
    std::string lightingMode = "Xbox";   ///< PC | Xbox | Custom
    std::string lightingProfile;         ///< folder under `Engine\cocfix_lighting` used by Custom
    int   lightingPanelKey = 0;          ///< virtual-key code that opens the Lighting window, 0 = none
    // [Audio]
    bool audioSurround = false;          ///< 5.1 instead of stereo; takes effect on the next launch
    // [Unlocks]  (DCoTEPatch 1.7 features; applied at game start)
    bool  debugMenu = false, devConsole = false, godMode = false, startInFlyMode = false;
    /// allowLegalSkip is on by default: the first splash is a 15 s static legal video marked
    /// unskippable, which looks like a hang.
    bool  reachArm = false, pickStartMap = false, skipIntroVideos = false, allowLegalSkip = true;
    bool  unlockAllContent = false, infiniteAmmo = false, noFilmEffects = false;
    bool  giveAllWeapons = false, unlockDifficulty = false, unlockCinematics = false;
    bool  extendedEndMovie = false, doubleEscapeTime = false;
    // [Fixes]
    bool  blueLightShader = true, skyboxShader = true, blueLightScript = false, rainVertexFix = false;
    bool  saveList = true;               ///< every save in the Load/Save menus, newest first, paged
    bool  dialogHidesMenu = true;   ///< Yes/No dialogs hide the menu behind them
    // [GameSettings]
    std::vector<std::pair<std::string, std::string>> gameSettings;  ///< overrides of the embedded DCoTESettings XML: `Tag[#n]=value`
    // [Gamepad]
    bool  padEnabled   = true;           ///< XInput controller support
    float padDeadzone  = 0.24f;          ///< stick dead zone (0..0.9)
    float lookSpeed    = 1.0f;           ///< right-stick look speed multiplier
    float lookCurve    = 1.8f;           ///< response exponent (1 = linear)
    bool  invertY      = false;          ///< invert vertical look
    float triggerPoint = 0.35f;          ///< trigger press threshold
    bool  rumble       = true;           ///< vibration from the game's own (Xbox) rumble events
    float rumbleStrength = 1.0f;         ///< 0..2 multiplier on the motor speeds
    bool  analogMove   = true;           ///< left stick sets the walking speed
    bool  menuPrompts    = true;         ///< Xbox "Move / Select" prompt bar on menus while the pad is in use
    std::string brightnessCurve = "PC";  ///< PC | Xbox | Custom: curve behind the Brightness slider notches
    std::string brightnessProfile;       ///< file under `Engine\cocfix_brightness` used by Custom
    bool  menuBackground = true;         ///< Xbox menu picture behind menus
    int   glyphMode    = 0;              ///< 0 = follow the last used device, 1 = keyboard, 2 = controller
    int   padLayout    = 0;              ///< Xbox controller layout 0..3 (Cthulhu / Alternate Type 1 / 2)
    static constexpr int kPadSlots = 21; ///< 16 buttons, stick up/down/left/right, full-tilt "run"
    std::string padMap[kPadSlots];       ///< slot -> key / mouse button name, see gamepad.cpp
    // [Crash]
    bool  crashHandler = true, crashDump = true, crashMessage = true;
    /// Run the game on one CPU core, the community's old "pin affinity" workaround for early-game
    /// crashes. Off by default; the 60 fps limiter covers the main cause.
    bool  singleCore   = false;
    // [Dev]
    bool  devCommands  = false;          ///< poll `Engine\cocfix_cmd.txt` (test harness)
    bool  returnFocus  = false;          ///< give focus back to the previous window at start
    int   memWatchMs = 2000;             ///< address-space sample period in ms; 0 = off
    bool  frameTrace = false;            ///< write every frame's timing split to cocfix_frames.csv
    bool  audioTrace = false;            ///< log FMOD sound creation, play, stop and failures
    bool  startupTrace = false;          ///< log file opens and stalls during the first minute
    Config();                            ///< sets the gamepad defaults (Xbox layout)
};
extern Config g_cfg;          ///< the active configuration
extern std::wstring g_dir;    ///< folder containing the DLL (Engine\), with trailing backslash
/** @brief Reads cocfix.ini, writing defaults first if it does not exist. Migrates old versions. */
void ConfigLoad();
/** @brief Writes g_cfg to cocfix.ini. */
void ConfigSave();

// ---- hooks.cpp -----------------------------------------------------------
/** @brief True if the @p n bytes at @p addr equal @p expect. */
bool  CheckBytes(uintptr_t addr, const uint8_t* expect, size_t n);
/** @brief Writes @p n bytes to code or data at @p addr (changes page protection as needed). */
bool  WriteBytes(uintptr_t addr, const void* data, size_t n);
/**
 * @brief Replaces a vtable slot.
 * @param vtbl Vtable to patch.
 * @param slot Slot index.
 * @param hook Replacement function.
 * @param orig Receives the previous pointer, only the first time a slot is hooked; later calls
 *             for an already-hooked slot just return true.
 */
bool  VTableHook(void** vtbl, int slot, void* hook, void** orig);
/** @brief The slot's entry before any CoCFix hook. */
void* VTableOriginal(void** vtbl, int slot);
/**
 * @brief Replaces an import of @p mod.
 * @param mod  Module whose import table is patched.
 * @param dll  Name of the exporting DLL.
 * @param func Name of the imported function.
 * @param hook Replacement function.
 * @param orig Receives the previous function.
 */
bool  IATHook(HMODULE mod, const char* dll, const char* func, void* hook, void** orig);
/**
 * @brief Installs a 5-byte JMP detour at @p addr.
 * @param stolen Bytes (5..16, whole instructions, position independent) copied into a trampoline that jumps back.
 * @param hook   Function the detour jumps to.
 * @return The trampoline, or nullptr on failure.
 */
void* Detour(uintptr_t addr, size_t stolen, void* hook);

// ---- game.cpp ------------------------------------------------------------
/** @brief Result of one code patch, shown in the panel. */
struct PatchStatus { const char* name; bool ok; std::string note; };
/** @brief Writes the display config into the game's registry settings. DllMain time, before the game reads them. */
void  Game_ApplyRegistryDisplay();
/** @brief Identifies the exe and installs code hooks. Call after SteamStub has decrypted .text. */
void  Game_InstallCodeHooks();
/** @brief Lowers a MultisampleMode the game would reject. */
void  Game_ValidateMultisample(IDirect3D9* d3d);
/** @brief Returns the patch status table; the result is its length. */
int   Game_GetPatchStatus(const PatchStatus** out);
/** @brief "Steam", "GOG" or "unrecognised". */
const char* Game_BuildName();
/** @brief True when the exe matched a known build. */
bool  Game_ExeRecognised();
/** @brief DllMain: looks for DCoTEPatch's .original backups. */
void  Game_DetectDcotePatch();
/** @brief True when DCoTEPatch changed the exe; CoCFix then leaves the code alone. */
bool  Game_DcotePatched();
/** @brief Camera::SetProjection hook telemetry. */
struct ProjStats {
    float lastFovIn = 0, lastFovOut = 0, lastAspIn = 0, lastAspOut = 0, lastFar = 0;
};
extern ProjStats g_proj;
extern const float kGameAspect;   ///< the game's hard-coded 4:3-ish aspect

// ---- d3d9_hooks.cpp ------------------------------------------------------
/** @brief IAT hook of Direct3DCreate9. */
void  D3D9_InstallImportHook();
extern IDirect3D9*       g_d3d;             ///< the game's Direct3D object
extern IDirect3DDevice9* g_dev;             ///< the game's device
extern HWND  g_hwnd;                        ///< game window
extern UINT  g_bbW, g_bbH, g_refresh;       ///< back buffer size and refresh rate
extern bool  g_windowed;                    ///< device runs windowed
extern UINT  g_presentInterval;             ///< present interval in use
extern DWORD g_renderThread;                ///< id of the thread that presents
/** @brief Display mode summary. */
struct ModeInfo { UINT count = 0; bool hasDesktopRes = false; UINT maxHzAtRes = 0; };
extern ModeInfo g_modes;

// ---- dinput_hooks.cpp ----------------------------------------------------
/** @brief Proxy implementation of DirectInput8Create. */
HRESULT DInput_Create(HINSTANCE hinst, DWORD ver, REFIID riid, LPVOID* out, LPUNKNOWN outer);
/** @brief While blocked (panel open) the game sees no input. */
void  DInput_SetBlocked(bool blocked);
/** @brief Address of an export of the real dinput8.dll. */
FARPROC DInput_Real(const char* name);
/// Synthetic input (test harness, gamepad); works while the game is in the background.
void  DInput_InjectKey(int dik, int ms);
bool  DInput_InjectedKeyHeld(int dik);  ///< synthetic input holds this key
void  DInput_InjectMouse(int dx, int dy);
void  DInput_InjectButton(int button, int ms);

// ---- limiter.cpp ---------------------------------------------------------
void  Limiter_PresentEnter();           ///< call first thing in the Present hook
void  Limiter_Wait();                   ///< call right before Present
void  Limiter_FramePresented();         ///< call right after Present
/** @brief Frame timing statistics. */
struct FrameStats {
    static constexpr int N = 240;
    float ms[N] = {};   ///< ring of frame times in ms
    int   head = 0;     ///< next write position in the ring
    float avgFps = 0, low1Fps = 0, avgMs = 0;
    int   filled = 0;   ///< valid entries in the ring, at most N
};
extern FrameStats g_stats;
extern volatile LONG64 g_ioTicks;      ///< QPC ticks spent inside ReadFile (all handles), for frame-pacing attribution

// ---- panel.cpp -----------------------------------------------------------
void  Panel_Init(IDirect3DDevice9* dev, HWND hwnd);   ///< creates the panel's ImGui context
void  Panel_Render(IDirect3DDevice9* dev);            ///< draws the panel and overlays
void  Panel_OnLost();                                 ///< release device objects before Reset
void  Panel_OnReset();                                ///< recreate device objects after Reset
bool  Panel_IsOpen();
void  Panel_SetOpen(bool open);
void  Panel_UiPointer(float x, float y, int button);   ///< test aid: drives the ImGui pointer; button -1 = unchanged
void  Panel_UiText(const char* utf8);                  ///< test aid: types text into the focused ImGui field
void  Panel_SetDeveloper(bool on);                    ///< shows or hides the developer window

// ---- devcmd.cpp ----------------------------------------------------------
void  DevCmd_Tick(IDirect3DDevice9* dev);   ///< runs commands from Engine\cocfix_cmd.txt
extern HWND g_prevForeground;               ///< foreground window at load, for [Dev] ReturnFocus

// ---- crash.cpp -----------------------------------------------------------
void  Crash_Install();                  ///< DllMain: unhandled-exception report and minidump
void  Stability_ApplyAffinity();        ///< [Crash] SingleCore: pin or unpin the process to one core

// ---- memwatch.cpp --------------------------------------------------------
/** @brief Address-space usage of the process. */
struct MemStats {
    DWORD usedMB = 0, committedMB = 0, reservedMB = 0, largestFreeMB = 0;   // of the 2 GB address space
    DWORD peakMB = 0, minLargestFreeMB = 0, samples = 0;
};
extern MemStats g_mem;                  ///< last periodic sample
void  MemWatch_Start();                 ///< DllMain: low-priority thread; logs start, new peaks, low free space
void  MemWatch_Sample(MemStats& m);     ///< walks the address space now (also used by the crash report)
void  ModOffset(uintptr_t addr, char* out, size_t n);   ///< formats an address as "module.dll+0x1234"
extern volatile HRESULT g_lastResetHr;  ///< result of the last device Reset, for the crash report
extern volatile LONG    g_resetCount;   ///< number of device Resets

// ---- restrack.cpp --------------------------------------------------------
void  ResTrack_Install(IDirect3DDevice9* dev);   ///< tracks D3DPOOL_DEFAULT objects
int   ResTrack_LiveCount();                      ///< number of tracked objects alive
void  ResTrack_LogLive(const char* why);         ///< logs what would block a Reset

// ---- filehooks.cpp -------------------------------------------------------
int   FileHooks_RecentMisses(char out[][200], double* times, int max);   ///< files the game failed to open, newest first
void  FileHooks_Install();              ///< DllMain: CreateFile/ReadFile hooks (trace and data patches)
double Uptime();                        ///< seconds since the DLL was loaded
/** @brief Per-option counters of data-file patches. */
struct FilePatchStat { const char* option; const char* file; int opened, patched, already, mismatch; };
int   FileHooks_GetStats(const FilePatchStat** out);
extern double g_firstPresentAt;         ///< Uptime() of the first Present

// ---- unlocks.cpp ---------------------------------------------------------
void  Unlocks_ApplyXml();               ///< DllMain: edits the embedded DCoTESettings XML
void  Unlocks_InstallEarlyHook();       ///< DllMain: runs code patches when the game's CRT starts
void  Unlocks_ApplyCode();              ///< after decryption; idempotent
/** @brief One leaf element of the embedded XML. */
struct XmlSetting { std::string tag; std::string value; int occurrence; };
/** @brief Lists the XML's leaf elements as the game will read them (after the edits). */
int   Unlocks_ListXml(std::vector<XmlSetting>& out);

// ---- glyphs.cpp, glyphtext.cpp, ui2d.cpp, menubg.cpp, menuprompt.cpp -------------------
enum InputDevice { DEV_KEYBOARD = 0, DEV_PAD = 1 };
enum GlyphId { GLYPH_A, GLYPH_B, GLYPH_X, GLYPH_Y, GLYPH_LB, GLYPH_RB, GLYPH_LT, GLYPH_RT,
               GLYPH_START, GLYPH_BACK, GLYPH_LS, GLYPH_RS, GLYPH_LS_CLICK, GLYPH_RS_CLICK,
               GLYPH_DPAD, GLYPH_DPAD_UP, GLYPH_DPAD_DOWN, GLYPH_DPAD_LEFT, GLYPH_DPAD_RIGHT,
               GLYPH_ICON_PAD, GLYPH_ICON_KEYBOARD, GLYPH_COUNT };
InputDevice Input_Active();             ///< device whose prompts to show
void  Input_Note(InputDevice d);        ///< real input seen on a device
bool  Glyph_UV(GlyphId g, float uv[4]); ///< u0 v0 u1 v1 in the atlas
void* Glyph_Texture();                  ///< IDirect3DTexture9*, or null
void  Glyphs_Init(IDirect3DDevice9* dev);
bool  Glyphs_WantOverlay();             ///< the mode icon is showing (needs an ImGui frame)
void  Glyphs_DrawOverlay();             ///< inside an ImGui frame
void  GlyphText_InstallCodeHooks();     ///< text build and GetText hooks (after decryption)
const int kTextControllerLayout = 0x7F01;   ///< text id: "Controller Layout"
void  PadLayout_InstallCodeHooks();     ///< controller layout menu hooks (after decryption)
void  MenuDialog_InstallCodeHooks();    ///< Yes/No dialogs hide the menu behind them
void  MenuDialog_Tick();
bool  MenuDialog_CanBack();             ///< a dialog is open whose Escape answers "No"
void  SaveList_InstallCodeHooks();      ///< Load/Save list hooks (after decryption)
void  SaveList_Tick();                  ///< per frame: page keys on the Load/Save menus
bool  SaveList_WantOverlay();           ///< the page indicator is showing (needs an ImGui frame)
void  SaveList_DrawOverlay();           ///< inside an ImGui frame
void  PadLayout_Tick();
extern volatile DWORD g_layoutScreenSeen;
void  PadLayout_Set(int v);
const char* PadLayout_Name(int v);
void  GlyphText_Trace(int n);           ///< log the next n text builds
LONG  GlyphText_Builds();
void  GlyphText_OnDraw(void* font, unsigned slot, float x, float y, float xscale, unsigned colour);
bool  GlyphText_BackShown();            ///< a menu's Back row is on screen
void  GlyphText_FrameEnd();             ///< from Present
bool  GlyphText_Pending();              ///< glyphs queued this frame (moves them to the draw list)
void  GlyphText_DrawQueued();           ///< inside an ImGui frame
void  GlyphText_Stats(char* out, size_t n);
void  GlyphText_TraceIds(int n);        ///< log the next n GetText lookups
void  GlyphText_Alias(int from, int to); ///< dev: GetText(from) returns the text of 'to'
const char* GlyphText_Get(int id);      ///< the game's text for an id (through the GetText hook)
int   Glyph_ForAction(const char* action);  ///< "USE" / "#ESCAPE" -> GlyphId of the pad button, or -1

void  Ui2D_Install(IDirect3DDevice9* dev);   ///< 2D-layer shader hooks
void  Ui2D_FrameEnd();                  ///< from Present
bool  Ui2D_VideoFrame();                ///< this frame drew a full-screen video
void  Ui2D_Trace(int frames);           ///< log the next frames' draw calls
void  Ui2D_InstallCodeHooks();          ///< GUI renderer detours (after decryption)
/** @brief 2D layer counters. */
struct UiStats { bool hooked; };
extern UiStats g_ui;

void  MenuBg_Install(IDirect3DDevice9* dev);
void  MenuBg_OnLost();
void  MenuBg_NoteScene();
void  Ui2D_OpenDialog(int textId, int config);   ///< test aid, see ui2d.cpp
void  MenuBg_FrameEnd();
void  MenuBg_NoteText();
bool  MenuBg_Shown();                           ///< the Xbox picture was drawn this frame
void  MenuPrompt_InitFont();                    ///< menuprompt.cpp: after ImGui::CreateContext
void  MenuPrompt_InitTexture(IDirect3DDevice9* dev);
bool  MenuPrompt_Want();
void  MenuPrompt_Draw();                        ///< inside an ImGui frame
void  MenuBg_BeforeGui(IDirect3DDevice9* dev);   ///< menubg.cpp: Xbox menu picture

// ---- gamma.cpp (brightness in windowed mode) -------------------------
void  Gamma_OnSetRamp(const D3DGAMMARAMP* ramp);
void  Gamma_Apply(IDirect3DDevice9* dev);   ///< last pass before Present
bool  Gamma_RemapForDevice(const D3DGAMMARAMP* in, D3DGAMMARAMP* out);   ///< false = send the game's ramp unchanged
void  Gamma_ReapplyDevice(IDirect3DDevice9* dev);   ///< exclusive fullscreen: resend after the curve changed
void  D3D9_ForceLost();                      ///< test aid, see d3d9_hooks.cpp
void  Gamma_OnLost();                        ///< release device objects before Reset

// ---- graphics.cpp -------------------------------------------------------
/** @brief Anisotropy and MSAA statistics. */
struct GfxStats { int gameMsaa, msaa; DWORD maxAniso; };
extern GfxStats g_gfx;
void  Gfx_AdjustMsaa(IDirect3D9* d3d, UINT adapter, D3DPRESENT_PARAMETERS* pp);
void  Gfx_MapMsaa(D3DMULTISAMPLE_TYPE* m, DWORD* q);
void  Gfx_Install(IDirect3DDevice9* dev);

// ---- gamepad.cpp ---------------------------------------------------------
/** @brief What the pad contributes to the game's keyboard and mouse in one poll. */
struct PadOutput {
    bool  keys[256];
    bool  buttons[4];
    float dx, dy;
    bool  wheelUp, wheelDown;   ///< held; the DirectInput hook turns a new press into one wheel step
    bool  leanMode;             ///< `@LEANMODE` held (or latched with ~)
};
void  Pad_Poll(PadOutput& out);         ///< called from the DirectInput hooks
/** @brief Raw state of the connected pad. */
struct PadInfo { bool connected; int index; float lx, ly, rx, ry, lt, rt; WORD buttons; const char* api; };
PadInfo Pad_GetInfo();
/** @brief State of the speed, rumble and lean hooks. */
struct PadGameStats { bool speedHook, rumbleHook, curveLoaded; float moveScale; WORD motorL, motorR;
                      bool leanHook; float lean; };
extern PadGameStats g_padGame;
float Pad_MoveScale();                  ///< < 0 when the stick is not moving the player
float Pad_LeanAmount();                 ///< -1..1 analogue lean target, or NaN when the pad is not leaning
void  Pad_SetMotors(WORD left, WORD right);
void  PadGame_InstallCodeHooks();       ///< speed, rumble and lean detours (after decryption)
void  PadGame_Frame();                  ///< mixes the game's rumble sources once per frame
void  Pad_SetVirtual(bool on, WORD buttons, float lx, float ly, float rx, float ry, float lt, float rt);
int   KeyNameToCode(const char* name);  ///< DIK code, or 0x100+n for mouse button n, 0 = none
bool  KeyComboValid(const char* names); ///< e.g. "SPACE+RETURN"
const char* KeyCodeToName(int code);
const char* Pad_ActionKeyName(const char* action);   ///< "USE" -> the key the game binds to it
extern const char* const kPadSlotNames[Config::kPadSlots];
