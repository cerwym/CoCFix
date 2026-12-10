/**
 * @file shader_registry.cpp
 * @brief Shader registry: hooks shader creation and binding, names shaders, swaps in replacements.
 *
 * Binds happen on the game's render thread. The maps are still guarded by an SRW lock because
 * shaders may be created on a loader thread.
 */
#include "platform/common.h"
#include "features/lighting/shader_registry.h"
#include "features/lighting/shader_names.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <unordered_map>

namespace lighting {
namespace {
typedef IDirect3DDevice9 Dev;
typedef HRESULT(STDMETHODCALLTYPE* CreateVS_t)(Dev*, const DWORD*, IDirect3DVertexShader9**);
typedef HRESULT(STDMETHODCALLTYPE* SetVS_t)(Dev*, IDirect3DVertexShader9*);
typedef HRESULT(STDMETHODCALLTYPE* CreatePS_t)(Dev*, const DWORD*, IDirect3DPixelShader9**);
typedef HRESULT(STDMETHODCALLTYPE* SetPS_t)(Dev*, IDirect3DPixelShader9*);
CreateVS_t o_CreateVS = nullptr; SetVS_t o_SetVS = nullptr;
CreatePS_t o_CreatePS = nullptr; SetPS_t o_SetPS = nullptr;
Dev* s_dev = nullptr;

using Key = std::pair<int, std::string>;   ///< (stage, shader name)
/** @brief Builds a map key. */
Key K(Stage s, const std::string& n) { return { (int)s, n }; }

SRWLOCK s_lock = SRWLOCK_INIT;                                       ///< guards the maps below
std::unordered_map<void*, std::unique_ptr<GameShader>> s_objects;   ///< game object to info (never erased)
std::vector<std::unique_ptr<GameShader>> s_superseded;              ///< info of objects whose address was reused
std::map<Key, std::vector<void*>> s_byName;                          ///< (stage, name) to game objects
std::map<Key, IUnknown*> s_replByName;                               ///< replacements; owns one reference each
std::unordered_map<void*, IUnknown*> s_replByObject;                 ///< bind-time lookup, not owning
std::vector<BindObserver> s_observers;
/** @brief A replaced shader awaiting release. */
struct Retired { IUnknown* obj; uint64_t frame; };
std::vector<Retired> s_retired;                                      ///< released two frames later
uint64_t s_frame = 0;
ShaderRegistry::Stats s_stats;
std::string s_probe;                                                 ///< vertex shader name prefix to probe; render thread only
const GameShader* s_curVs = nullptr;                                 ///< vertex shader currently bound

// Name source: the SHADERS\ file opened last, on this thread or (within 2 s) on any thread.
thread_local std::string t_file;
thread_local Stage t_fileStage = Stage::Pixel;
SRWLOCK s_fileLock = SRWLOCK_INIT;
std::string s_file;
Stage s_fileStage = Stage::Pixel;
DWORD s_fileTick = 0;

/** @brief Takes the pending shader file name for a stage, preferring this thread's. */
std::string TakeFileName(Stage st)
{
    std::string n;
    if (!t_file.empty() && t_fileStage == st) n.swap(t_file);
    AcquireSRWLockExclusive(&s_fileLock);
    if (n.empty() && !s_file.empty() && s_fileStage == st && GetTickCount() - s_fileTick < 2000) n.swap(s_file);
    else if (!n.empty() && s_file == n) s_file.clear();
    ReleaseSRWLockExclusive(&s_fileLock);
    return n;
}

/** @brief Registers a created shader: copies its bytecode, names it, links any existing replacement. */
void Record(Stage st, void* obj, const DWORD* fn)
{
    auto g = std::make_unique<GameShader>();
    size_t n = TokenCount(fn, 1 << 16);
    g->stage = st;
    g->object = obj;
    if (n) g->bytecode.assign(fn, fn + n);
    g->name = TakeFileName(st);
    if (g->name.empty() && n) g->name = DebugPathName(fn, n);
    AcquireSRWLockExclusive(&s_lock);
    // The game may release a shader and get a new one at the same address: forget what the old
    // object was (its name entry and replacement) and keep its info alive, so pointers stay valid.
    auto prev = s_objects.find(obj);
    if (prev != s_objects.end()) {
        const GameShader& old = *prev->second;
        if (!old.name.empty()) {
            auto& v = s_byName[K(old.stage, old.name)];
            v.erase(std::remove(v.begin(), v.end(), obj), v.end());
        }
        s_replByObject.erase(obj);
        s_superseded.push_back(std::move(prev->second));
    }
    if (g->name.empty()) s_stats.unnamed++;
    else {
        s_stats.named++;
        s_byName[K(st, g->name)].push_back(obj);
        auto r = s_replByName.find(K(st, g->name));
        if (r != s_replByName.end()) s_replByObject[obj] = r->second;
    }
    s_objects[obj] = std::move(g);
    ReleaseSRWLockExclusive(&s_lock);
}

/** @brief Looks up a shader being bound; sets @p use to its replacement when one exists. */
const GameShader* Bind(Stage st, void* obj, void** use)
{
    const GameShader* info = nullptr;
    IUnknown* r = nullptr;
    if (obj) {
        AcquireSRWLockShared(&s_lock);
        auto it = s_objects.find(obj);
        if (it != s_objects.end()) info = it->second.get();
        if (!s_replByObject.empty()) {
            auto ri = s_replByObject.find(obj);
            if (ri != s_replByObject.end()) r = ri->second;
        }
        ReleaseSRWLockShared(&s_lock);
    }
    for (auto ob : s_observers) ob(st, obj, info);
    if (r) { *use = r; s_stats.swapsThisFrame++; s_stats.swapsTotal++; }
    return info;
}

/** @brief Logs c11 and c88..c94 of the vertex shader constants. */
void LogConstants(Dev* d, const std::string& name)
{
    float v[96 * 4] = {};
    if (FAILED(d->GetVertexShaderConstantF(0, v, 96))) { Log("lighting: GetVertexShaderConstantF failed"); return; }
    const float* c = v + 11 * 4;
    Log("lighting: constants after a draw with %s: c11 = (%g %g %g %g), |c11.xyz| = %g", name.c_str(),
        c[0], c[1], c[2], c[3], sqrtf(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]));
    for (int r = 88; r <= 94; r++)
        Log("lighting:   c%d = (%g %g %g %g)", r, v[r * 4], v[r * 4 + 1], v[r * 4 + 2], v[r * 4 + 3]);
}

// Device hooks: shader creation and binding.
HRESULT STDMETHODCALLTYPE hk_CreateVS(Dev* d, const DWORD* fn, IDirect3DVertexShader9** out)
{
    HRESULT hr = o_CreateVS(d, fn, out);
    if (SUCCEEDED(hr) && out && *out) Record(Stage::Vertex, *out, fn);
    return hr;
}
HRESULT STDMETHODCALLTYPE hk_CreatePS(Dev* d, const DWORD* fn, IDirect3DPixelShader9** out)
{
    HRESULT hr = o_CreatePS(d, fn, out);
    if (SUCCEEDED(hr) && out && *out) Record(Stage::Pixel, *out, fn);
    return hr;
}
HRESULT STDMETHODCALLTYPE hk_SetVS(Dev* d, IDirect3DVertexShader9* vs)
{
    if (!s_probe.empty() && s_curVs && s_curVs->name.rfind(s_probe, 0) == 0) { LogConstants(d, s_curVs->name); s_probe.clear(); }
    void* use = vs;
    s_curVs = Bind(Stage::Vertex, vs, &use);
    return o_SetVS(d, (IDirect3DVertexShader9*)use);
}
HRESULT STDMETHODCALLTYPE hk_SetPS(Dev* d, IDirect3DPixelShader9* ps)
{
    void* use = ps;
    Bind(Stage::Pixel, ps, &use);
    return o_SetPS(d, (IDirect3DPixelShader9*)use);
}
}  // namespace

