/**
 * @file config.cpp
 * @brief Engine\cocfix.ini load and save, using the Win32 profile API (also works under Wine/Proton).
 *
 * Every option is described once in kOpts; loading, saving and defaults all derive from that table.
 */
#include "platform/common.h"
#include "platform/config_rows.h"
#include <cstddef>
#include <cstdio>
#include <cstdlib>

Config g_cfg;

Config::Config()
{
    // Gamepad defaults (slot order: kPadSlotNames in gamepad.cpp), taken from the Xbox version's
    // "Controller Configuration 1". "@ACTION" presses the key the game currently binds to that
    // action (Options > Controls), so rebinding keys does not break the pad. The Xbox White and
    // Black buttons (quick heal, inventory) are on LB and RB. RETURN and the arrow keys are
    // unbound in the game, so A and the D-pad also drive the menus.
    static const char* def[kPadSlots] = {
        "@USE+RETURN",  // A        action / open / use (menu confirm)
        "@CROUCH",      // B        crouch
        "@JUMP",        // X        jump
        "@RELOAD",      // Y        reload
        "@QUICKHEAL",   // LB       (Xbox White) quick heal
        "@INVENTORY",   // RB       (Xbox Black) inventory
        "@AIM",         // LT       aim
        "@FIRE",        // RT       attack / fire
        "@SKIP",        // Back     skip
        "ESCAPE",       // Start    pause / in-game menu
        "~@LEANMODE",   // LS click lean mode: the stick's sideways tilt leans instead of strafing
        "~@SNEAK",      // RS click sneak mode (toggle)
        "@HIDEWEAPON+UP", "@HIDEWEAPON+DOWN",     // D-pad: ready / lower weapon
        "@PREVWEAPON+LEFT", "@NEXTWEAPON+RIGHT",  //        cycle weapons
        "@FORWARD", "@BACKWARD", "@STRAFELEFT", "@STRAFERIGHT",   // left stick
        "",                                       // full tilt
    };
    for (int i = 0; i < kPadSlots; i++) padMap[i] = def[i];
}

/** @brief Full path of cocfix.ini. */
static std::wstring IniPath() { return g_dir + L"cocfix.ini"; }
/** @brief IniPath() in the ANSI code page, for the profile API. */
static std::string IniPathA()
{
    char path[MAX_PATH];
    WideCharToMultiByte(CP_ACP, 0, IniPath().c_str(), -1, path, MAX_PATH, nullptr, nullptr);
    return path;
}

/** @brief Storage type of an option. */
enum OptType { T_BOOL, T_INT, T_HEX, T_FLOAT, T_STR };
/** @brief One ini option: section, key, type, offset in Config, help comment (may be null) and apply mode. */
struct Opt { const char* sec; const char* key; OptType t; size_t off; const char* help; Apply apply; };
#define O(field) offsetof(Config, field)

