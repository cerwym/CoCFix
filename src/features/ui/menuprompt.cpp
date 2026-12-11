/**
 * @file menuprompt.cpp
 * @brief Xbox menu prompt bar ("Move" with the direction arrows, "Select" with the A button).
 *
 * The icons are the game's `MainMenu\DIRECTION_*.tga` and BUTTON_A.TGA, which the PC build ships
 * but never draws, packed by build/tools/make_prompts.py. The bar is drawn along the bottom of
 * the screen on frames that get the Xbox menu background while a controller is the active device.
 */
#include "platform/common.h"
#include "imgui.h"
#include "generated/menuprompt_png.inc"

static IDirect3DTexture9* s_tex = nullptr;
static ImFont* s_font = nullptr;

enum { P_A, P_UP, P_DOWN, P_LEFT, P_RIGHT };   // icon index in the packed texture

/** @brief Loads a system font for the labels. Call after ImGui::CreateContext. */
void MenuPrompt_InitFont()
{
    static const char* kFonts[] = { "C:/Windows/Fonts/arial.ttf", "C:/Windows/Fonts/segoeui.ttf" };
    for (const char* f : kFonts)
        if (GetFileAttributesA(f) != INVALID_FILE_ATTRIBUTES && (s_font = ImGui::GetIO().Fonts->AddFontFromFileTTF(f))) break;
}

/** @brief Creates the icon texture from the embedded PNG. */
void MenuPrompt_InitTexture(IDirect3DDevice9* dev)
{
    typedef HRESULT(WINAPI* FromMem_t)(IDirect3DDevice9*, LPCVOID, UINT, IDirect3DTexture9**);
    HMODULE x = GetModuleHandleA("d3dx9_28.dll");
    if (!x) x = LoadLibraryA("d3dx9_28.dll");
    auto fromMem = x ? (FromMem_t)GetProcAddress(x, "D3DXCreateTextureFromFileInMemory") : nullptr;
    HRESULT hr = fromMem ? fromMem(dev, kPromptPng, sizeof kPromptPng, &s_tex) : E_FAIL;
    Log("menuprompt: icons %s (0x%08lX), font %s", SUCCEEDED(hr) ? "loaded" : "FAILED", hr, s_font ? "arial" : "default");
    if (FAILED(hr)) s_tex = nullptr;
}

/** @brief True when the bar should be drawn this frame. */
bool MenuPrompt_Want()
{
    return s_tex && g_cfg.menuPrompts && MenuBg_Shown() && !Ui2D_VideoFrame() && Input_Active() == DEV_PAD;
}

/** @brief Draws icon @p i, a square of @p size at @p p. */
static void Icon(ImDrawList* dl, int i, ImVec2 p, float size, float alpha)
{
    dl->AddImage((ImTextureID)s_tex, p, ImVec2(p.x + size, p.y + size), ImVec2(i / 5.0f, 0), ImVec2((i + 1) / 5.0f, 1),
                 IM_COL32(255, 255, 255, (int)(255 * alpha)));
}

/** @brief Draws @p text with a drop shadow. */
static void Label(ImDrawList* dl, ImVec2 p, float size, const char* text)
{
    ImFont* f = s_font ? s_font : ImGui::GetFont();
    dl->AddText(f, size, ImVec2(p.x + size * 0.06f, p.y + size * 0.06f), IM_COL32(0, 0, 0, 200), text);
    dl->AddText(f, size, p, IM_COL32(255, 255, 255, 235), text);
}

/** @brief Draws the prompt bar. */
void MenuPrompt_Draw()
{
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    // Laid out on the 4:3 area the Xbox used, centred on wide screens. Measured on the Xbox menus:
    // arrows and "Move" start 14% across, the A button 59.5% across, both 91% down.
    const float areaW = ds.y * (4.0f / 3.0f), left = (ds.x - areaW) * 0.5f;
    const float icon = ds.y * 0.045f, text = ds.y * 0.036f, y = ds.y * 0.91f;
    float x = left + areaW * 0.14f;
    const int order[4] = { P_LEFT, P_RIGHT, P_UP, P_DOWN };
    for (int i : order) { Icon(dl, i, ImVec2(x, y), icon, (i == P_UP || i == P_DOWN) ? 1.0f : 0.3f); x += icon * 1.1f; }
    Label(dl, ImVec2(x + icon * 0.2f, y + (icon - text) * 0.5f), text, "Move");
    x = left + areaW * 0.595f;
    Icon(dl, P_A, ImVec2(x, y), icon, 1.0f);
    Label(dl, ImVec2(x + icon * 1.2f, y + (icon - text) * 0.5f), text, "Select");
}
