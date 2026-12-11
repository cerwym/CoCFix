/**
 * @file ui2d.cpp
 * @brief Pillarboxes the 2D layer (menus, HUD, inventory, text, video) on wide screens.
 *
 * The engine draws 2D with two vertex shaders, Font.vso and ScreenQuadScaled.vso. Both map
 * pos.xy * c95.xy + c95.zw from 0..1 to clip space, so c95 is the only place the screen rectangle
 * enters. The GUI passes pixel rectangles laid out for the real width to two renderer entry
 * points: the textured rectangle (GuiDrawRect) and the text draw (GuiDrawText). Rectangles are
 * remapped to a centred 4:3 band before the game packs them as x*10 in signed shorts (which
 * overflows above 3276 px). For text the origin is remapped and the glyph scale in c95.x is
 * multiplied by the band scale. Rectangles covering the whole width (fades, backdrops) stay full
 * width. The mouse cursor is a pre-transformed (XYZRHW) quad; it is shifted to the remapped
 * position, since hit tests stay in game space.
 */
#include "platform/common.h"
#include "features/lighting/shader_registry.h"
#include "game/addresses.h"
#include <algorithm>
#include <intrin.h>
#include <cstdio>
#include <unordered_map>

typedef IDirect3DDevice9 Dev;

/** @brief Kind of 2D vertex shader currently bound, derived from the shader's file name. */
enum VsKind { VS_OTHER = 0, VS_FONT, VS_QUAD, VS_QUAD_T2, VS_QUAD_T3, VS_QUAD_T4, VS_BLIT };
static const char* const kVsNames[] = { "other", "Font", "ScreenQuadScaled", "ScreenQuadScaled_t2",
                                        "ScreenQuadScaled_t3", "ScreenQuadScaled_t4", "FilterBlit" };
static SRWLOCK s_lock = SRWLOCK_INIT;                 ///< guards the shader maps below
static std::unordered_map<void*, int> s_vsKind;      ///< IDirect3DVertexShader9* -> VsKind
static std::unordered_map<void*, std::string> s_vsName;  ///< IDirect3DVertexShader9* -> shader name

/** @brief Maps a game shader name to a VsKind. */
static int KindOf(const std::string& n)
{
    if (n == "Font") return VS_FONT;
    if (n == "ScreenQuadScaled") return VS_QUAD;
    if (n == "ScreenQuadScaled_t2") return VS_QUAD_T2;
    if (n == "ScreenQuadScaled_t3") return VS_QUAD_T3;
    if (n == "ScreenQuadScaled_t4") return VS_QUAD_T4;
    if (n == "FilterBlit") return VS_BLIT;
    return VS_OTHER;
}

// Device state mirrored from the game's calls.
static void*  s_curVs = nullptr;                    ///< bound vertex shader
static int    s_curKind = VS_OTHER;                 ///< VsKind of s_curVs
static float  s_c94[4], s_c95[4];                   ///< vertex shader constants c94 and c95
static DWORD  s_fvf = 0;                            ///< current FVF
static IDirect3DBaseTexture9* s_tex0 = nullptr;     ///< texture on stage 0
static IDirect3DVertexBuffer9* s_vb0 = nullptr;     ///< stream 0 buffer
static UINT   s_vbOff = 0, s_vbStride = 0;          ///< stream 0 offset and stride
static IDirect3DSurface9* s_rt0 = nullptr;          ///< render target 0

// Pillarbox state.
static bool  s_inText = false;          ///< inside the game's text draw: scale glyphs in c95.x
static float s_scale = 1.0f;            ///< band width / screen width
static float s_off = 0.0f;              ///< left edge of the band in pixels
static float s_W = 0.0f;                ///< back buffer width in pixels

