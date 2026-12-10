/**
 * @file restrack.cpp
 * @brief Tracks Direct3D resources that block IDirect3DDevice9::Reset.
 *
 * Reset fails with D3DERR_INVALIDCALL while any D3DPOOL_DEFAULT resource, render target, depth
 * surface, state block or extra swap chain is alive. The stock game sometimes leaks one across
 * Alt-Tab and then crashes. Each such object is recorded with its creator (caller address, thread,
 * size) and dropped when its last reference goes, so a failing Reset can list what is still alive.
 */
#include "platform/common.h"
#include <intrin.h>
#include <unordered_map>

/** @brief One tracked object: type name, creator address and thread, size or format info, creation time. */
struct Rec { const char* type; uintptr_t caller; DWORD thread; UINT a, b; int fmt; double t; };
static SRWLOCK s_lock = SRWLOCK_INIT;           ///< guards s_live and s_rel
static std::unordered_map<void*, Rec> s_live;   ///< live tracked objects

typedef ULONG(STDMETHODCALLTYPE* Rel_t)(IUnknown*);
/** @brief Original Release of one vtable; textures, surfaces and buffers each have their own. */
struct VtRel { void** vt; Rel_t orig; };
static VtRel s_rel[16];
static int s_relN = 0;

/** @brief Original Release for a vtable, or null if not hooked. */
static Rel_t OrigRelease(void** vt)
{
    for (int i = 0; i < s_relN; i++) if (s_rel[i].vt == vt) return s_rel[i].orig;
    return nullptr;
}

/** @brief Release hook: forgets the object when its reference count reaches zero. */
static ULONG STDMETHODCALLTYPE hk_Release(IUnknown* o)
{
    Rel_t orig = OrigRelease(*(void***)o);
    ULONG r = orig(o);
    if (r == 0) {
        AcquireSRWLockExclusive(&s_lock);
        s_live.erase(o);
        ReleaseSRWLockExclusive(&s_lock);
    }
    return r;
}

/** @brief Hooks Release in the object's vtable once per vtable. */
static void HookRelease(void* obj)
{
    void** vt = *(void***)obj;
    AcquireSRWLockExclusive(&s_lock);
    bool known = OrigRelease(vt) != nullptr;
    if (!known && s_relN < 16) {
        s_rel[s_relN] = { vt, (Rel_t)vt[2] };
        s_relN++;
        void* h = (void*)&hk_Release;
        WriteBytes((uintptr_t)&vt[2], &h, sizeof h);
    }
    ReleaseSRWLockExclusive(&s_lock);
}

/** @brief Records a newly created object. */
static void Track(void* obj, const char* type, uintptr_t caller, UINT a, UINT b, int fmt)
{
    if (!obj) return;
    HookRelease(obj);
    AcquireSRWLockExclusive(&s_lock);
    s_live[obj] = { type, caller, GetCurrentThreadId(), a, b, fmt, Uptime() };
    ReleaseSRWLockExclusive(&s_lock);
}

// Device method hooks. Each logs nothing itself; it passes the created object to Track().
#define RET (uintptr_t)_ReturnAddress()
typedef IDirect3DDevice9 Dev;

typedef HRESULT(STDMETHODCALLTYPE* CreateTexture_t)(Dev*, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DTexture9**, HANDLE*);
typedef HRESULT(STDMETHODCALLTYPE* CreateVolTex_t)(Dev*, UINT, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DVolumeTexture9**, HANDLE*);
typedef HRESULT(STDMETHODCALLTYPE* CreateCube_t)(Dev*, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DCubeTexture9**, HANDLE*);
typedef HRESULT(STDMETHODCALLTYPE* CreateVB_t)(Dev*, UINT, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9**, HANDLE*);
typedef HRESULT(STDMETHODCALLTYPE* CreateIB_t)(Dev*, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DIndexBuffer9**, HANDLE*);
typedef HRESULT(STDMETHODCALLTYPE* CreateRT_t)(Dev*, UINT, UINT, D3DFORMAT, D3DMULTISAMPLE_TYPE, DWORD, BOOL, IDirect3DSurface9**, HANDLE*);
typedef HRESULT(STDMETHODCALLTYPE* CreateOff_t)(Dev*, UINT, UINT, D3DFORMAT, D3DPOOL, IDirect3DSurface9**, HANDLE*);
typedef HRESULT(STDMETHODCALLTYPE* CreateSB_t)(Dev*, D3DSTATEBLOCKTYPE, IDirect3DStateBlock9**);
typedef HRESULT(STDMETHODCALLTYPE* EndSB_t)(Dev*, IDirect3DStateBlock9**);
typedef HRESULT(STDMETHODCALLTYPE* CreateSC_t)(Dev*, D3DPRESENT_PARAMETERS*, IDirect3DSwapChain9**);

