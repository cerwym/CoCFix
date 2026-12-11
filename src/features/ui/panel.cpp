/**
 * @file panel.cpp
 * @brief Dear ImGui settings and status panel, drawn from the Present hook.
 *
 * Window messages are captured by subclassing the game window and queued, then replayed to ImGui
 * on the render thread, which may differ from the window procedure's thread. While the panel is
 * open the game's DirectInput devices are blocked.
 */
#include "platform/common.h"
#include "features/audio/audio.h"
#include "imgui.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"
#include "features/lighting/lighting_panel.h"
#include "features/ui/widgets.h"
#include "features/graphics/brightness.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static bool s_init = false;
static std::atomic<bool> s_open{false};
static std::atomic<bool> s_toggle{false};
static std::atomic<bool> s_lightToggle{false};
static std::atomic<bool> s_mainShown{false};
static bool s_devShown = false;
static WNDPROC s_origWndProc = nullptr;
static CRITICAL_SECTION s_qcs;
struct QMsg { UINT m; WPARAM w; LPARAM l; };
static std::vector<QMsg> s_queue;
static std::string s_imguiIni;
static float s_scale = 1.0f;
static DWORD s_wndThread = 0;

/** @brief True while any ImGui window captures input. */
bool Panel_IsOpen() { return s_open; }
/** @brief Requests that the main panel be shown or hidden; applied on the next frame. */
void Panel_SetOpen(bool open) { if (open != s_mainShown) s_toggle = true; }

static std::atomic<bool> s_uiActive{false};
static std::atomic<float> s_uiX{0}, s_uiY{0};
static std::atomic<int> s_uiButton{0};
static std::string s_uiText;

/** @brief Test aid: ImGui pointer position and left button state, overriding the real cursor. */
void Panel_UiPointer(float x, float y, int button)
{
    s_uiX = x; s_uiY = y;
    if (button >= 0) s_uiButton = button;
    s_uiActive = true;
}

/** @brief Test aid: queues characters for the focused ImGui text field. */
void Panel_UiText(const char* utf8) { s_uiText += utf8; }

/** @brief Shows or hides the developer window. */
void Panel_SetDeveloper(bool on) { s_devShown = on; }

/** @brief True for mouse, keyboard, raw-input and set-cursor messages. */
static bool IsInputMsg(UINT m)
{
    return (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || (m >= WM_KEYFIRST && m <= WM_KEYLAST) ||
           m == WM_INPUT || m == WM_SETCURSOR;
}

/**
 * @brief Subclass window procedure for the game window.
 *
 * Handles the panel toggle keys, queues messages for ImGui and hides them from the game while
 * the panel is open.
 */
static LRESULT CALLBACK PanelWndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    s_wndThread = GetCurrentThreadId();
    // The game window has no menu, so Windows beeps for Alt+key and menu-mnemonic messages that
    // reach DefWindowProc. Swallow them; Alt+F4 still closes (WM_SYSKEYDOWN -> SC_CLOSE).
    if (m == WM_SYSCHAR || m == WM_MENUCHAR || (m == WM_SYSCOMMAND && (w & 0xFFF0) == SC_KEYMENU)) {
        static unsigned s_seen = 0;
        unsigned bit = m == WM_SYSCHAR ? 1u : m == WM_MENUCHAR ? 2u : 4u;
        if (!(s_seen & bit)) { s_seen |= bit; Log("wnd: %s swallowed so Windows does not beep", m == WM_SYSCHAR ? "WM_SYSCHAR" : m == WM_MENUCHAR ? "WM_MENUCHAR" : "SC_KEYMENU"); }
        return m == WM_MENUCHAR ? MAKELRESULT(0, MNC_CLOSE) : 0;
    }
    if ((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) && w == (WPARAM)g_cfg.panelKey) {
        if (!(l & (1 << 30))) s_toggle = true;          // ignore auto-repeat
        return 0;
    }
    if ((m == WM_KEYUP || m == WM_SYSKEYUP) && w == (WPARAM)g_cfg.panelKey) return 0;

    if (g_cfg.lightingPanelKey && w == static_cast<WPARAM>(g_cfg.lightingPanelKey) &&
        (m == WM_KEYDOWN || m == WM_SYSKEYDOWN || m == WM_KEYUP || m == WM_SYSKEYUP)) {
        if ((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) && !(l & (1 << 30))) s_lightToggle = true;
        return 0;
    }

    bool forward = s_open && IsInputMsg(m);
    if (forward || m == WM_SETFOCUS || m == WM_KILLFOCUS) {
        EnterCriticalSection(&s_qcs);
        if (s_queue.size() < 4096) s_queue.push_back({ m, w, l });
        LeaveCriticalSection(&s_qcs);
    }
    if (forward) {
        if (m == WM_SETCURSOR) { SetCursor(nullptr); return TRUE; }   // ImGui draws the cursor
        return 0;                                                      // swallow for the game
    }
    return CallWindowProcA(s_origWndProc, h, m, w, l);
}