/// All options. Section order here is the order in the written file.
static const Opt kOpts[] = {
    { "General", "PanelKey", T_HEX, O(panelKey), "Virtual-key code that opens the dev panel (0x79 = F10, 0x7A = F11, 0x24 = Home)." },
    { "General", "FpsOverlay", T_BOOL, O(fpsOverlay), "Small FPS counter in the corner while the panel is closed." },
    { "General", "ShowPacing", T_BOOL, O(showPacing), "Frame-time graph under the FPS counter." },
    { "General", "ShowLog", T_BOOL, O(showLog), "Show the log on screen." },

    { "FrameLimiter", "Enabled", T_BOOL, O(limiterOn), "The engine is unstable above 60 fps (scripted crashes, softlocks). Keep 60 unless testing." },
    { "FrameLimiter", "TargetFPS", T_FLOAT, O(targetFps), nullptr },

    { "Display", "Resolution", T_STR, O(resolution), "desktop | game (keep the launcher's choice) | WxH, e.g. 2560x1080", Apply::IniOnly },
    { "Display", "RefreshRate", T_STR, O(refresh), "desktop | game | max | <Hz>. Exclusive fullscreen only, which is no longer offered (no effect).", Apply::IniOnly },
    { "Display", "VSync", T_INT, O(vsync), "0 = off (game default), 1 = on, -1 = leave as the game sets it.", Apply::IniOnly },

    { "Widescreen", "AspectFix", T_BOOL, O(aspectFix), "Replace the game's hard-coded 4:3 aspect with the real screen aspect (Hor+)." },
    { "Widescreen", "FovScale", T_FLOAT, O(fovScale), "Multiplier on the game's vertical field of view (1.0 = original)." },
    { "Widescreen", "CursorScale", T_FLOAT, O(cursorScale), "Size of the menu mouse cursor: 0 = automatic (grows with resolution above 720p), 1 = the game's tiny 32 px cursor, 2 = double, ..." },
    { "Widescreen", "PillarboxVideos", T_BOOL, O(pillarboxVideos), "Show the 4:3 videos (intros, cutscene movies) with black bars instead of stretched." },
    { "Widescreen", "UiPillarbox", T_BOOL, O(uiPillarbox), "Draw menus, HUD and text in a centred 4:3 area instead of stretching them (also fixes the inventory above 3276 px)." },
    { "Audio", "Surround", T_BOOL, O(audioSurround), "0 = Stereo, 1 = 5.1 surround. Change in Options > Game Options; takes effect on restart.", Apply::RestartAudio },
    { "Lighting", "Mode", T_STR, O(lightingMode), "World and character lighting (also in the game: Options > Video > Lighting):\n; PC = the Steam shaders, Xbox = the Xbox version's lighting (default), Custom = your profile." },
    { "Lighting", "CustomProfile", T_STR, O(lightingProfile), "Profile folder under Engine\\cocfix_lighting used by Custom (edit it in the Lighting window)." },
    { "Lighting", "PanelKey", T_HEX, O(lightingPanelKey), "Virtual-key code that opens the Lighting window directly (0 = none; it is also in the F10 panel)." },

    { "Unlocks", "DebugMenu", T_BOOL, O(debugMenu), "F1 debug menu (DCoTEPatch feature).", Apply::IniOnly },
    { "Unlocks", "DevConsole", T_BOOL, O(devConsole), "Leave 'release mode' (allows the developer console / dev cheats).", Apply::IniOnly },
    { "Unlocks", "GodMode", T_BOOL, O(godMode), "God mode.", Apply::IniOnly },
    { "Unlocks", "StartInFlyMode", T_BOOL, O(startInFlyMode), "The debug menu can toggle fly mode at will.", Apply::IniOnly },
    { "Unlocks", "ReachArm", T_BOOL, O(reachArm), "Enable the dropped 'reach arm' feature.", Apply::IniOnly },
    { "Unlocks", "PickStartMap", T_BOOL, O(pickStartMap), "Choose the start map when starting a new game.", Apply::IniOnly },
    { "Unlocks", "SkipIntroVideos", T_BOOL, O(skipIntroVideos), "Skip all startup videos.", Apply::IniOnly },
    { "Unlocks", "AllowLegalSkip", T_BOOL, O(allowLegalSkip), "Let the legal video be skipped like the others.", Apply::IniOnly },
    { "Unlocks", "UnlockAllContent", T_BOOL, O(unlockAllContent), "Unlock all bonus content (no debug menu needed, unlike DCoTEPatch).", Apply::IniOnly },
    { "Unlocks", "InfiniteAmmo", T_BOOL, O(infiniteAmmo), "Inventory counts never go down (ammo and consumables).", Apply::IniOnly },
    { "Unlocks", "NoFilmEffects", T_BOOL, O(noFilmEffects), "Disable film grain / letterbox in cutscenes.", Apply::IniOnly },
    { "Unlocks", "GiveAllWeapons", T_BOOL, O(giveAllWeapons), "Give all weapons at the start of each level.", Apply::IniOnly },
    { "Unlocks", "UnlockDifficulty", T_BOOL, O(unlockDifficulty), "Unlock all difficulty levels.", Apply::IniOnly },
    { "Unlocks", "UnlockCinematics", T_BOOL, O(unlockCinematics), "Unlock all cinematics.", Apply::IniOnly },
    { "Unlocks", "ExtendedEndMovie", T_BOOL, O(extendedEndMovie), "Always show the extended end movie.", Apply::IniOnly },
    { "Unlocks", "DoubleEscapeTime", T_BOOL, O(doubleEscapeTime), "Double the timers of the air-filled tunnels escape sequence.", Apply::IniOnly },

    { "Fixes", "BlueLightShader", T_BOOL, O(blueLightShader), "Guzz's shader fix: the sorcerer 'blue light' fight on the boat completes normally.", Apply::IniOnly },
    { "Fixes", "SkyboxShader", T_BOOL, O(skyboxShader), "Guzz's skydome shader fix.", Apply::IniOnly },
    { "Fixes", "BlueLightScript", T_BOOL, O(blueLightScript), "Old workaround: treat the sorcerers as killed after the 3rd wave (not needed with the shader fix).", Apply::IniOnly },

    { "Fixes", "DialogHidesMenu", T_BOOL, O(dialogHidesMenu), "Yes/No questions (quit, overwrite) hide the menu behind them.", Apply::IniOnly },
    { "Fixes", "SaveList", T_BOOL, O(saveList), "Load/Save menus list every save, newest first (PgUp/PgDn or LB/RB).", Apply::IniOnly },
    { "Fixes", "RainVertexFix", T_BOOL, O(rainVertexFix), "Apply the GOG exe's rain/particle vertex fix (AMD GPUs; 0 -> 1.0 at four sites).", Apply::IniOnly },

    { "Graphics", "Anisotropy", T_INT, O(anisotropy), "Anisotropic texture filtering level: 0 = game's filtering, 2, 4, 8 or 16." },
    { "Graphics", "Msaa", T_INT, O(msaa), "Antialiasing samples: 0 = the game's setting (its launcher, max 4x), or 2, 4, 8 to override.", Apply::IniOnly },
    { "Graphics", "BrightnessCurve", T_STR, O(brightnessCurve), "What the game's Brightness slider notches look like: PC (default) | Xbox (the Xbox build's curve, darker at the same notch) | Custom (your curve, edit it in the Brightness window)." },
    { "Graphics", "BrightnessProfile", T_STR, O(brightnessProfile), "Curve file under Engine\\cocfix_brightness used by Custom." },
    { "Graphics", "MenuBackground", T_BOOL, O(menuBackground), "Draw the Xbox version's painted menu background (MainMenu/SEPIA_OVERLAY.TGA, built in) behind the main menu and options." },
    { "Gamepad", "MenuPrompts", T_BOOL, O(menuPrompts), "Xbox 'Move / Select' prompt bar on the menus while a controller is in use." },
    { "Gamepad", "Enabled", T_BOOL, O(padEnabled), "Controller (Xbox, PlayStation, Switch, Steam Controller and others SDL knows).\n; Each button presses a game action or a key:\n;   @ACTION = whatever key the game binds to it in Options > Controls: FORWARD BACKWARD STRAFELEFT\n;             STRAFERIGHT USE CROUCH JUMP AIM FIRE RELOAD INVENTORY QUICKHEAL SKIP SNEAK LEANLEFT\n;             LEANRIGHT LOOKSTRAFE HIDEWEAPON PREVWEAPON NEXTWEAPON WEAPON1..WEAPON8\n;   @LEANMODE = the Xbox lean mode: while held (or toggled with ~), the left stick\'s sideways\n;             tilt leans by that much instead of strafing\n;   KEY     = a DirectInput key name (SPACE, E, RETURN, ESCAPE, UP, MOUSE1, WHEELUP, ...)\n; Join several with +. A leading ~ makes the button a toggle. Empty = unused.\n; Defaults: the Xbox version's controller configuration 1 (White/Black buttons on LB/RB)." },
    { "Gamepad", "Deadzone", T_FLOAT, O(padDeadzone), nullptr },
    { "Gamepad", "LookSpeed", T_FLOAT, O(lookSpeed), nullptr },
    { "Gamepad", "LookCurve", T_FLOAT, O(lookCurve), "Right-stick response exponent (1 = linear, 2 = fine aim near the centre)." },
    { "Gamepad", "InvertY", T_BOOL, O(invertY), nullptr },
    { "Gamepad", "TriggerPoint", T_FLOAT, O(triggerPoint), nullptr },
    { "Gamepad", "AnalogMove", T_BOOL, O(analogMove), "Left stick sets the walking speed through the game's original Xbox stick curve (IoTables/LeftStickForward.iot)." },
    { "Gamepad", "RumbleStrength", T_FLOAT, O(rumbleStrength), "Vibration strength (0 = off, 1 = as on the Xbox, up to 2)." },
    { "Gamepad", "Layout", T_INT, O(padLayout), "Xbox controller layout (also in the game: Options > Controller Options > Controller Layout): 0 = Cthulhu Type 1, 1 = Alternate Type 1 (left stick moves and turns, right stick strafes and looks), 2 = Cthulhu Type 2 (LT jumps, X toggles aim), 3 = Alternate Type 2." },
    { "Gamepad", "Glyphs", T_INT, O(glyphMode), "Button prompts: 0 = follow the device used last, 1 = always keyboard, 2 = always controller." },
    { "Gamepad", "Rumble", T_BOOL, O(rumble), "Vibration from the game's own rumble events (heartbeat, weapons, scripted shakes)." },

    { "Crash", "Handler", T_BOOL, O(crashHandler), "On a crash: restore the desktop, write Engine\\crashes\\crash-*.txt and say what happened.", Apply::IniOnly },
    { "Crash", "Minidump", T_BOOL, O(crashDump), "Also write a small .dmp next to the report (useful for bug reports).", Apply::IniOnly },
    { "Crash", "ShowMessage", T_BOOL, O(crashMessage), "Show a message box after a crash.", Apply::IniOnly },
    { "Crash", "SingleCore", T_BOOL, O(singleCore), "Run on one CPU core (old crash workaround; can cost frame rate)." },

    { "Dev", "DevCommands", T_BOOL, O(devCommands), "Test harness: run commands written to Engine\\cocfix_cmd.txt (for automated testing).", Apply::IniOnly },
    { "Dev", "ReturnFocus", T_BOOL, O(returnFocus), "Give keyboard focus back to the previously active window when the game starts.", Apply::IniOnly },
    { "Dev", "MemWatchMs", T_INT, O(memWatchMs), "Address-space sample period in ms for the crash report and panel; 0 = off.", Apply::IniOnly },
    { "Dev", "FrameTrace", T_BOOL, O(frameTrace), "Write each frame's timing split (game/file-io/overlay/limiter/present, ms) to cocfix_frames.csv.", Apply::IniOnly },
    { "Dev", "AudioTrace", T_BOOL, O(audioTrace), "Log FMOD sound loads, plays, stops and any failures (audio diagnosis).", Apply::IniOnly },
    { "Dev", "StartupTrace", T_BOOL, O(startupTrace), "Log file opens, loads and stalls during the first minute (startup analysis).", Apply::IniOnly },
};
#undef O