ShaderRegistry& ShaderRegistry::Get() { static ShaderRegistry r; return r; }

/** @brief Hooks CreateVertexShader, SetVertexShader, CreatePixelShader and SetPixelShader. */
void ShaderRegistry::Install(IDirect3DDevice9* dev)
{
    s_dev = dev;
    void** vt = *(void***)dev;
    VTableHook(vt, 91, (void*)&hk_CreateVS, (void**)&o_CreateVS);
    VTableHook(vt, 92, (void*)&hk_SetVS, (void**)&o_SetVS);
    VTableHook(vt, 106, (void*)&hk_CreatePS, (void**)&o_CreatePS);
    VTableHook(vt, 107, (void*)&hk_SetPS, (void**)&o_SetPS);
    Log("lighting: shader registry hooks installed");
}

/** @brief Remembers the last SHADERS\ file opened, used to name the next created shader. */
void ShaderRegistry::NoteFileOpened(const char* path)
{
    std::string stem;
    Stage st;
    if (!ShaderFileStem(path, stem, st)) return;
    t_file = stem;
    t_fileStage = st;
    AcquireSRWLockExclusive(&s_fileLock);
    s_file = stem;
    s_fileStage = st;
    s_fileTick = GetTickCount();
    ReleaseSRWLockExclusive(&s_fileLock);
}

const GameShader* ShaderRegistry::Find(Stage st, const std::string& name) const
{
    const GameShader* g = nullptr;
    AcquireSRWLockShared(&s_lock);
    auto it = s_byName.find(K(st, name));
    if (it != s_byName.end() && !it->second.empty()) g = s_objects[it->second.back()].get();
    ReleaseSRWLockShared(&s_lock);
    return g;
}