static CreateTexture_t o_CreateTexture;
static CreateVolTex_t  o_CreateVolTex;
static CreateCube_t    o_CreateCube;
static CreateVB_t      o_CreateVB;
static CreateIB_t      o_CreateIB;
static CreateRT_t      o_CreateRT, o_CreateDS;
static CreateOff_t     o_CreateOff;
static CreateSB_t      o_CreateSB;
static EndSB_t         o_EndSB;
static CreateSC_t      o_CreateSC;

static HRESULT STDMETHODCALLTYPE hk_CreateTexture(Dev* d, UINT w, UINT h, UINT l, DWORD u, D3DFORMAT f, D3DPOOL p, IDirect3DTexture9** o, HANDLE* s)
{
    HRESULT hr = o_CreateTexture(d, w, h, l, u, f, p, o, s);
    if (SUCCEEDED(hr) && o && p == D3DPOOL_DEFAULT)
        Track(*o, (u & D3DUSAGE_RENDERTARGET) ? "texture (render target)" : (u & D3DUSAGE_DEPTHSTENCIL) ? "texture (depth)" : "texture", RET, w, h, f);
    return hr;
}
static HRESULT STDMETHODCALLTYPE hk_CreateVolTex(Dev* d, UINT w, UINT h, UINT dp, UINT l, DWORD u, D3DFORMAT f, D3DPOOL p, IDirect3DVolumeTexture9** o, HANDLE* s)
{
    HRESULT hr = o_CreateVolTex(d, w, h, dp, l, u, f, p, o, s);
    if (SUCCEEDED(hr) && o && p == D3DPOOL_DEFAULT) Track(*o, "volume texture", RET, w, h, f);
    return hr;
}
static HRESULT STDMETHODCALLTYPE hk_CreateCube(Dev* d, UINT e, UINT l, DWORD u, D3DFORMAT f, D3DPOOL p, IDirect3DCubeTexture9** o, HANDLE* s)
{
    HRESULT hr = o_CreateCube(d, e, l, u, f, p, o, s);
    if (SUCCEEDED(hr) && o && p == D3DPOOL_DEFAULT) Track(*o, (u & D3DUSAGE_RENDERTARGET) ? "cube texture (render target)" : "cube texture", RET, e, e, f);
    return hr;
}
static HRESULT STDMETHODCALLTYPE hk_CreateVB(Dev* d, UINT len, DWORD u, DWORD fvf, D3DPOOL p, IDirect3DVertexBuffer9** o, HANDLE* s)
{
    HRESULT hr = o_CreateVB(d, len, u, fvf, p, o, s);
    if (SUCCEEDED(hr) && o && p == D3DPOOL_DEFAULT) Track(*o, "vertex buffer", RET, len, 0, (int)fvf);
    return hr;
}
static HRESULT STDMETHODCALLTYPE hk_CreateIB(Dev* d, UINT len, DWORD u, D3DFORMAT f, D3DPOOL p, IDirect3DIndexBuffer9** o, HANDLE* s)
{
    HRESULT hr = o_CreateIB(d, len, u, f, p, o, s);
    if (SUCCEEDED(hr) && o && p == D3DPOOL_DEFAULT) Track(*o, "index buffer", RET, len, 0, f);
    return hr;
}
static HRESULT STDMETHODCALLTYPE hk_CreateRT(Dev* d, UINT w, UINT h, D3DFORMAT f, D3DMULTISAMPLE_TYPE m, DWORD q, BOOL lk, IDirect3DSurface9** o, HANDLE* s)
{
    Gfx_MapMsaa(&m, &q);
    HRESULT hr = o_CreateRT(d, w, h, f, m, q, lk, o, s);
    if (SUCCEEDED(hr) && o) Track(*o, "render target surface", RET, w, h, f);
    return hr;
}
static HRESULT STDMETHODCALLTYPE hk_CreateDS(Dev* d, UINT w, UINT h, D3DFORMAT f, D3DMULTISAMPLE_TYPE m, DWORD q, BOOL disc, IDirect3DSurface9** o, HANDLE* s)
{
    Gfx_MapMsaa(&m, &q);
    HRESULT hr = o_CreateDS(d, w, h, f, m, q, disc, o, s);
    if (SUCCEEDED(hr) && o) Track(*o, "depth-stencil surface", RET, w, h, f);
    return hr;
}
static HRESULT STDMETHODCALLTYPE hk_CreateOff(Dev* d, UINT w, UINT h, D3DFORMAT f, D3DPOOL p, IDirect3DSurface9** o, HANDLE* s)
{
    HRESULT hr = o_CreateOff(d, w, h, f, p, o, s);
    if (SUCCEEDED(hr) && o && p == D3DPOOL_DEFAULT) Track(*o, "offscreen surface", RET, w, h, f);
    return hr;
}
static HRESULT STDMETHODCALLTYPE hk_CreateSB(Dev* d, D3DSTATEBLOCKTYPE t, IDirect3DStateBlock9** o)
{
    HRESULT hr = o_CreateSB(d, t, o);
    if (SUCCEEDED(hr) && o) Track(*o, "state block", RET, t, 0, 0);
    return hr;
}
static HRESULT STDMETHODCALLTYPE hk_EndSB(Dev* d, IDirect3DStateBlock9** o)
{
    HRESULT hr = o_EndSB(d, o);
    if (SUCCEEDED(hr) && o) Track(*o, "state block (recorded)", RET, 0, 0, 0);
    return hr;
}
static HRESULT STDMETHODCALLTYPE hk_CreateSC(Dev* d, D3DPRESENT_PARAMETERS* pp, IDirect3DSwapChain9** o)
{
    HRESULT hr = o_CreateSC(d, pp, o);
    if (SUCCEEDED(hr) && o) Track(*o, "additional swap chain", RET, pp ? pp->BackBufferWidth : 0, pp ? pp->BackBufferHeight : 0, 0);
    return hr;
}