/** @brief Updates the pillarbox state; true when a 4:3 band narrower than the screen is in use. */
static bool PillarboxActive()
{
    if (!g_cfg.uiPillarbox || !g_bbW || !g_bbH) return false;
    float W = (float)g_bbW, H = (float)g_bbH;
    float band = H * 4.0f / 3.0f;
    if (band >= W - 1.0f) return false;
    s_W = W; s_scale = band / W; s_off = (W - band) * 0.5f;
    return true;
}
/** @brief Maps an x coordinate from the full-width layout into the band. */
static inline float MapX(float x) { return x * s_scale + s_off; }

/** @brief Cursor scale factor. The game draws the cursor as a 32x32 px quad at any resolution. */
static float CursorScale()
{
    if (g_cfg.cursorScale > 0.0f) return g_cfg.cursorScale < 8.0f ? g_cfg.cursorScale : 8.0f;
    return g_bbH > 720 ? (float)g_bbH / 720.0f : 1.0f;
}
/** @brief True when small XYZRHW quads (the cursor) must be remapped: pillarbox or cursor scaling. */
static bool Rhw2dActive()
{
    bool pb = PillarboxActive();
    if (!pb && g_bbW) { s_W = (float)g_bbW; s_scale = 1.0f; s_off = 0.0f; }
    return pb || (g_bbW && g_bbH && CursorScale() > 1.001f);
}

UiStats g_ui;

static volatile LONG s_traceFrames = 0;   ///< frames of 2D draw tracing left
static int s_traceDraws = 0;              ///< trace lines written in the current trace

/** @brief Starts logging 2D draws for the next `frames` frames. */
void Ui2D_Trace(int frames) { s_traceDraws = 0; InterlockedExchange(&s_traceFrames, frames + 1); }  // +1: called mid-Present

/** @brief Writes a short description of a texture into `out`. */
static void DescTex(IDirect3DBaseTexture9* t, char* out, size_t n)
{
    if (!t) { snprintf(out, n, "none"); return; }
    if (t->GetType() != D3DRTYPE_TEXTURE) { snprintf(out, n, "type%d", t->GetType()); return; }
    D3DSURFACE_DESC d;
    ((IDirect3DTexture9*)t)->GetLevelDesc(0, &d);
    snprintf(out, n, "%p %ux%u fmt%d pool%d%s%s", (void*)t, d.Width, d.Height, d.Format, d.Pool,
             (d.Usage & D3DUSAGE_RENDERTARGET) ? " RT" : "", (d.Usage & D3DUSAGE_DYNAMIC) ? " dyn" : "");
}

/** @brief Writes a short description of render target 0 into `out`. */
static void DescRt(char* out, size_t n)
{
    if (!s_rt0) { snprintf(out, n, "?"); return; }
    D3DSURFACE_DESC d;
    s_rt0->GetDesc(&d);
    snprintf(out, n, "%p %ux%u", (void*)s_rt0, d.Width, d.Height);
}

