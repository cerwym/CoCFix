/**
 * @file devcmd.cpp
 * @brief Developer command channel for automated testing without using the real mouse, keyboard or focus.
 *
 * Polled on the render thread from the Present hook. Commands are written one per line to
 * Engine\cocfix_cmd.txt, which is consumed and deleted. Results go to the log.
 *
 *     panel 0|1            overlay 0|1           limiter 0|1          fps <n>
 *     aspect 0|1           fovscale <f>          wait <ms>
 *     screenshot <name>    Engine\shots\<name>.bmp (half resolution)
 *     key <DIK hex> [ms]   hold a DirectInput key (synthetic, works in background)
 *     mouse <dx> <dy>      relative mouse motion over the next frame
 *     click <0-3> [ms]     hold a mouse button
 *     dump <hex addr> <n>  hex dump of game memory
 *     pad <hex buttons> [lx ly rx ry lt rt] | pad off   virtual XInput controller
 *     projstat             camera projection call counts and callers
 *     forcelost            report the device lost once; the game runs its own reset routine
 *     gammalost            release the brightness pass objects, as a device Reset does
 *     reslive              list Direct3D objects that would block a device Reset
 *     shaders              every named game shader (and replacement)
 *     lighting mode <pc|xbox|custom> | dump | rebuild | consts <VS prefix>
 */
#include "platform/common.h"
#include "features/lighting/shader_registry.h"
#include "features/lighting/lighting_manager.h"
#include "features/lighting/lighting_panel.h"
#include "features/graphics/brightness.h"
#include "game/addresses.h"
#if __has_include(<harness/cmdqueue.h>)
#define COCFIX_HAVE_HARNESS 1
#include <harness/cmdqueue.h>
#include <harness/d3d9_screenshot.h>
#endif
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <string>
#include <vector>


#ifdef COCFIX_HAVE_HARNESS
/** @brief Saves the back buffer as a BMP under shots\. */
static void SaveScreenshot(IDirect3DDevice9* dev, const std::string& name)
{
    const std::string err = harness::SaveBackBufferBmp(dev, g_dir + L"shots", name);
    if (err.empty()) Log("cmd: screenshot %s.bmp", name.c_str());
    else             Log("cmd: screenshot failed (%s)", err.c_str());
}

