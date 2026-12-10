/**
 * @file gamma.cpp
 * @brief Brightness in windowed mode.
 *
 * The game's Brightness slider calls IDirect3DDevice9::SetGammaRamp, which Direct3D 9 applies
 * only in exclusive fullscreen. In a borderless window the ramp is kept and applied as a last
 * pass before Present: the frame is copied to a texture and drawn back through a 256-entry
 * lookup. In exclusive fullscreen the real ramp works, so the pass stays off.
 */
#include "platform/common.h"
#include <cmath>
#include "features/graphics/gamma_ramp.h"
#include "features/graphics/brightness.h"
#include "generated/gamma_shader.inc"

static D3DGAMMARAMP s_ramp;                ///< last ramp the game set
static volatile LONG s_rampSerial = 0;     ///< bumped by the game thread, read when drawing
static bool s_haveRamp = false;            ///< the game has set a ramp

static IDirect3DTexture9*     s_copy = nullptr;    ///< copy of the frame
static IDirect3DTexture9*     s_lut = nullptr;     ///< 256x1 lookup texture
static IDirect3DPixelShader9* s_ps = nullptr;      ///< lookup pixel shader
static IDirect3DStateBlock9*  s_state = nullptr;   ///< device state saved around the pass
static UINT s_w = 0, s_h = 0;                      ///< size of s_copy
static D3DFORMAT s_fmt = D3DFMT_UNKNOWN;           ///< format of s_copy
static LONG s_lutSerial = -1;                      ///< s_rampSerial the lookup was built from
static bool s_failed = false;                      ///< object creation failed once: stay off
static bool s_identity = true;                     ///< the current lookup changes nothing
static LONG s_lutCurve = -1;                       ///< Brightness_Serial() the lookup was built with
static LONG s_hwCurve = -1;                        ///< Brightness_Serial() of the last ramp sent to the device (exclusive fullscreen)

/** @brief Records the ramp the game sets and logs it. Called from the SetGammaRamp hook. */
void Gamma_OnSetRamp(const D3DGAMMARAMP* ramp)
{
    if (!ramp) return;
    if (s_haveRamp && memcmp(&s_ramp, ramp, sizeof s_ramp) == 0) return;   // the game repeats the same ramp every frame
    {   // Log the ramp as a gamma exponent (1.0 = identity) at a few levels.
        auto g = [&](int i) { double v = ramp->green[i] / 65535.0, x = i / 255.0; return (x > 0 && v > 0) ? log(v) / log(x) : 0.0; };
        Log("gamma: game ramp green[64]=%u [128]=%u [192]=%u  (exponent %.3f / %.3f / %.3f; 1.0 = identity, >1 darker)",
            ramp->green[64], ramp->green[128], ramp->green[192], g(64), g(128), g(192));
    }
    s_ramp = *ramp;
    {
        uint16_t r[256], g[256], b[256];
        for (int i = 0; i < 256; ++i) { r[i] = ramp->red[i]; g[i] = ramp->green[i]; b[i] = ramp->blue[i]; }
        Brightness_NoteGameNotch(DetectPcNotch(r, g, b));
    }
    s_haveRamp = true;
    InterlockedIncrement(&s_rampSerial);
}

/** @brief Exclusive fullscreen: remaps the game's ramp to the selected curve for the real device. @return False if unchanged. */
bool Gamma_RemapForDevice(const D3DGAMMARAMP* in, D3DGAMMARAMP* out)
{
    uint16_t r[256], g[256], b[256];
    for (int i = 0; i < 256; ++i) { r[i] = in->red[i]; g[i] = in->green[i]; b[i] = in->blue[i]; }
    if (!GammaRemap(Brightness_Active(), r, g, b)) return false;
    for (int i = 0; i < 256; ++i) { out->red[i] = r[i]; out->green[i] = g[i]; out->blue[i] = b[i]; }
    return true;
}

/** @brief Exclusive fullscreen: resends the last ramp after the curve was edited or switched. */
void Gamma_ReapplyDevice(IDirect3DDevice9* dev)
{
    if (g_windowed || !s_haveRamp) return;
    const LONG curve = Brightness_Serial();
    if (curve == s_hwCurve) return;
    s_hwCurve = curve;
    D3DGAMMARAMP m;
    const D3DGAMMARAMP* send = Gamma_RemapForDevice(&s_ramp, &m) ? &m : &s_ramp;
    ((void(STDMETHODCALLTYPE*)(IDirect3DDevice9*, UINT, DWORD, const D3DGAMMARAMP*))VTableOriginal(*(void***)dev, 21))(dev, 0, 0, send);
}

/** @brief Releases the device objects before a Reset. */
void Gamma_OnLost()
{
    if (s_state) { s_state->Release(); s_state = nullptr; }
    if (s_copy)  { s_copy->Release();  s_copy = nullptr; }
    s_w = s_h = 0;
}

/** @brief Creates the pass objects for a back buffer described by `bb`. */
static bool Create(IDirect3DDevice9* dev, const D3DSURFACE_DESC& bb)
{
    if (!s_ps && FAILED(dev->CreatePixelShader((const DWORD*)kGammaPs, &s_ps))) return false;
    if (!s_lut && FAILED(dev->CreateTexture(256, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &s_lut, nullptr))) return false;
    if (!s_copy) {
        if (FAILED(dev->CreateTexture(bb.Width, bb.Height, 1, D3DUSAGE_RENDERTARGET, bb.Format,
                                      D3DPOOL_DEFAULT, &s_copy, nullptr))) return false;
        s_w = bb.Width; s_h = bb.Height; s_fmt = bb.Format;
    }
    if (!s_state && FAILED(dev->CreateStateBlock(D3DSBT_ALL, &s_state))) return false;
    return true;
}