/** @brief Logs one 2D draw call while tracing is on. */
static void TraceDraw(const char* what, uintptr_t ret, UINT prim, UINT count, const void* up, UINT upStride)
{
    if (s_traceFrames <= 0 || s_traceDraws >= 600) return;
    // Only 2D draws: the 2D shaders, FilterBlit and fixed-function pre-transformed draws.
    if (s_curVs ? !s_curKind : (s_fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZRHW) return;
    s_traceDraws++;
    char caller[96], tex[96], rt[64];
    ModOffset(ret, caller, sizeof caller);
    DescTex(s_tex0, tex, sizeof tex);
    DescRt(rt, sizeof rt);
    const char* vs = s_curVs ? (s_curKind ? kVsNames[s_curKind] : "?") : "FF";
    std::string name;
    if (s_curVs && !s_curKind) {
        AcquireSRWLockShared(&s_lock);
        auto it = s_vsName.find(s_curVs);
        if (it != s_vsName.end()) name = it->second;
        ReleaseSRWLockShared(&s_lock);
        if (!name.empty()) vs = name.c_str();
    }
    char extra[160] = "";
    if (s_curKind)
        snprintf(extra, sizeof extra, " c95=(%g %g %g %g) c94=(%g %g %g %g)",
                 s_c95[0], s_c95[1], s_c95[2], s_c95[3], s_c94[0], s_c94[1], s_c94[2], s_c94[3]);
    Log("2d %-5s %s pt%u n%u vs=%s fvf=%lX tex=%s rt=%s%s", what, caller, prim, count, vs, s_fvf, tex, rt, extra);
    if (up && upStride >= 8) {
        const float* v = (const float*)up;
        Log("2d        v0=(%.3f %.3f %.3f %.3f) v1=(%.3f %.3f %.3f %.3f) stride %u",
            v[0], v[1], upStride >= 16 ? v[2] : 0.f, upStride >= 16 ? v[3] : 0.f,
            ((const float*)((const char*)up + upStride))[0], ((const float*)((const char*)up + upStride))[1],
            upStride >= 16 ? ((const float*)((const char*)up + upStride))[2] : 0.f,
            upStride >= 16 ? ((const float*)((const char*)up + upStride))[3] : 0.f, upStride);
    }
}

static bool s_videoFrame = false;   ///< a full-screen video frame was drawn this frame

/** @brief Per-frame housekeeping, called from the Present hook. */
void Ui2D_FrameEnd()
{
    MenuBg_FrameEnd();
    GlyphText_FrameEnd();
    s_videoFrame = false;
    if (s_traceFrames > 0 && InterlockedDecrement(&s_traceFrames) == 0)
        Log("2d trace: end (%d draws)", s_traceDraws);
    else if (s_traceFrames > 0)
        Log("2d trace: ---- frame ----");
}

typedef HRESULT(STDMETHODCALLTYPE* SetVSConstF_t)(Dev*, UINT, const float*, UINT);
typedef HRESULT(STDMETHODCALLTYPE* SetFVF_t)(Dev*, DWORD);
typedef HRESULT(STDMETHODCALLTYPE* SetTexture_t)(Dev*, DWORD, IDirect3DBaseTexture9*);
typedef HRESULT(STDMETHODCALLTYPE* SetStream_t)(Dev*, UINT, IDirect3DVertexBuffer9*, UINT, UINT);
typedef HRESULT(STDMETHODCALLTYPE* SetRT_t)(Dev*, DWORD, IDirect3DSurface9*);
typedef HRESULT(STDMETHODCALLTYPE* SetVP_t)(Dev*, const D3DVIEWPORT9*);
typedef HRESULT(STDMETHODCALLTYPE* DP_t)(Dev*, D3DPRIMITIVETYPE, UINT, UINT);
typedef HRESULT(STDMETHODCALLTYPE* DIP_t)(Dev*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
typedef HRESULT(STDMETHODCALLTYPE* DPUP_t)(Dev*, D3DPRIMITIVETYPE, UINT, const void*, UINT);
typedef HRESULT(STDMETHODCALLTYPE* DIPUP_t)(Dev*, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT);

static SetVSConstF_t o_SetVSConstF;
static SetFVF_t o_SetFVF; static SetTexture_t o_SetTexture; static SetStream_t o_SetStream;
static SetRT_t o_SetRT; static SetVP_t o_SetVP; static DP_t o_DP; static DIP_t o_DIP; static DPUP_t o_DPUP; static DIPUP_t o_DIPUP;

/**
 * @brief Registry info the cached VsKind of each shader object was derived from.
 *
 * The cache is keyed by object together with this info because the game can reuse an address.
 */
static std::unordered_map<void*, const lighting::GameShader*> s_vsInfo;

/** @brief Shader registry bind observer: tracks which game vertex shader is bound. */
static void OnBind(lighting::Stage st, void* obj, const lighting::GameShader* info)
{
    if (st != lighting::Stage::Vertex) return;
    s_curVs = obj;
    s_curKind = VS_OTHER;
    if (!obj) return;
    AcquireSRWLockShared(&s_lock);
    auto it = s_vsKind.find(obj);
    auto ii = s_vsInfo.find(obj);
    bool known = it != s_vsKind.end() && ii != s_vsInfo.end() && ii->second == info;
    if (known) s_curKind = it->second;
    ReleaseSRWLockShared(&s_lock);
    if (known) return;
    int k = info ? KindOf(info->name) : VS_OTHER;
    AcquireSRWLockExclusive(&s_lock);
    s_vsKind[obj] = k;
    s_vsInfo[obj] = info;
    if (info) s_vsName[obj] = info->name; else s_vsName.erase(obj);
    ReleaseSRWLockExclusive(&s_lock);
    if (k) Log("2d: vertex shader %s = %p", info->name.c_str(), obj);
    s_curKind = k;
}

/** @brief SetVertexShaderConstantF hook: records c94/c95 and narrows glyph scale during text draws. */
static HRESULT STDMETHODCALLTYPE hk_SetVSConstF(Dev* d, UINT reg, const float* v, UINT n)
{
    if (v && s_traceFrames > 0 && reg <= 95 && reg + n > 95 && s_traceDraws < 600) {
        // Find the game code that sets the screen mapping: scan the stack for return addresses.
        char st[256] = "", *q = st;
        uintptr_t* sp = (uintptr_t*)_AddressOfReturnAddress();
        for (int i = 0, k = 0; i < 64 && k < 8; i++)
            if (sp[i] >= game::addr::CodeSectionBegin && sp[i] < game::addr::CodeSectionEnd) { q += sprintf(q, " %X", (unsigned)sp[i]); k++; }
        const float* c = v + (95 - reg) * 4;
        Log("2d c95 <- (%g %g %g %g) n%u stack%s", c[0], c[1], c[2], c[3], n, st);
        s_traceDraws++;
    }
    if (v) {
        if (reg <= 94 && reg + n > 94) memcpy(s_c94, v + (94 - reg) * 4, 16);
        if (reg <= 95 && reg + n > 95) {
            memcpy(s_c95, v + (95 - reg) * 4, 16);
            if (s_inText && reg == 95 && n == 1) {
                // Glyph quads are relative to the already remapped origin, so only the scale changes.
                float c[4] = { v[0] * s_scale, v[1], v[2], v[3] };
                memcpy(s_c95, c, 16);
                return o_SetVSConstF(d, reg, c, n);
            }
        }
    }
    return o_SetVSConstF(d, reg, v, n);
}

static HRESULT STDMETHODCALLTYPE hk_SetFVF(Dev* d, DWORD fvf) { s_fvf = fvf; return o_SetFVF(d, fvf); }
static HRESULT STDMETHODCALLTYPE hk_SetTexture(Dev* d, DWORD st, IDirect3DBaseTexture9* t)
{
    if (st == 0) s_tex0 = t;
    return o_SetTexture(d, st, t);
}
static HRESULT STDMETHODCALLTYPE hk_SetStream(Dev* d, UINT s, IDirect3DVertexBuffer9* vb, UINT off, UINT stride)
{
    if (s == 0) { s_vb0 = vb; s_vbOff = off; s_vbStride = stride; }
    return o_SetStream(d, s, vb, off, stride);
}
static HRESULT STDMETHODCALLTYPE hk_SetRT(Dev* d, DWORD i, IDirect3DSurface9* rt)
{
    if (i == 0) s_rt0 = rt;
    return o_SetRT(d, i, rt);
}
/** @brief Vertex count for `n` primitives of type `t`. */
static UINT VertexCount(D3DPRIMITIVETYPE t, UINT n)
{
    switch (t) {
    case D3DPT_TRIANGLELIST: return n * 3;
    case D3DPT_TRIANGLESTRIP: case D3DPT_TRIANGLEFAN: return n + 2;
    case D3DPT_LINELIST: return n * 2;
    case D3DPT_LINESTRIP: return n + 1;
    default: return n;
    }
}

/** @brief True while the current frame shows a video (intro, legal screen, cutscene movie). */
bool Ui2D_VideoFrame() { return s_videoFrame; }

/** @brief True for a video frame texture: a dynamic texture or a 4:3 non-render-target one. */
static bool IsVideoTexture(IDirect3DBaseTexture9* t)
{
    if (!t || t->GetType() != D3DRTYPE_TEXTURE) return false;
    D3DSURFACE_DESC d;
    if (FAILED(((IDirect3DTexture9*)t)->GetLevelDesc(0, &d))) return false;
    if (d.Usage & D3DUSAGE_RENDERTARGET) return false;
    return (d.Usage & D3DUSAGE_DYNAMIC) || d.Width * 3 == d.Height * 4;
}

/**
 * @brief Moves a small pre-transformed 2D shape (the cursor) to its pillarboxed position, in place.
 * @return Non-zero when the vertices were modified (the caller restores from its copy); 0 when untouched.
 *         1e-30 marks a pillarboxed video frame.
 */
static float ShiftRhw(float* v, UINT stride, UINT count);

/** @brief Notes a video frame: a game 2D quad (two triangles) textured with a video frame texture. */
static void NoteVideo(D3DPRIMITIVETYPE t, UINT n, uintptr_t ret)
{
    if (s_videoFrame || n != 2 || (t != D3DPT_TRIANGLESTRIP && t != D3DPT_TRIANGLEFAN && t != D3DPT_TRIANGLELIST)) return;
    if ((s_fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW && !s_curVs && ret < game::addr::CodeSectionEnd && IsVideoTexture(s_tex0))
        s_videoFrame = true;
}

static float ShiftRhw(float* v, UINT stride, UINT count)
{
    if (count == 0 || count > 8 || stride < 16) return 0.0f;
    float mn = 1e9f, mx = -1e9f;
    for (UINT i = 0; i < count; i++) {
        float x = *(float*)((char*)v + i * stride);
        mn = x < mn ? x : mn; mx = x > mx ? x : mx;
    }
    if (mx - mn > s_W * 0.5f) {
        // Full-screen quad: a video frame is pillarboxed, anything else (fades) keeps covering the screen.
        if (!g_cfg.pillarboxVideos || s_off <= 0.0f || !IsVideoTexture(s_tex0)) return 0.0f;
        for (UINT i = 0; i < count; i++) { float* x = (float*)((char*)v + i * stride); *x = MapX(*x); }
        return 1e-30f;      // non-zero marker: caller restores from its copy
    }
    float dx = MapX(mn) - mn;
    const float cs = CursorScale();
    float minY = 1e9f;
    for (UINT i = 0; i < count; i++) { float y = *(float*)((char*)v + i * stride + 4); minY = y < minY ? y : minY; }
    for (UINT i = 0; i < count; i++) {
        float* p = (float*)((char*)v + i * stride);
        p[0] = mn + (p[0] - mn) * cs + dx;       // scale about the tip (top-left), then shift
        p[1] = minY + (p[1] - minY) * cs;
    }
    return dx != 0.0f ? dx : 1e-20f;             // non-zero: caller restores from its copy
}

/** @brief SetViewport hook: logs viewport changes while tracing. */
static HRESULT STDMETHODCALLTYPE hk_SetVP(Dev* d, const D3DVIEWPORT9* vp)
{
    if (vp && s_traceFrames > 0 && s_traceDraws < 600) {
        char st[256] = "", *q = st;
        uintptr_t* sp = (uintptr_t*)_AddressOfReturnAddress();
        for (int i = 0, k = 0; i < 64 && k < 8; i++)
            if (sp[i] >= game::addr::CodeSectionBegin && sp[i] < game::addr::CodeSectionEnd) { q += sprintf(q, " %X", (unsigned)sp[i]); k++; }
        Log("2d viewport %lu,%lu %lux%lu z%.2f-%.2f stack%s", vp->X, vp->Y, vp->Width, vp->Height, vp->MinZ, vp->MaxZ, st);
        s_traceDraws++;
    }
    return o_SetVP(d, vp);
}

/** @brief DrawPrimitive hook: remaps the cursor quad and draws black bars around pillarboxed video. */
static HRESULT STDMETHODCALLTYPE hk_DP(Dev* d, D3DPRIMITIVETYPE t, UINT start, UINT n)
{
    TraceDraw("DP", (uintptr_t)_ReturnAddress(), t, n, nullptr, 0);
    NoteVideo(t, n, (uintptr_t)_ReturnAddress());
    if ((s_fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW && !s_curVs && s_vb0 && s_vbStride &&
        (uintptr_t)_ReturnAddress() < game::addr::CodeSectionEnd && Rhw2dActive()) {
        UINT count = VertexCount(t, n);
        void* p = nullptr;
        if (count <= 8 && s_vbStride <= 64 &&
            SUCCEEDED(s_vb0->Lock(s_vbOff + start * s_vbStride, count * s_vbStride, &p, 0))) {
            uint8_t saved[8 * 64];
            memcpy(saved, p, count * s_vbStride);
            float dx = ShiftRhw((float*)p, s_vbStride, count);
            s_vb0->Unlock();
            if (dx == 0.0f) return o_DP(d, t, start, n);
            if (dx == 1e-30f) {         // video frame: black bars instead of the game's grey clear colour
                D3DRECT bars[2] = { { 0, 0, (LONG)s_off, (LONG)g_bbH },
                                    { (LONG)(s_W - s_off), 0, (LONG)s_W, (LONG)g_bbH } };
                d->Clear(2, bars, D3DCLEAR_TARGET, D3DCOLOR_XRGB(0, 0, 0), 1.0f, 0);
            }
            HRESULT hr = o_DP(d, t, start, n);
            if (SUCCEEDED(s_vb0->Lock(s_vbOff + start * s_vbStride, count * s_vbStride, &p, 0))) {
                memcpy(p, saved, count * s_vbStride);      // restore the game's vertex data
                s_vb0->Unlock();
            }
            return hr;
        }
    }
    return o_DP(d, t, start, n);
}
/** @brief DrawIndexedPrimitive hook: notes that a 3D scene was drawn this frame. */
static HRESULT STDMETHODCALLTYPE hk_DIP(Dev* d, D3DPRIMITIVETYPE t, INT base, UINT mn, UINT nv, UINT si, UINT n)
{
    TraceDraw("DIP", (uintptr_t)_ReturnAddress(), t, n, nullptr, 0);
    if (s_curVs && s_curKind == VS_OTHER) MenuBg_NoteScene();
    return o_DIP(d, t, base, mn, nv, si, n);
}
/** @brief DrawPrimitiveUP hook: remaps small pre-transformed quads (the cursor) on a copy. */
static HRESULT STDMETHODCALLTYPE hk_DPUP(Dev* d, D3DPRIMITIVETYPE t, UINT n, const void* v, UINT stride)
{
    TraceDraw("DPUP", (uintptr_t)_ReturnAddress(), t, n, v, stride);
    NoteVideo(t, n, (uintptr_t)_ReturnAddress());
    if ((s_fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW && !s_curVs && v &&
        (uintptr_t)_ReturnAddress() < game::addr::CodeSectionEnd && Rhw2dActive()) {
        UINT count = VertexCount(t, n);
        if (count <= 8 && stride >= 16 && stride <= 64) {
            uint8_t tmp[8 * 64];
            memcpy(tmp, v, count * stride);
            if (ShiftRhw((float*)tmp, stride, count) != 0.0f) return o_DPUP(d, t, n, tmp, stride);
        }
    }
    return o_DPUP(d, t, n, v, stride);
}
/** @brief DrawIndexedPrimitiveUP hook: trace only. */
static HRESULT STDMETHODCALLTYPE hk_DIPUP(Dev* d, D3DPRIMITIVETYPE t, UINT mn, UINT nv, UINT n, const void* ix,
                                          D3DFORMAT f, const void* v, UINT stride)
{
    TraceDraw("DIPUP", (uintptr_t)_ReturnAddress(), t, n, v, stride);
    return o_DIPUP(d, t, mn, nv, n, ix, f, v, stride);
}

/** @brief Hooks the device methods used to follow and remap 2D draws. */
void Ui2D_Install(IDirect3DDevice9* dev)
{
    void** vt = *(void***)dev;
    VTableHook(vt, 37,  (void*)&hk_SetRT,       (void**)&o_SetRT);
    VTableHook(vt, 47,  (void*)&hk_SetVP,       (void**)&o_SetVP);
    VTableHook(vt, 65,  (void*)&hk_SetTexture,  (void**)&o_SetTexture);
    VTableHook(vt, 81,  (void*)&hk_DP,          (void**)&o_DP);
    VTableHook(vt, 82,  (void*)&hk_DIP,         (void**)&o_DIP);
    VTableHook(vt, 83,  (void*)&hk_DPUP,        (void**)&o_DPUP);
    VTableHook(vt, 84,  (void*)&hk_DIPUP,       (void**)&o_DIPUP);
    VTableHook(vt, 89,  (void*)&hk_SetFVF,      (void**)&o_SetFVF);
    VTableHook(vt, 94,  (void*)&hk_SetVSConstF, (void**)&o_SetVSConstF);
    VTableHook(vt, 100, (void*)&hk_SetStream,   (void**)&o_SetStream);
    lighting::ShaderRegistry::Get().AddBindObserver(&OnBind);
    Log("2d: hooks installed");
}

// GUI renderer detours. They are installed after SteamStub has decrypted .text.
typedef void(__cdecl* DrawRect_t)(void* r, float* screen, float* uv, void* a4, void* a5, void* a6);
typedef void(__thiscall* DrawText_t)(void* self, void* r, unsigned idx, float x, float y, void* a5, void* a6);
static DrawRect_t o_DrawRect = nullptr;
static DrawText_t o_DrawText = nullptr;

/** @brief GuiDrawRect detour: remaps the screen rectangle into the band unless it spans the full width. */
static void __cdecl hk_DrawRect(void* r, float* screen, float* uv, void* a4, void* a5, void* a6)
{
    if (g_dev) MenuBg_BeforeGui(g_dev);
    if (screen && PillarboxActive()) {
        // Full-width rects (fades, backdrops, loading screen black) keep covering the screen.
        bool full = screen[0] <= 1.0f && screen[2] >= s_W - 1.0f;
        if (!full) {
            float rc[4] = { MapX(screen[0]), screen[1], MapX(screen[2]), screen[3] };
            o_DrawRect(r, rc, uv, a4, a5, a6);
            return;
        }
    }
    o_DrawRect(r, screen, uv, a4, a5, a6);
}

/** @brief GuiDrawText detour: remaps the string origin and narrows the glyph scale. */
static void __fastcall hk_DrawText(void* self, void* /*edx*/, void* r, unsigned idx, float x, float y, void* a5, void* a6)
{
    MenuBg_NoteText();
    if (PillarboxActive()) {
        s_inText = true;
        o_DrawText(self, r, idx, MapX(x), y, a5, a6);
        s_inText = false;
        GlyphText_OnDraw(self, idx, MapX(x), y, s_scale, (unsigned)(uintptr_t)a5);
        return;
    }
    o_DrawText(self, r, idx, x, y, a5, a6);
    GlyphText_OnDraw(self, idx, x, y, 1.0f, (unsigned)(uintptr_t)a5);
}

using OpenDialog = void(__thiscall*)(void*, int);
static OpenDialog o_OpenDialog = nullptr;   ///< original DialogOpen

// Offsets in the game's modal dialog and menu objects.
static constexpr size_t kDialogTextId = 0xAFC;      ///< text id of the dialog
static constexpr size_t kDialogTop = 0x8D8;         ///< dialog top edge (float, 0..1)
static constexpr size_t kMenuBodyBottom = 0x258;    ///< bottom of the menu body rectangle (float)
static constexpr size_t kMenuHeaderTop = 0x240;     ///< top of the menu title rectangle (float)

/**
 * @brief Top edge for the timed save notices.
 *
 * The notices use the modal dialog's normal centred text box, with the game's own text, font,
 * wrapping and duration. The dialog opens over the current menu; MenuSetBodyRect and
 * MenuSetTitleRect store its body and title rectangles. Stock save slots end at 0.78; taller
 * layouts can use the gap above their header.
 */
static float SaveNoticeTop()
{
    const auto* menu = *reinterpret_cast<const uint8_t* const*>(game::addr::MenuCurrentB);
    if (!menu) return .80f;
    const float bottom = *reinterpret_cast<const float*>(menu + kMenuBodyBottom);
    const float headerTop = *reinterpret_cast<const float*>(menu + kMenuHeaderTop);
    const float below = std::max(.80f, bottom + .04f);
    if (below <= .85f) return below;
    if (headerTop >= .14f) return headerTop - .12f;
    return .85f;
}

static void* s_lastDialog = nullptr;   ///< most recent dialog object seen

/** @brief DialogOpen detour: positions the save notices below the menu list. */
static void __fastcall hk_OpenDialog(void* dialog, void*, int config)
{
    auto* fields = static_cast<uint8_t*>(dialog);
    const int textId = *reinterpret_cast<const int*>(fields + kDialogTextId);
    s_lastDialog = dialog;
    Log("2d: dialog %p opens text id 0x%X config %d", dialog, textId, config);
    if (textId == 0xF94 || textId == 0xF95 || textId == 0xF9D || textId == 0xFA1)
        *reinterpret_cast<float*>(fields + kDialogTop) = SaveNoticeTop();
    o_OpenDialog(dialog, config);
}

/** @brief Dev command "dialog <id> [config]": reopens the last modal dialog with another text id. */
void Ui2D_OpenDialog(int textId, int config)
{
    if (!s_lastDialog || !o_OpenDialog) { Log("cmd: no dialog seen yet"); return; }
    *reinterpret_cast<int*>(static_cast<uint8_t*>(s_lastDialog) + kDialogTextId) = textId;
    hk_OpenDialog(s_lastDialog, nullptr, config);
}

/** @brief Installs the code detours (DialogOpen, GuiDrawRect, GuiDrawText) after verifying their prologues. */
void Ui2D_InstallCodeHooks()
{
    static const uint8_t kOpenDialog[] = { 0x81, 0xEC, 0x0C, 0x02, 0x00, 0x00 };
    if (CheckBytes(game::addr::DialogOpen, kOpenDialog, sizeof kOpenDialog))
        o_OpenDialog = (OpenDialog)Detour(game::addr::DialogOpen, sizeof kOpenDialog, (void*)&hk_OpenDialog);
    Log("2d: saving notice placement %s", o_OpenDialog ? "ok" : "FAILED");
    static const uint8_t kRect[] = { 0x83, 0xEC, 0x1C, 0x53, 0x8B, 0x5C, 0x24, 0x28 };
    static const uint8_t kText[] = { 0x8B, 0x44, 0x24, 0x08, 0x83, 0xEC, 0x14 };
    if (CheckBytes(game::addr::GuiDrawRect, kRect, sizeof kRect))
        o_DrawRect = (DrawRect_t)Detour(game::addr::GuiDrawRect, sizeof kRect, (void*)&hk_DrawRect);
    if (CheckBytes(game::addr::GuiDrawText, kText, sizeof kText))
        o_DrawText = (DrawText_t)Detour(game::addr::GuiDrawText, sizeof kText, (void*)&hk_DrawText);
    g_ui.hooked = o_DrawRect && o_DrawText;
    Log("2d: GUI hooks rect %s, text %s", o_DrawRect ? "ok" : "FAILED", o_DrawText ? "ok" : "FAILED");
}