/** @brief Parses and runs one command line; logs the line when it was recognised. */
static void Execute(IDirect3DDevice9* dev, const std::string& line)
{
    char cmd[32] = {}, a[128] = {}, b[64] = {};
    int n = sscanf(line.c_str(), "%31s %127s %63s", cmd, a, b);
    if (n < 1) return;
    std::string c = cmd;
    if (c == "panel")          Panel_SetOpen(atoi(a) != 0);
    else if (c == "developer") Panel_SetDeveloper(atoi(a) != 0);
    else if (c == "uipointer") {   // uipointer x y [button]
        float x = 0, y = 0; int btn = -1;
        sscanf(line.c_str() + 9, "%f %f %d", &x, &y, &btn);
        Panel_UiPointer(x, y, btn);
    }
    else if (c == "uitext")    Panel_UiText(line.c_str() + line.find(' ') + 1);
    else if (c == "lightingeditor") lighting::LightingPanel::SetVisible(atoi(a) != 0);
    else if (c == "brightnesseditor") Brightness_SetVisible(atoi(a) != 0);
    else if (c == "overlay")   g_cfg.fpsOverlay = atoi(a) != 0;
    else if (c == "limiter")   g_cfg.limiterOn = atoi(a) != 0;
    else if (c == "fps")       g_cfg.targetFps = (float)atof(a);
    else if (c == "aspect")    g_cfg.aspectFix = atoi(a) != 0;
    else if (c == "fovscale")  g_cfg.fovScale = (float)atof(a);
    else if (c == "screenshot") SaveScreenshot(dev, n >= 2 ? a : "shot");
    else if (c == "key")       DInput_InjectKey(strtol(a, nullptr, 16), n >= 3 ? atoi(b) : 100);
    else if (c == "mouse")     DInput_InjectMouse(atoi(a), atoi(b));
    else if (c == "click")     DInput_InjectButton(atoi(a), n >= 3 ? atoi(b) : 100);
    else if (c == "dump") {    // dump <hex address> <bytes>, at most 4096
        uintptr_t at = strtoul(a, nullptr, 16);
        int len = n >= 3 ? atoi(b) : 64;
        if (len > 4096) len = 4096;
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((void*)at, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT) { Log("cmd: dump %08X not readable", (unsigned)at); return; }
        for (int off = 0; off < len; off += 32) {
            char hex[32 * 3 + 1] = {}, *p = hex;
            for (int i = 0; i < 32 && off + i < len; i++) p += sprintf(p, "%02X ", ((uint8_t*)at)[off + i]);
            Log("dump %08X: %s", (unsigned)(at + off), hex);
        }
    }
    else if (c == "pad") {     // pad off | pad <buttons hex> [lx ly rx ry lt rt]
        if (!strcmp(a, "off")) Pad_SetVirtual(false, 0, 0, 0, 0, 0, 0, 0);
        else {
            float v[6] = {};
            sscanf(line.c_str(), "%*s %*s %f %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]);
            Pad_SetVirtual(true, (WORD)strtoul(a, nullptr, 16), v[0], v[1], v[2], v[3], v[4], v[5]);
        }
    }
    else if (c == "pillarbox") g_cfg.uiPillarbox = atoi(a) != 0;
    else if (c == "aniso")     g_cfg.anisotropy = atoi(a);
    else if (c == "padmap") {
        static const char* acts[] = { "FORWARD", "BACKWARD", "STRAFELEFT", "STRAFERIGHT", "USE", "CROUCH", "JUMP",
            "AIM", "FIRE", "RELOAD", "INVENTORY", "QUICKHEAL", "SKIP", "SNEAK", "LEANLEFT", "LEANRIGHT",
            "LOOKSTRAFE", "HIDEWEAPON", "PREVWEAPON", "NEXTWEAPON", "WEAPON1", "LEANMODE" };
        for (auto a : acts) Log("cmd: action %-11s -> %s", a, Pad_ActionKeyName(a));
        for (int i = 0; i < Config::kPadSlots; i++) Log("cmd: pad %-11s = %s", kPadSlotNames[i], g_cfg.padMap[i].c_str());
    }
    else if (c == "glyphs")    g_cfg.glyphMode = atoi(a);
    else if (c == "texttrace") GlyphText_Trace(n >= 2 ? atoi(a) : 50);
    else if (c == "textalias") GlyphText_Alias(strtol(a, nullptr, 16), strtol(b, nullptr, 16));
    else if (c == "idtrace")   GlyphText_TraceIds(n >= 2 ? atoi(a) : 50);
    else if (c == "findtext") {   // findtext <word>: every text id whose string contains it
        std::string w = line.substr(line.find(' ') + 1); int hits = 0;
        for (int id = 0; id < 0x8000 && hits < 60; id++) {
            const char* t = GlyphText_Get(id);
            if (t && strstr(t, w.c_str())) { Log("cmd: text 0x%X = \"%.90s\"", id, t); hits++; }
        }
    }
    else if (c == "gettext")   { const char* t = GlyphText_Get(strtol(a, nullptr, 16)); Log("cmd: text %s = \"%.120s\"", a, t ? t : "(null)"); }
    else if (c == "textstat")  { char t[160]; GlyphText_Stats(t, sizeof t); Log("cmd: text %s", t); }
    else if (c == "padstat")
        Log("cmd: pad move scale %.2f, motors %u/%u, lean %.2f (pad %.2f)",
            g_padGame.moveScale, g_padGame.motorL, g_padGame.motorR, g_padGame.lean, Pad_LeanAmount());
    else if (c == "trace2d")   Ui2D_Trace(n >= 2 ? atoi(a) : 1);
    else if (c == "find") {    // find <int>: aligned dwords and floats equal to it in writable memory
        long want = atol(a); float wf = (float)want; int hits = 0;
        uint8_t* p = nullptr; MEMORY_BASIC_INFORMATION mbi;
        while (hits < 300 && VirtualQuery(p, &mbi, sizeof mbi)) {
            if (mbi.State == MEM_COMMIT && (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)) && !(mbi.Protect & PAGE_GUARD)) {
                uint32_t* q = (uint32_t*)mbi.BaseAddress; size_t nq = mbi.RegionSize / 4;
                for (size_t i = 0; i < nq && hits < 300; i++) {
                    if ((long)q[i] == want) { Log("find %08X int", (unsigned)(uintptr_t)&q[i]); hits++; }
                    else if (*(float*)&q[i] == wf) { Log("find %08X float", (unsigned)(uintptr_t)&q[i]); hits++; }
                }
            }
            p = (uint8_t*)mbi.BaseAddress + mbi.RegionSize;
            if ((uintptr_t)p >= 0x7FFF0000) break;   // end of the 2 GB user address space
        }
        Log("find %ld: %d hits", want, hits);
    }
    else if (c == "poke") {    // poke <hex addr> <value> [f]
        uintptr_t at = strtoul(a, nullptr, 16);
        char t[8] = {}; double val = 0;
        sscanf(line.c_str(), "%*s %*s %lf %7s", &val, t);
        if (t[0] == 'f') { float f = (float)val; WriteBytes(at, &f, 4); } else { int32_t i = (int32_t)val; WriteBytes(at, &i, 4); }
    }
    else if (c == "shaders")   lighting::ShaderRegistry::Get().LogNames();
    else if (c == "lighting") {   // lighting mode pc|xbox|custom | dump | rebuild | consts <VS name prefix>
        std::string sub = a;
        lighting::Mode m;
        if (sub == "mode" && lighting::ParseMode(b, m)) lighting::LightingManager::Get().SetMode(m);
        else if (sub == "dump") lighting::LightingManager::Get().LogState();
        else if (sub == "rebuild") {   // a saved custom profile is re-read first so disk edits apply
            auto& lm = lighting::LightingManager::Get();
            std::string err;
            if (lm.GetMode() == lighting::Mode::Custom && lm.HasCustom() && !lm.CustomModified() && !lm.SelectCustom(std::string(lm.CustomName()), err))
                Log("lighting: reload of %s failed: %s", lm.CustomName().c_str(), err.c_str());
            lm.RebuildNow();
        }
        else if (sub == "consts") lighting::ShaderRegistry::Get().ProbeVertexConstants(n >= 3 ? b : "Movable_VertexLight_PN");
        else { Log("cmd: lighting mode <pc|xbox|custom> | dump | rebuild | consts <VS name prefix>"); return; }
    }
    else if (c == "projstat") {
        Log("cmd: projection fov in %.3f out %.3f aspect in %.4f out %.4f",
            g_proj.lastFovIn, g_proj.lastFovOut, g_proj.lastAspIn, g_proj.lastAspOut);
    }
    else if (c == "textrange") {   // log the game's text for ids a..b
        int lo = (int)strtol(a, nullptr, 0), hi = (int)strtol(b, nullptr, 0);
        for (int i = lo; i <= hi && i - lo < 400; ++i) { const char* t = GlyphText_Get(i); if (t && *t) Log("text 0x%X: %.90s", i, t); }
    }
    else if (c == "savemenu") {   // opens the in-game Save screen as a save point does (test of the save list)
        static const uint8_t kOpen[] = { 0x6A, 0x00, 0x6A, 0x02, 0x68, 0xF8, 0xBF, 0x62, 0x00 };
        if (!CheckBytes(game::addr::SaveMenuOpen, kOpen, sizeof kOpen)) { Log("cmd: savemenu: code differs"); return; }
        reinterpret_cast<void(__cdecl*)()>(game::addr::SaveMenuOpen)();
    }
    else if (c == "dialog")    Ui2D_OpenDialog((int)strtol(a, nullptr, 0), n >= 3 ? atoi(b) : 0);
    else if (c == "forcelost") { D3D9_ForceLost(); Log("cmd: forcing a device-lost cycle"); }
    else if (c == "gammalost") { Gamma_OnLost(); Log("cmd: gamma pass objects released (as on a device Reset); they are rebuilt on the next frame"); }
    else if (c == "reslive")   ResTrack_LogLive("on request");
    else if (c == "crash")     { Log("cmd: crash (test of the crash handler)"); *(volatile int*)(uintptr_t)0x10 = 1; }
    else { Log("cmd: unknown '%s'", line.c_str()); return; }
    Log("cmd: %s", line.c_str());
}

/** @brief Polls the command file and runs queued commands. */
void DevCmd_Tick(IDirect3DDevice9* dev)
{
    static harness::CommandQueue queue(g_dir + L"cocfix_cmd.txt");
    queue.Tick([dev](const std::string& line) { Execute(dev, line); return true; });
}
#else
void DevCmd_Tick(IDirect3DDevice9*) {}   // built without game-harness: no command channel
#endif