/** @brief Hooks the device's creation methods (vtable indices are IDirect3DDevice9 slots). */
void ResTrack_Install(IDirect3DDevice9* dev)
{
    void** vt = *(void***)dev;
    VTableHook(vt, 13, (void*)&hk_CreateSC,      (void**)&o_CreateSC);
    VTableHook(vt, 23, (void*)&hk_CreateTexture, (void**)&o_CreateTexture);
    VTableHook(vt, 24, (void*)&hk_CreateVolTex,  (void**)&o_CreateVolTex);
    VTableHook(vt, 25, (void*)&hk_CreateCube,    (void**)&o_CreateCube);
    VTableHook(vt, 26, (void*)&hk_CreateVB,      (void**)&o_CreateVB);
    VTableHook(vt, 27, (void*)&hk_CreateIB,      (void**)&o_CreateIB);
    VTableHook(vt, 28, (void*)&hk_CreateRT,      (void**)&o_CreateRT);
    VTableHook(vt, 29, (void*)&hk_CreateDS,      (void**)&o_CreateDS);
    VTableHook(vt, 36, (void*)&hk_CreateOff,     (void**)&o_CreateOff);
    VTableHook(vt, 59, (void*)&hk_CreateSB,      (void**)&o_CreateSB);
    VTableHook(vt, 61, (void*)&hk_EndSB,         (void**)&o_EndSB);
    Log("restrack: tracking DEFAULT-pool resources, render targets, state blocks");
}

/** @brief Number of tracked objects still alive. */
int ResTrack_LiveCount()
{
    AcquireSRWLockShared(&s_lock);
    int n = (int)s_live.size();
    ReleaseSRWLockShared(&s_lock);
    return n;
}

/** @brief Logs up to 40 live tracked objects with their creators. */
void ResTrack_LogLive(const char* why)
{
    AcquireSRWLockShared(&s_lock);
    Log("restrack: %s - %zu object(s) alive that block a device Reset", why, s_live.size());
    int shown = 0;
    for (auto& kv : s_live) {
        if (shown++ >= 40) { Log("restrack:   ... and %zu more", s_live.size() - 40); break; }
        const Rec& r = kv.second;
        char who[160];
        ModOffset(r.caller, who, sizeof who);
        Log("restrack:   %p %-26s %ux%u fmt %d, created by %s on thread %lu (%s) at %.1f s",
            kv.first, r.type, r.a, r.b, r.fmt, who, r.thread,
            r.thread == g_renderThread ? "render" : "other", r.t);
    }
    ReleaseSRWLockShared(&s_lock);
}
