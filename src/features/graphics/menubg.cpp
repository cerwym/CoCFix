/**
 * @file menubg.cpp
 * @brief Draws the Xbox menu background picture on PC.
 *
 * The Xbox version paints MainMenu\\SEPIA_OVERLAY.tga (embedded from assets/) behind the main
 * menu and option screens; the PC exe never loads it and the menu sits on a grey clear. The
 * picture is drawn once per frame before the game's first 2D rectangle, but only in a frame
 * that drew no 3D scene (a pause menu keeps showing the game) and that was not cleared to pure
 * black (loading screens).
 */
#include "platform/common.h"
#include "generated/menubg_png.inc"

static IDirect3DTexture9*    s_tex = nullptr;      ///< the picture
static IDirect3DStateBlock9* s_state = nullptr;    ///< device state saved around the draw
static bool s_tried = false;       ///< texture creation attempted
static bool s_scene = false;       ///< a 3D draw happened this frame
static bool s_drawn = false;       ///< already drawn this frame

typedef HRESULT(STDMETHODCALLTYPE* Clear_t)(IDirect3DDevice9*, DWORD, const D3DRECT*, DWORD, D3DCOLOR, float, DWORD);
static Clear_t o_Clear = nullptr;
static D3DCOLOR s_clearColor = 0;     ///< the frame's last full-target clear colour

/** @brief Clear hook: remembers the colour of full-target clears. */
static HRESULT STDMETHODCALLTYPE hk_Clear(IDirect3DDevice9* d, DWORD n, const D3DRECT* r, DWORD flags, D3DCOLOR c, float z, DWORD st)
{
    if (!n && (flags & D3DCLEAR_TARGET)) {
        s_clearColor = c;
        static D3DCOLOR logged[8]; static int nl_ = 0;
        bool seen = false; for (int i = 0; i < nl_; ++i) seen |= logged[i] == c;
        if (!seen && nl_ < 8) { logged[nl_++] = c; Log("menubg: full clear 0x%08lX flags 0x%lX", c, flags); }
    }
    return o_Clear(d, n, r, flags, c, z, st);
}
/** @brief Hooks Clear. */
void MenuBg_Install(IDirect3DDevice9* dev) { VTableHook(*(void***)dev, 43, (void*)&hk_Clear, (void**)&o_Clear); }

/** @brief Releases the device objects before a Reset. */
void MenuBg_OnLost()
{
    if (s_state) { s_state->Release(); s_state = nullptr; }
    if (s_tex)   { s_tex->Release();   s_tex = nullptr; }
    s_tried = false;
}

/** @brief Notes that a 3D scene was drawn this frame. */
void MenuBg_NoteScene() { s_scene = true; }
static bool s_shown = false;           ///< the picture was drawn this frame
/** @brief True if the picture was drawn this frame. */
bool MenuBg_Shown()    { return s_shown; }
static int s_rects = 0, s_texts = 0;   ///< GUI rectangles and text draws this frame
/// Last frame cleared black and drew a menu's worth of text (a loading screen draws one box and one title).
static bool s_prevBlackMenu = false;
/** @brief Counts one GUI text draw. */
void MenuBg_NoteText() { ++s_texts; }
/** @brief Resets the per-frame state. */
void MenuBg_FrameEnd()
{
    s_prevBlackMenu = !s_scene && (s_clearColor & 0xFFFFFF) == 0 && s_texts >= 4;
    s_rects = s_texts = 0;
    s_scene = false; s_drawn = false; s_shown = false;
}