/** @brief Number of rows in the option table. */
size_t ConfigRowCount() { return sizeof kOpts / sizeof kOpts[0]; }
/** @brief Row @p i of the option table. */
ConfigRowInfo ConfigRow(size_t i) { const Opt& o = kOpts[i]; return { o.sec, o.key, o.help, o.apply }; }

/// ini key of each gamepad slot, in Config::padMap order.
static const char* kPadKeys[Config::kPadSlots] = {
    "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Back", "Start", "LS", "RS",
    "DPadUp", "DPadDown", "DPadLeft", "DPadRight", "StickUp", "StickDown", "StickLeft", "StickRight", "StickRun",
};

/** @brief Reads a string key, stripping trailing comments; returns @p def if the key is absent. */
static std::string GetStr(const char* sec, const char* key, const std::string& def, const std::string& path)
{
    char buf[512];
    GetPrivateProfileStringA(sec, key, "\x01", buf, sizeof buf, path.c_str());
    if (buf[0] == '\x01' && !buf[1]) return def;            // key absent
    std::string s(buf);
    size_t c = s.find_first_of(";#");                       // strip trailing comments
    if (c != std::string::npos) s.resize(c);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    return s;
}

/** @brief Formats the option's current value from @p c for the ini file. */
static std::string Fmt(const Opt& o, const Config& c)
{
    const char* p = (const char*)&c + o.off;
    char b[64];
    switch (o.t) {
    case T_BOOL:  return *(const bool*)p ? "1" : "0";
    case T_INT:   snprintf(b, sizeof b, "%d", *(const int*)p); return b;
    case T_HEX:   snprintf(b, sizeof b, "0x%02X", *(const int*)p); return b;
    case T_FLOAT: snprintf(b, sizeof b, "%.3f", *(const float*)p); return b;
    case T_STR:   return *(const std::string*)p;
    }
    return "";
}