/** @brief Creates the ImGui context and backends and subclasses the game window. */
void Panel_Init(IDirect3DDevice9* dev, HWND hwnd)
{
    if (s_init || !dev || !hwnd) return;
    InitializeCriticalSection(&s_qcs);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    MenuPrompt_InitFont();
    char dir[MAX_PATH];
    WideCharToMultiByte(CP_ACP, 0, g_dir.c_str(), -1, dir, MAX_PATH, nullptr, nullptr);
    s_imguiIni = std::string(dir) + "cocfix_imgui.ini";
    io.IniFilename = s_imguiIni.c_str();
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    s_scale = g_bbH > 1080 ? g_bbH / 1080.0f : 1.0f;
    st.ScaleAllSizes(s_scale);
    st.FontScaleMain = s_scale;
    st.WindowRounding = 4.0f * s_scale;
    st.Colors[ImGuiCol_WindowBg].w = 0.92f;

    bool ok = ImGui_ImplWin32_Init(hwnd) && ImGui_ImplDX9_Init(dev);
    Glyphs_Init(dev);
    MenuPrompt_InitTexture(dev);
    s_origWndProc = (WNDPROC)SetWindowLongPtrA(hwnd, GWLP_WNDPROC, (LONG_PTR)&PanelWndProc);
    s_init = ok;
    Log("panel: ImGui %s init %s, window %p subclassed, scale %.2f, toggle key 0x%02X",
        IMGUI_VERSION, ok ? "ok" : "FAILED", (void*)hwnd, s_scale, g_cfg.panelKey);
}

/** @brief Device lost: releases ImGui's device objects. */
void Panel_OnLost()  { if (s_init) ImGui_ImplDX9_InvalidateDeviceObjects(); }
/** @brief Device reset: recreates ImGui's device objects. */
void Panel_OnReset() { if (s_init) ImGui_ImplDX9_CreateDeviceObjects(); }

/** @brief Per-frame entry point: replays queued messages and draws the panel, overlays and glyphs. */
void Panel_Render(IDirect3DDevice9* dev)
{
    if (!s_init) return;
    if (s_toggle.exchange(false)) s_mainShown = !s_mainShown;
    if (s_lightToggle.exchange(false)) lighting::LightingPanel::SetVisible(!lighting::LightingPanel::Visible());
    const bool capture = s_mainShown || s_devShown || lighting::LightingPanel::Visible() || Brightness_Visible();
    if (s_open.exchange(capture) != capture) {
        DInput_SetBlocked(capture);
        ImGui::GetIO().MouseDrawCursor = s_open;
        Log("panel: %s", s_open ? "opened" : "closed");
    }

    std::vector<QMsg> msgs;
    EnterCriticalSection(&s_qcs);
    msgs.swap(s_queue);
    LeaveCriticalSection(&s_qcs);
    for (auto& q : msgs) ImGui_ImplWin32_WndProcHandler(g_hwnd, q.m, q.w, q.l);

    const bool fps = g_cfg.fpsOverlay && !s_open;
    const bool log = g_cfg.showLog && !s_open;
    const bool icon = Glyphs_WantOverlay();
    const bool prompts = MenuPrompt_Want();
    const bool pages = SaveList_WantOverlay();
    if (!s_open && !fps && !log && !icon && !prompts && !pages) return;

    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    if (s_uiActive) {
        static int lastButton = 0;
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(s_uiX, s_uiY);
        if (s_uiButton != lastButton) { io.AddMouseButtonEvent(0, s_uiButton != 0); lastButton = s_uiButton; }
        if (!s_uiText.empty()) { io.AddInputCharactersUTF8(s_uiText.c_str()); s_uiText.clear(); }
    }
    ImGui::NewFrame();
    if (s_open) {
        if (s_mainShown) {
            bool open = true;
            ui::DrawSettings(open, s_devShown);
            if (!open) s_toggle = true;
        }
        if (s_devShown) ui::DrawDeveloper(s_devShown);
        if (g_cfg.showLog) ui::DrawLog(true);
        lighting::LightingPanel::Draw();
        Brightness_Draw();
    } else {
        if (fps) ui::DrawFpsOverlay();
        if (log) ui::DrawLog(false);
    }
    if (icon) Glyphs_DrawOverlay();
    if (prompts) MenuPrompt_Draw();
    if (pages) SaveList_DrawOverlay();
    ImGui::EndFrame();
    ImGui::Render();
    if (SUCCEEDED(dev->BeginScene())) {
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        dev->EndScene();
    }
}