/** @brief Draws the picture before the first GUI rectangle of a frame, when the frame qualifies. */
void MenuBg_BeforeGui(IDirect3DDevice9* dev)
{
    ++s_rects;
    if (s_drawn || s_scene || !g_cfg.menuBackground) return;
    // A black clear means a loading screen, except the menu shown after quitting a level, which
    // also clears black. That menu draws about 7 texts; a loading screen draws 1.
    if ((s_clearColor & 0xFFFFFF) == 0 && !s_prevBlackMenu) return;
    s_drawn = true;
    if (!s_tried) {
        s_tried = true;
        typedef HRESULT(WINAPI* FromMem_t)(IDirect3DDevice9*, LPCVOID, UINT, IDirect3DTexture9**);
        HMODULE x = GetModuleHandleA("d3dx9_28.dll");
        if (!x) x = LoadLibraryA("d3dx9_28.dll");
        auto fromMem = x ? (FromMem_t)GetProcAddress(x, "D3DXCreateTextureFromFileInMemory") : nullptr;
        HRESULT hr = fromMem ? fromMem(dev, kMenuBgPng, sizeof kMenuBgPng, &s_tex) : E_FAIL;
        Log("menubg: picture %s (0x%08lX)", SUCCEEDED(hr) ? "loaded" : "FAILED", hr);
        if (FAILED(hr)) s_tex = nullptr;
    }
    if (!s_tex) return;
    if (!s_state && FAILED(dev->CreateStateBlock(D3DSBT_ALL, &s_state))) return;

    IDirect3DSurface9* bb = nullptr;
    if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return;
    D3DSURFACE_DESC d; bb->GetDesc(&d);

    // The picture is 512x256 and the Xbox stretched it over a 4:3 screen. Keep that shape on a
    // 4:3 window, relax towards the picture's own 2:1 as the window gets wider, and cover the
    // window (crop, no letterbox). Wide windows crop from the bottom first.
    const float W = (float)d.Width, H = (float)d.Height, ar = W / H;
    const float shape = ar < 4.0f / 3.0f ? 4.0f / 3.0f : ar > 2.0f ? 2.0f : ar;
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
    if (ar > shape) { float vis = shape / ar; v0 = (1 - vis) * 0.25f; v1 = v0 + vis; }
    else if (ar < shape) { float vis = ar / shape; u0 = (1 - vis) * 0.5f; u1 = u0 + vis; }

    s_state->Capture();
    const float l = -0.5f, t = -0.5f, r = W - 0.5f, b = H - 0.5f;
    const struct V { float x, y, z, rhw, u, v; } q[4] = {
        { l, t, 0, 1, u0, v0 }, { r, t, 0, 1, u1, v0 }, { l, b, 0, 1, u0, v1 }, { r, b, 0, 1, u1, v1 } };
    void** vt = *(void***)dev;
    D3DVIEWPORT9 vp = { 0, 0, d.Width, d.Height, 0.0f, 1.0f };
    ((HRESULT(STDMETHODCALLTYPE*)(void*,DWORD,IDirect3DSurface9*))VTableOriginal(vt, 37))(dev, 0, bb);
    ((HRESULT(STDMETHODCALLTYPE*)(void*,const D3DVIEWPORT9*))VTableOriginal(vt, 47))(dev, &vp);
    ((HRESULT(STDMETHODCALLTYPE*)(void*,IDirect3DVertexShader9*))VTableOriginal(vt, 92))(dev, nullptr);
    ((HRESULT(STDMETHODCALLTYPE*)(void*,IDirect3DPixelShader9*))VTableOriginal(vt, 107))(dev, nullptr);
    ((HRESULT(STDMETHODCALLTYPE*)(void*,DWORD))VTableOriginal(vt, 89))(dev, D3DFVF_XYZRHW | D3DFVF_TEX1);
    ((HRESULT(STDMETHODCALLTYPE*)(void*,DWORD,IDirect3DBaseTexture9*))VTableOriginal(vt, 65))(dev, 0, s_tex);
    ((HRESULT(STDMETHODCALLTYPE*)(void*,DWORD,IDirect3DBaseTexture9*))VTableOriginal(vt, 65))(dev, 1, nullptr);
    dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, 0);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
    dev->SetRenderState(D3DRS_LIGHTING, FALSE);
    ((HRESULT(STDMETHODCALLTYPE*)(void*,D3DPRIMITIVETYPE,UINT,const void*,UINT))VTableOriginal(vt, 83))(dev, D3DPT_TRIANGLESTRIP, 2, q, sizeof(V));
    s_state->Apply();
    s_shown = true;
    bb->Release();
}