/** @brief Parses @p v into the option's field in @p c. */
static void Parse(const Opt& o, Config& c, const std::string& v)
{
    char* p = (char*)&c + o.off;
    switch (o.t) {
    case T_BOOL:  *(bool*)p = strtol(v.c_str(), nullptr, 0) != 0; break;
    case T_INT:
    case T_HEX:   *(int*)p = (int)strtol(v.c_str(), nullptr, 0); break;
    case T_FLOAT: *(float*)p = (float)atof(v.c_str()); break;
    case T_STR:   *(std::string*)p = v; break;
    }
}

/** @brief Writes g_cfg to cocfix.ini, with each option's help text as a comment. */
void ConfigSave()
{
    FILE* f = _wfopen(IniPath().c_str(), L"w");
    if (!f) { Log("config: cannot write cocfix.ini"); return; }
    fprintf(f, "; CoCFix %s settings. Edit here or use the in-game panel (default key F10) and press Save.\n",
            COCFIX_VERSION);
    const char* sec = nullptr;
    for (const Opt& o : kOpts) {
        if (!sec || strcmp(sec, o.sec) != 0) {
            sec = o.sec;
            fprintf(f, "\n[%s]\n", sec);
            if (!strcmp(sec, "General")) fprintf(f, "ConfigVersion=%d\n", COCFIX_CONFIG_VERSION);
        }
        if (o.help) fprintf(f, "; %s\n", o.help);
        fprintf(f, "%s=%s\n", o.key, Fmt(o, g_cfg).c_str());
        if (!strcmp(o.sec, "Gamepad") && !strcmp(o.key, "Rumble")) {
            for (int i = 0; i < Config::kPadSlots; i++)
                fprintf(f, "%s=%s\n", kPadKeys[i], g_cfg.padMap[i].c_str());
        }
    }
    // Last: a section written between rows would take the following rows of the previous section.
    fprintf(f, "\n[GameSettings]\n"
               "; Override any value of the game's embedded DCoTESettings XML, applied at game start.\n"
               "; Tag=value changes the first <Tag>; Tag#2=value the second one, and so on.\n"
               "; The new value must fit in the original text (numbers are reformatted to fit).\n"
               "; Examples:  MoveSpeedWalk=420   FieldOfVision=60   MaximumBandages=20\n");
    for (auto& kv : g_cfg.gameSettings) fprintf(f, "%s=%s\n", kv.first.c_str(), kv.second.c_str());
    fclose(f);
    Log("config: saved cocfix.ini");
}

