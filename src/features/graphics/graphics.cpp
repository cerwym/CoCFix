/**
 * @file graphics.cpp
 * @brief Anisotropic filtering and MSAA overrides.
 *
 * Anisotropy: every LINEAR minification filter the game sets becomes ANISOTROPIC at the chosen
 * level; point filters are left alone. MSAA: the game's mode search accepts at most 4x, so a
 * higher level is requested for the back buffer, and the game's render targets and depth
 * surfaces created with the game's level are created with the new level to stay compatible.
 */
#include "platform/common.h"

typedef IDirect3DDevice9 Dev;
GfxStats g_gfx;

static D3DMULTISAMPLE_TYPE s_msaaFrom = D3DMULTISAMPLE_NONE;   ///< level the game asked for
static D3DMULTISAMPLE_TYPE s_msaaTo = D3DMULTISAMPLE_NONE;     ///< level actually used

/** @brief Raises the back buffer MSAA level to the configured one, or the highest the adapter supports below it. */
void Gfx_AdjustMsaa(IDirect3D9* d3d, UINT adapter, D3DPRESENT_PARAMETERS* pp)
{
    g_gfx.gameMsaa = pp->MultiSampleType;
    if (g_cfg.msaa <= 0 || !d3d) { g_gfx.msaa = pp->MultiSampleType; return; }
    D3DMULTISAMPLE_TYPE want = (D3DMULTISAMPLE_TYPE)(g_cfg.msaa >= 2 ? g_cfg.msaa : 0);
    D3DFORMAT ds = pp->EnableAutoDepthStencil ? pp->AutoDepthStencilFormat : D3DFMT_D24S8;
    while (want >= 2) {
        if (SUCCEEDED(d3d->CheckDeviceMultiSampleType(adapter, D3DDEVTYPE_HAL, pp->BackBufferFormat, pp->Windowed, want, nullptr)) &&
            SUCCEEDED(d3d->CheckDeviceMultiSampleType(adapter, D3DDEVTYPE_HAL, ds, pp->Windowed, want, nullptr)))
            break;
        want = (D3DMULTISAMPLE_TYPE)(want - 1);
    }
    if (want < 2) want = D3DMULTISAMPLE_NONE;
    if (want != pp->MultiSampleType) {
        Log("gfx: MSAA %dx -> %dx (back buffer%s)", pp->MultiSampleType, want,
            pp->EnableAutoDepthStencil ? " + auto depth" : "");
        s_msaaFrom = pp->MultiSampleType;
        s_msaaTo = want;
        pp->MultiSampleType = want;
        pp->MultiSampleQuality = 0;
        if (want != D3DMULTISAMPLE_NONE) pp->SwapEffect = D3DSWAPEFFECT_DISCARD;   // required for MSAA
    }
    g_gfx.msaa = pp->MultiSampleType;
}

/** @brief Maps the game's MSAA level to the new one for render target and depth surface creation (see restrack.cpp). */
void Gfx_MapMsaa(D3DMULTISAMPLE_TYPE* m, DWORD* q)
{
    if (s_msaaFrom != s_msaaTo && *m == s_msaaFrom && *m != D3DMULTISAMPLE_NONE) {
        *m = s_msaaTo;
        if (q) *q = 0;
    }
}

typedef HRESULT(STDMETHODCALLTYPE* SetSS_t)(Dev*, DWORD, D3DSAMPLERSTATETYPE, DWORD);
static SetSS_t o_SetSS = nullptr;
static DWORD s_maxAniso = 16;       ///< adapter's MaxAnisotropy

/** @brief SetSamplerState hook: LINEAR minification becomes ANISOTROPIC at the configured level. */
static HRESULT STDMETHODCALLTYPE hk_SetSS(Dev* d, DWORD s, D3DSAMPLERSTATETYPE t, DWORD v)
{
    int an = g_cfg.anisotropy;
    if (an > 1) {
        DWORD lvl = (DWORD)an < s_maxAniso ? (DWORD)an : s_maxAniso;
        if (t == D3DSAMP_MINFILTER && v == D3DTEXF_LINEAR) {
            o_SetSS(d, s, D3DSAMP_MAXANISOTROPY, lvl);
            return o_SetSS(d, s, t, D3DTEXF_ANISOTROPIC);
        }
        if (t == D3DSAMP_MAXANISOTROPY) v = lvl;
    }
    return o_SetSS(d, s, t, v);
}

/** @brief Queries the adapter limit and hooks SetSamplerState. */
void Gfx_Install(IDirect3DDevice9* dev)
{
    D3DCAPS9 caps;
    if (SUCCEEDED(dev->GetDeviceCaps(&caps))) {
        s_maxAniso = caps.MaxAnisotropy ? caps.MaxAnisotropy : 1;
        g_gfx.maxAniso = s_maxAniso;
    }
    VTableHook(*(void***)dev, 69, (void*)&hk_SetSS, (void**)&o_SetSS);
    Log("gfx: anisotropic filtering %dx (adapter max %lu), MSAA %dx (game asked %dx)",
        g_cfg.anisotropy, s_maxAniso, g_gfx.msaa, g_gfx.gameMsaa);
}
