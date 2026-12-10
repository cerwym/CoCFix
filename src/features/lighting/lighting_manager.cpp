/**
 * @file lighting_manager.cpp
 * @brief Lighting manager: mode and custom profile state, debounced rebuild of shader replacements.
 */
#include "platform/common.h"
#include "features/lighting/lighting_manager.h"
#include "features/lighting/shader_registry.h"
#include "features/lighting/shader_compiler.h"
#include "features/lighting/bytecode_transforms.h"
#include <cstdio>
#include <optional>

namespace lighting {
namespace {
const DWORD kDebounceMs = 250;           ///< delay between the last change and a rebuild
Mode s_mode = Mode::Xbox;
Profile s_pc, s_xbox, s_custom;
bool s_hasCustom = false;
std::optional<Profile> s_saved;          ///< the custom profile as on disk (none = never saved)
bool s_ready = false, s_pending = false; ///< Init done; rebuild requested
DWORD s_dirtyAt = 0;                     ///< tick of the last change
uint32_t s_builtForNamed = 0;            ///< named-shader count at the last build
std::vector<ShaderState> s_states;       ///< result of the last build
std::vector<std::string> s_missing;      ///< profile shaders the game does not have

std::string FirstLine(const std::string& s) { return s.substr(0, s.find('\n')); }
}  // namespace

const char* ModeName(Mode m) { return m == Mode::Pc ? "PC" : m == Mode::Custom ? "Custom" : "Xbox"; }

bool ParseMode(const std::string& s, Mode& m)
{
    if (!_stricmp(s.c_str(), "pc")) m = Mode::Pc;
    else if (!_stricmp(s.c_str(), "xbox")) m = Mode::Xbox;
    else if (!_stricmp(s.c_str(), "custom")) m = Mode::Custom;
    else return false;
    return true;
}

LightingManager& LightingManager::Get() { static LightingManager m; return m; }
std::wstring LightingManager::Root() const { return g_dir + L"cocfix_lighting\\"; }

/** @brief Loads built-in profiles, the d3dx compiler, the configured mode and custom profile. */
void LightingManager::Init()
{
    s_pc = BuiltInPc();
    s_xbox = BuiltInXbox();
    ShaderCompiler::Get().Load(g_dir + L"d3dx9_28.dll");
    if (!ParseMode(g_cfg.lightingMode, s_mode)) {
        Log("lighting: unknown Mode '%s', using Xbox", g_cfg.lightingMode.c_str());
        s_mode = Mode::Xbox;
    }
    if (!g_cfg.lightingProfile.empty()) {
        Profile p;
        std::string err;
        if (LoadProfile(Root(), g_cfg.lightingProfile, p, err)) { s_custom = p; s_saved = p; s_hasCustom = true; }
        else Log("lighting: custom profile '%s' not loaded: %s", g_cfg.lightingProfile.c_str(), err.c_str());
    }
    s_ready = true;
    MarkDirty();
    Log("lighting: mode %s, custom profile %s, shader compiler %s", ModeName(s_mode),
        s_hasCustom ? s_custom.name.c_str() : "(none)", ShaderCompiler::Get().Available() ? "ready" : "UNAVAILABLE");
}

Mode LightingManager::GetMode() const { return s_mode; }

/** @brief Switches mode, saves it to the config and rebuilds on the next Tick. */
void LightingManager::SetMode(Mode m)
{
    if (m == s_mode) return;
    s_mode = m;
    if (m == Mode::Custom) EditCustom();
    g_cfg.lightingMode = ModeName(m);
    ConfigSave();
    RebuildNow();
    Log("lighting: mode -> %s", ModeName(m));
}

const Profile& LightingManager::Active() const
{
    if (s_mode == Mode::Pc) return s_pc;
    if (s_mode == Mode::Custom && s_hasCustom) return s_custom;
    return s_xbox;
}

bool LightingManager::HasCustom() const { return s_hasCustom; }
const std::string& LightingManager::CustomName() const { return s_custom.name; }

Profile& LightingManager::EditCustom()
{
    if (!s_hasCustom) { s_custom = CloneProfile(s_xbox, "Custom"); s_hasCustom = true; s_saved.reset(); }
    return s_custom;
}

bool LightingManager::SelectCustom(const std::string& name, std::string& err)
{
    Profile p;
    if (!LoadProfile(Root(), name, p, err)) return false;
    s_custom = p;
    s_saved = p;
    s_hasCustom = true;
    g_cfg.lightingProfile = name;
    ConfigSave();
    if (s_mode == Mode::Custom) RebuildNow();
    return true;
}

void LightingManager::AdoptCustom(Profile p)
{
    s_custom = std::move(p);
    s_hasCustom = true;
    s_saved.reset();
    if (s_mode == Mode::Custom) MarkDirty();
}

bool LightingManager::SaveCustom(std::string& err)
{
    if (!s_hasCustom) { err = "no custom profile"; return false; }
    if (!SaveProfile(Root(), s_custom, err)) return false;
    s_saved = s_custom;
    g_cfg.lightingProfile = s_custom.name;
    ConfigSave();
    return true;
}

void LightingManager::RevertCustom()
{
    if (s_saved) { s_custom = *s_saved; if (s_mode == Mode::Custom) MarkDirty(); }
    else DropCustom();
}

void LightingManager::DropCustom()
{
    s_hasCustom = false;
    s_saved.reset();
    s_custom = Profile();
    g_cfg.lightingProfile.clear();
    ConfigSave();
    if (s_mode == Mode::Custom) RebuildNow();
}

bool LightingManager::CustomModified() const { return s_hasCustom && (!s_saved || !(*s_saved == s_custom)); }

void LightingManager::MarkDirty() { s_pending = true; s_dirtyAt = GetTickCount(); }
void LightingManager::RebuildNow() { s_pending = true; s_dirtyAt = GetTickCount() - kDebounceMs; }

/** @brief Per-frame: schedules a rebuild when new shaders appeared and runs it once the debounce has elapsed. */
void LightingManager::Tick()
{
    if (!s_ready) return;
    uint32_t named = ShaderRegistry::Get().GetStats().named;
    if (named != s_builtForNamed) { s_builtForNamed = named; MarkDirty(); }   // game still creating shaders
    if (!s_pending || GetTickCount() - s_dirtyAt < kDebounceMs) return;
    s_pending = false;
    Rebuild();
}

/** @brief Compiles or transforms every planned shader and installs the replacements that built. */
void LightingManager::Rebuild()
{
    ShaderRegistry& reg = ShaderRegistry::Get();
    ShaderCompiler& comp = ShaderCompiler::Get();
    s_states.clear();
    s_missing.clear();
    if (s_mode == Mode::Pc) {
        reg.ClearReplacements();
        Log("lighting: PC mode, the game's shaders are used unchanged");
        return;
    }
    const Profile& prof = Active();
    Plan plan = PlanBuilds(prof, reg.Names());
    s_missing = plan.missing;
    std::vector<GameShaderRef> keep;
    int ok = 0;
    for (const BuildItem& it : plan.items) {
        ShaderState st{ it.shader, it.stage, it.fromSource, false, false, "" };
        std::vector<DWORD> code;
        if (it.fromSource) {
            CompileResult r = it.hlsl ? comp.Compile(it.text, it.entry.c_str(), it.profile.c_str(), it.macros)
                                      : comp.Assemble(it.text, it.macros);
            st.log = r.log;
            if (r.ok) code = std::move(r.bytecode);
        } else if (const GameShader* g = reg.Find(it.stage, it.shader)) {
            code = g->bytecode;
            const Transform* t = FindTransform(it.transform);
            if (!t || !t->apply(code, st.log)) code.clear();
        }
        if (!code.empty()) {
            IUnknown* obj = nullptr;
            HRESULT hr = reg.CreateOwn(it.stage, code.data(), &obj);
            if (SUCCEEDED(hr) && obj) { reg.SetReplacement(it.stage, it.shader, obj); obj->Release(); st.ok = true; }
            else {
                char b[80];
                snprintf(b, sizeof b, "\nCreate%sShader failed 0x%08lX", it.stage == Stage::Pixel ? "Pixel" : "Vertex", (unsigned long)hr);
                st.log += b;
            }
        }
        st.active = reg.HasReplacement(it.stage, it.shader);   // a failed build keeps the previous one
        if (st.active) keep.push_back({ it.stage, it.shader });
        if (st.ok) ok++;
        else Log("lighting: %s %s not rebuilt: %s", StageName(it.stage), it.shader.c_str(), FirstLine(st.log).c_str());
        s_states.push_back(std::move(st));
    }
    reg.RetainOnly(keep);
    for (auto& n : s_missing) Log("lighting: profile %s replaces %s, which this game does not have", prof.name.c_str(), n.c_str());
    Log("lighting: %s (%s): %d of %u shaders built, %u replacements active", ModeName(s_mode), prof.name.c_str(), ok,
        (unsigned)plan.items.size(), (unsigned)reg.ReplacementCount());
}

std::vector<ShaderState> LightingManager::States() const { return s_states; }
std::vector<std::string> LightingManager::Missing() const { return s_missing; }
int LightingManager::ErrorCount() const { int n = 0; for (auto& s : s_states) n += !s.ok; return n; }
bool LightingManager::CompilerAvailable() const { return ShaderCompiler::Get().Available(); }

void LightingManager::LogState() const
{
    Log("lighting: mode %s, active profile %s%s", ModeName(s_mode), Active().name.c_str(), CustomModified() ? " (modified)" : "");
    for (auto& s : s_states)
        Log("lighting:   %s %-36s %s %s%s", StageName(s.stage), s.shader.c_str(), s.fromSource ? "source   " : "transform",
            s.ok ? "ok" : (s.active ? "FAILED (last good build active)" : "FAILED (game shader used)"),
            s.ok ? "" : (" - " + FirstLine(s.log)).c_str());
    ShaderRegistry::Get().LogNames();
}

}  // namespace lighting