/** @brief Rebuilds the lookup texture if the ramp or curve changed. */
static void UpdateLut()
{
    const LONG serial = s_rampSerial;
    const LONG curve = Brightness_Serial();
    if ((serial == s_lutSerial && s_lutCurve == curve) || !s_lut) return;
    uint16_t r[256], g[256], b[256];
    for (int i = 0; i < 256; ++i) { r[i] = s_ramp.red[i]; g[i] = s_ramp.green[i]; b[i] = s_ramp.blue[i]; }
    bool remapped = GammaRemap(Brightness_Active(), r, g, b);
    s_identity = GammaRampIsIdentity(r, g, b);
    D3DLOCKED_RECT lr;
    if (SUCCEEDED(s_lut->LockRect(0, &lr, nullptr, 0))) {
        GammaBuildLut(r, g, b, (uint32_t*)lr.pBits);
        s_lut->UnlockRect(0);
        s_lutSerial = serial;
        s_lutCurve = curve;
        Log("gamma: brightness ramp %s%s (windowed pass)", s_identity ? "identity, pass idle" : "applied", remapped ? ", brightness curve applied" : "");
    }
}

/**
 * @brief Applies the brightness lookup to the back buffer (windowed mode only).
 *
 * The render target, viewport, shader, texture and draw methods are called through
 * VTableOriginal (the unhooked d3d9 entries), because the other hooks track the game's own
 * state and would misread or rewrite this pass. SetSamplerState is hooked for anisotropy
 * and is harmless here.
 */
void Gamma_Apply(IDirect3DDevice9* dev)
{
    if (s_failed || !s_haveRamp || !g_windowed) return;

    IDirect3DSurface9* bb = nullptr;
    if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return;
    D3DSURFACE_DESC d;
    bb->GetDesc(&d);
    if (s_copy && (s_w != d.Width || s_h != d.Height || s_fmt != d.Format)) Gamma_OnLost();
    if (!Create(dev, d)) {
        Log("gamma: could not create the brightness pass objects, brightness stays off");
        s_failed = true; bb->Release(); return;
    }
    UpdateLut();
    if (s_identity) { bb->Release(); return; }

    IDirect3DSurface9* copy = nullptr;
    if (SUCCEEDED(s_copy->GetSurfaceLevel(0, &copy)) && copy) {
        s_state->Capture();
        if (SUCCEEDED(dev->StretchRect(bb, nullptr, copy, nullptr, D3DTEXF_NONE))) {
            const float w = (float)d.Width - 0.5f, h = (float)d.Height - 0.5f;
            const struct V { float x, y, z, rhw, u, v; } q[4] = {
                { -0.5f, -0.5f, 0, 1, 0, 0 }, { w, -0.5f, 0, 1, 1, 0 },
                { -0.5f, h, 0, 1, 0, 1 },     { w, h, 0, 1, 1, 1 } };
            D3DVIEWPORT9 vp = { 0, 0, d.Width, d.Height, 0.0f, 1.0f };
            ((HRESULT(STDMETHODCALLTYPE*)(void*,DWORD,IDirect3DSurface9*))VTableOriginal(*(void***)dev, 37))(dev, 0, bb);
            ((HRESULT(STDMETHODCALLTYPE*)(void*,const D3DVIEWPORT9*))VTableOriginal(*(void***)dev, 47))(dev, &vp);
            ((HRESULT(STDMETHODCALLTYPE*)(void*,IDirect3DVertexShader9*))VTableOriginal(*(void***)dev, 92))(dev, nullptr);
            ((HRESULT(STDMETHODCALLTYPE*)(void*,IDirect3DPixelShader9*))VTableOriginal(*(void***)dev, 107))(dev, s_ps);
            ((HRESULT(STDMETHODCALLTYPE*)(void*,DWORD))VTableOriginal(*(void***)dev, 89))(dev, D3DFVF_XYZRHW | D3DFVF_TEX1);
            ((HRESULT(STDMETHODCALLTYPE*)(void*,DWORD,IDirect3DBaseTexture9*))VTableOriginal(*(void***)dev, 65))(dev, 0, s_copy);
            ((HRESULT(STDMETHODCALLTYPE*)(void*,DWORD,IDirect3DBaseTexture9*))VTableOriginal(*(void***)dev, 65))(dev, 1, s_lut);
            for (DWORD s = 0; s < 2; ++s) {
                dev->SetSamplerState(s, D3DSAMP_MINFILTER, D3DTEXF_POINT);
                dev->SetSamplerState(s, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
                dev->SetSamplerState(s, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
                dev->SetSamplerState(s, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
                dev->SetSamplerState(s, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
                dev->SetSamplerState(s, D3DSAMP_SRGBTEXTURE, 0);
            }
            dev->SetRenderState(D3DRS_ZENABLE, FALSE);
            dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
            dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
            dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
            dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
            dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
            dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
            dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
            dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
            ((HRESULT(STDMETHODCALLTYPE*)(void*,D3DPRIMITIVETYPE,UINT,const void*,UINT))VTableOriginal(*(void***)dev, 83))(dev, D3DPT_TRIANGLESTRIP, 2, q, sizeof(V));
        }
        s_state->Apply();
        copy->Release();
    }
    bb->Release();
}