const GameShader* ShaderRegistry::Lookup(void* obj) const
{
    const GameShader* g = nullptr;
    AcquireSRWLockShared(&s_lock);
    auto it = s_objects.find(obj);
    if (it != s_objects.end()) g = it->second.get();
    ReleaseSRWLockShared(&s_lock);
    return g;
}

std::vector<GameShaderRef> ShaderRegistry::Names() const
{
    std::vector<GameShaderRef> out;
    AcquireSRWLockShared(&s_lock);
    for (auto& kv : s_byName) if (!kv.second.empty()) out.push_back({ (Stage)kv.first.first, kv.first.second });
    ReleaseSRWLockShared(&s_lock);
    return out;
}

/** @brief Creates a shader through the original functions so it is neither named nor swapped. */
HRESULT ShaderRegistry::CreateOwn(Stage st, const DWORD* code, IUnknown** out)
{
    *out = nullptr;
    if (!s_dev || !code) return E_FAIL;
    if (st == Stage::Vertex) {
        IDirect3DVertexShader9* v = nullptr;
        HRESULT hr = o_CreateVS(s_dev, code, &v);
        *out = v;
        return hr;
    }
    IDirect3DPixelShader9* p = nullptr;
    HRESULT hr = o_CreatePS(s_dev, code, &p);
    *out = p;
    return hr;
}

/** @brief Sets or removes the replacement for a named shader; the old one is released later. */
void ShaderRegistry::SetReplacement(Stage st, const std::string& name, IUnknown* repl)
{
    Key k = K(st, name);
    if (repl) repl->AddRef();
    AcquireSRWLockExclusive(&s_lock);
    IUnknown* old = nullptr;
    auto it = s_replByName.find(k);
    if (it != s_replByName.end()) { old = it->second; s_replByName.erase(it); }
    if (repl) s_replByName[k] = repl;
    auto bn = s_byName.find(k);
    if (bn != s_byName.end())
        for (void* o : bn->second) { if (repl) s_replByObject[o] = repl; else s_replByObject.erase(o); }
    if (old) s_retired.push_back({ old, s_frame });
    ReleaseSRWLockExclusive(&s_lock);
}

bool ShaderRegistry::HasReplacement(Stage st, const std::string& name) const
{
    AcquireSRWLockShared(&s_lock);
    bool has = s_replByName.count(K(st, name)) != 0;
    ReleaseSRWLockShared(&s_lock);
    return has;
}

void ShaderRegistry::RetainOnly(const std::vector<GameShaderRef>& keep)
{
    std::vector<Key> drop;
    AcquireSRWLockShared(&s_lock);
    for (auto& kv : s_replByName) {
        bool kept = false;
        for (auto& g : keep) if (K(g.stage, g.name) == kv.first) kept = true;
        if (!kept) drop.push_back(kv.first);
    }
    ReleaseSRWLockShared(&s_lock);
    for (auto& k : drop) SetReplacement((Stage)k.first, k.second, nullptr);
}

void ShaderRegistry::ClearReplacements() { RetainOnly({}); }

size_t ShaderRegistry::ReplacementCount() const
{
    AcquireSRWLockShared(&s_lock);
    size_t n = s_replByName.size();
    ReleaseSRWLockShared(&s_lock);
    return n;
}

void ShaderRegistry::AddBindObserver(BindObserver ob) { s_observers.push_back(ob); }

ShaderRegistry::Stats ShaderRegistry::GetStats() const { return s_stats; }

/** @brief Per frame: rolls the swap counters and releases replacements retired two frames ago. */
void ShaderRegistry::FrameEnd()
{
    s_stats.swapsLastFrame = s_stats.swapsThisFrame;
    s_stats.swapsThisFrame = 0;
    s_frame++;
    std::vector<IUnknown*> release;
    AcquireSRWLockExclusive(&s_lock);
    for (size_t i = 0; i < s_retired.size();) {
        if (s_retired[i].frame + 2 <= s_frame) { release.push_back(s_retired[i].obj); s_retired.erase(s_retired.begin() + i); }
        else i++;
    }
    ReleaseSRWLockExclusive(&s_lock);
    for (auto o : release) o->Release();
}

void ShaderRegistry::LogNames() const
{
    AcquireSRWLockShared(&s_lock);
    for (auto& kv : s_byName)
        Log("lighting: %s %-40s x%u%s", kv.first.first == (int)Stage::Vertex ? "VS" : "PS", kv.first.second.c_str(),
            (unsigned)kv.second.size(), s_replByName.count(kv.first) ? "  -> replaced" : "");
    Log("lighting: %u named, %u unnamed shaders; %u replacements; %u swaps last frame",
        s_stats.named, s_stats.unnamed, (unsigned)s_replByName.size(), s_stats.swapsLastFrame);
    ReleaseSRWLockShared(&s_lock);
}

void ShaderRegistry::ProbeVertexConstants(const std::string& prefix) { s_probe = prefix; }

}  // namespace lighting