/** @brief Loads cocfix.ini into g_cfg: defaults for missing keys, version migration, range checks. */
void ConfigLoad()
{
    std::string path = IniPathA();
    Config d;
    if (GetFileAttributesW(IniPath().c_str()) == INVALID_FILE_ATTRIBUTES) {
        Log("config: cocfix.ini not found, writing defaults");
        g_cfg = d;
        ConfigSave();
    }
    int ver = (int)strtol(GetStr("General", "ConfigVersion", "0", path).c_str(), nullptr, 0);
    Config c = d;
    for (const Opt& o : kOpts) {
        std::string v = GetStr(o.sec, o.key, Fmt(o, d), path);
        if (v.empty() && o.t != T_STR) v = Fmt(o, d);
        Parse(o, c, v);
    }
    for (int i = 0; i < Config::kPadSlots; i++) c.padMap[i] = GetStr("Gamepad", kPadKeys[i], d.padMap[i], path);

    // [GameSettings]: take every key=value line of the section.
    std::vector<char> sec(32768);
    DWORD n = GetPrivateProfileSectionA("GameSettings", sec.data(), (DWORD)sec.size(), path.c_str());
    for (const char* p = sec.data(); p < sec.data() + n && *p; p += strlen(p) + 1) {
        std::string line(p);
        size_t eq = line.find('=');
        if (line.empty() || line[0] == ';' || line[0] == '#' || eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        size_t c2 = v.find_first_of(";#");
        if (c2 != std::string::npos) v.resize(c2);
        while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
        while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.pop_back();
        if (k.empty()) continue;
        // Older builds wrote [GameSettings] in the middle of [Fixes], so the Fixes rows after it
        // landed here. Such a key is a CoCFix option, not a game setting: use it for its option
        // when [Fixes] does not have it, and drop it from the overrides.
        const Opt* stray = nullptr;
        for (const Opt& o : kOpts) if (!strcmp(o.sec, "Fixes") && !_stricmp(o.key, k.c_str())) stray = &o;
        if (stray) {
            if (GetStr("Fixes", stray->key, "\x01", path) == "\x01") Parse(*stray, c, v);
            continue;
        }
        c.gameSettings.push_back({ k, v });
    }

    bool migrate = ver < COCFIX_CONFIG_VERSION;
    if (migrate && ver < 5) {   // v0.7 and older: reset to the Xbox layout expressed as game actions
        for (int i = 0; i < Config::kPadSlots; i++) c.padMap[i] = d.padMap[i];
        Log("config: gamepad buttons reset to the Xbox layout (actions follow the game's key bindings)");
    }
    if (migrate && ver < 6 && c.padMap[10].empty()) {   // LS click was unassigned before config version 6
        c.padMap[10] = d.padMap[10];
        Log("config: LS click set to the Xbox lean mode (%s)", c.padMap[10].c_str());
    }
    if (c.targetFps < 10) c.targetFps = 10;
    if (c.fovScale < 0.5f || c.fovScale > 2.0f) c.fovScale = 1.0f;
    if (c.anisotropy < 0 || c.anisotropy > 16) c.anisotropy = 16;
    if (c.msaa < 0 || c.msaa > 16) c.msaa = 0;
    if (c.glyphMode < 0 || c.glyphMode > 2) c.glyphMode = 0;
    if (c.padLayout < 0 || c.padLayout > 3) c.padLayout = 0;
    if (c.padDeadzone < 0 || c.padDeadzone > 0.9f) c.padDeadzone = d.padDeadzone;
    if (c.rumbleStrength < 0 || c.rumbleStrength > 2.0f) c.rumbleStrength = 1.0f;
    if (c.lookCurve < 0.5f || c.lookCurve > 4.0f) c.lookCurve = d.lookCurve;
    g_cfg = c;
    if (migrate) ConfigSave();   // add new keys, keep the user's values

    Log("config: limiter=%d@%.1f res=%s hz=%s vsync=%d windowed=%d aspect=%d fov=%.3f pad=%d crash=%d dev=%d trace=%d",
        g_cfg.limiterOn, g_cfg.targetFps, g_cfg.resolution.c_str(), g_cfg.refresh.c_str(), g_cfg.vsync,
        g_cfg.windowed, g_cfg.aspectFix, g_cfg.fovScale, g_cfg.padEnabled, g_cfg.crashHandler,
        g_cfg.devCommands, g_cfg.startupTrace);
    std::string on;
    for (const Opt& o : kOpts)
        if ((!strcmp(o.sec, "Unlocks") || !strcmp(o.sec, "Fixes")) && *(const bool*)((const char*)&g_cfg + o.off))
            on += std::string(on.empty() ? "" : " ") + o.key;
    Log("config: unlocks/fixes on: %s; %zu game-setting overrides", on.empty() ? "(none)" : on.c_str(),
        g_cfg.gameSettings.size());
}
