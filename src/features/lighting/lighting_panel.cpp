/**
 * @file lighting_panel.cpp
 * @brief The Lighting ImGui window: mode, profiles, parameters, per-shader sources.
 */
#include "platform/common.h"
#include "features/lighting/lighting_panel.h"
#include "features/lighting/lighting_manager.h"
#include "features/lighting/lighting_menu.h"
#include "features/lighting/shader_registry.h"
#include "features/lighting/shader_compiler.h"
#include "features/lighting/bytecode_transforms.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace lighting {
namespace {
bool s_visible = false;
std::vector<std::string> s_profiles;     ///< user profile names on disk
bool s_profilesDirty = true;             ///< s_profiles needs re-listing
std::string s_newName;                   ///< name typed for Create or Rename
std::string s_switchTo;                  ///< profile pending a switch (may await confirmation)
int s_createFrom = 1;                    ///< 0 PC, 1 Xbox, 2 the active profile
std::string s_msg;                       ///< last status or error message
std::string s_sel;                       ///< selected shader name
Stage s_selStage = Stage::Pixel;
std::map<std::string, std::string> s_disasm;   ///< "PS name" to the original's disassembly
std::string s_upName;                    ///< new user parameter: name
float s_upVal[3] = { 0.5f, 0.0f, 1.0f };
const ImVec4 kRed(1, 0.4f, 0.35f, 1), kGreen(0.4f, 0.9f, 0.4f, 1), kAmber(1, 0.8f, 0.3f, 1);

/** @brief True if a user profile of that name exists (case-insensitive). */
bool ProfileExists(const std::string& n)
{
    for (auto& p : s_profiles) if (!_stricmp(p.c_str(), n.c_str())) return true;
    return false;
}

/** @brief Build state for a shader, or null. */
const ShaderState* StateOf(const std::vector<ShaderState>& st, Stage s, const std::string& n)
{
    for (auto& x : st) if (x.stage == s && x.shader == n) return &x;
    return nullptr;
}

/** @brief The profile's source for a shader of this stage, or null. */
ShaderSource* SourceFor(Profile& e, Stage s, const std::string& n)
{
    ShaderSource* src = e.FindSource(n);
    return src && SourceStage(*src) == s ? src : nullptr;
}

/** @brief PC / Xbox / Custom radio buttons. */
void DrawMode(LightingManager& m)
{
    int mode = (int)m.GetMode();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Lighting");
    ImGui::SameLine();
    bool ch = ImGui::RadioButton("PC", &mode, 0);
    ImGui::SameLine();
    ch |= ImGui::RadioButton("Xbox", &mode, 1);
    ImGui::SameLine();
    ch |= ImGui::RadioButton("Custom", &mode, 2);
    if (ch) m.SetMode((Mode)mode);
}

/** @brief Custom profile selector and the save, revert, delete, create and rename controls. */
void DrawProfiles(LightingManager& m)
{
    const float em = ImGui::GetFontSize();
    if (s_profilesDirty) { s_profiles = ListUserProfiles(m.Root()); s_profilesDirty = false; }
    std::string err;
    ImGui::SetNextItemWidth(em * 16);
    if (ImGui::BeginCombo("Custom profile", m.HasCustom() ? m.CustomName().c_str() : "(none)")) {
        for (const auto& name : s_profiles) {
            const bool selected = m.HasCustom() && name == m.CustomName();
            if (ImGui::Selectable(name.c_str(), selected) && !selected) s_switchTo = name;
        }
        ImGui::EndCombo();
    }
    if (!s_switchTo.empty()) {
        if (m.CustomModified()) ImGui::OpenPopup("Discard profile edits?");
        else {
            if (m.SelectCustom(s_switchTo, err)) { m.SetMode(Mode::Custom); s_msg.clear(); }
            else s_msg = err;
            s_switchTo.clear();
        }
    }
    if (ImGui::BeginPopupModal("Discard profile edits?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Discard unsaved edits to '%s' and open '%s'?", m.CustomName().c_str(), s_switchTo.c_str());
        if (ImGui::Button("Discard and open")) {
            if (m.SelectCustom(s_switchTo, err)) { m.SetMode(Mode::Custom); s_msg.clear(); }
            else s_msg = err;
            s_switchTo.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) { s_switchTo.clear(); ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    if (m.CustomModified()) { ImGui::SameLine(); ImGui::TextColored(kAmber, "modified"); }

    ImGui::BeginDisabled(!m.HasCustom());
    if (ImGui::Button("Save")) {
        s_msg = m.SaveCustom(err) ? "saved " + m.CustomName() : err;
        s_profilesDirty = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Revert")) m.RevertCustom();
    ImGui::SameLine();
    if (ImGui::Button("Delete...")) ImGui::OpenPopup("Delete profile");
    ImGui::EndDisabled();
    if (ImGui::BeginPopupModal("Delete profile", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Move profile '%s' to the Recycle Bin?", m.CustomName().c_str());
        if (ImGui::Button("Delete")) {
            std::string n = m.CustomName();
            if (DeleteProfile(m.Root(), n, err)) { m.DropCustom(); s_msg = "deleted " + n; }
            else s_msg = err;
            s_profilesDirty = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::SetNextItemWidth(em * 13);
    ImGui::InputTextWithHint("##newname", "new profile name", &s_newName);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 9);
    const char* from[] = { "from PC", "from Xbox", "from current" };
    ImGui::Combo("##from", &s_createFrom, from, 3);
    ImGui::SameLine();
    if (ImGui::Button("Create")) {
        if (!ValidProfileName(s_newName)) s_msg = "Names: 1-32 letters, digits, space, _ or -; not PC or Xbox.";
        else if (ProfileExists(s_newName)) s_msg = "A profile named " + s_newName + " already exists.";
        else {
            const Profile base = s_createFrom == 0 ? BuiltInPc() : s_createFrom == 1 ? BuiltInXbox() : m.Active();
            if (SaveProfile(m.Root(), CloneProfile(base, s_newName), err)) {
                s_switchTo = s_newName;
                if (!m.CustomModified() && m.SelectCustom(s_newName, err)) {
                    m.SetMode(Mode::Custom);
                    s_switchTo.clear();
                }
                s_msg = err.empty() ? "Created " + s_newName : err;
            } else s_msg = err;
            s_profilesDirty = true;
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!m.HasCustom());
    if (ImGui::Button("Rename")) {
        if (!ValidProfileName(s_newName) || ProfileExists(s_newName)) s_msg = "Type a new, valid name first.";
        else if (m.CustomModified() && !m.SaveCustom(err)) s_msg = err;
        else if (!RenameProfile(m.Root(), m.CustomName(), s_newName, err) || !m.SelectCustom(s_newName, err)) s_msg = err;
        else s_msg = "renamed to " + s_newName;
        s_profilesDirty = true;
    }
    ImGui::EndDisabled();
}

/** @brief Parameters tab: sliders, user parameters and transforms. @p ro disables editing. */
void DrawParams(LightingManager& m, Profile& e, bool ro)
{
    const float em = ImGui::GetFontSize();
    bool dirty = false;
    ImGui::BeginDisabled(ro);
    for (size_t i = 0; i < e.params.size(); i++) {
        Param& q = e.params[i];
        ImGui::PushID((int)i);
        if (q.isBool) {
            bool b = q.value != 0;
            if (ImGui::Checkbox(q.label.c_str(), &b)) { q.value = b ? 1.0f : 0.0f; dirty = true; }
        } else {
            ImGui::SetNextItemWidth(em * 18);
            if (ImGui::SliderFloat(q.label.c_str(), &q.value, q.min, q.max, "%.3f")) dirty = true;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", q.name.c_str());
        bool erase = false;
        if (q.user) { ImGui::SameLine(); erase = ImGui::SmallButton("remove"); }
        ImGui::PopID();
        if (erase) { e.params.erase(e.params.begin() + i); dirty = true; break; }
    }
    ImGui::SeparatorText("Add a parameter");
    ImGui::SetNextItemWidth(em * 11);
    ImGui::InputText("Name##up", &s_upName);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 17);
    ImGui::InputFloat3("value, min, max", s_upVal, "%.3f");
    ImGui::SameLine();
    if (ImGui::Button("Add")) {
        if (!ValidMacroName(s_upName) || e.FindParam(s_upName) || !std::isfinite(s_upVal[0]) ||
            !std::isfinite(s_upVal[1]) || !std::isfinite(s_upVal[2]) || s_upVal[1] > s_upVal[2])
            s_msg = "Need a new identifier (letters, digits, _) and min <= max.";
        else {
            e.params.push_back({ s_upName, std::clamp(s_upVal[0], s_upVal[1], s_upVal[2]), s_upVal[1], s_upVal[2], false, s_upName, true });
            s_upName.clear();
            dirty = true;
        }
    }
    ImGui::SeparatorText("Transforms");
    for (auto& t : AllTransforms()) {
        bool on = e.HasTransform(t.id);
        if (ImGui::Checkbox(t.id, &on)) { e.SetTransform(t.id, on); dirty = true; }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", t.description);
    }
    ImGui::EndDisabled();
    if (dirty && !ro) m.MarkDirty();
}

/** @brief Shaders tab: shader list, source editor, compiler output and original disassembly. */
void DrawShaders(LightingManager& m, Profile& e, bool ro)
{
    const float em = ImGui::GetFontSize();
    ShaderRegistry& reg = ShaderRegistry::Get();
    std::vector<ShaderState> states = m.States();
    std::vector<GameShaderRef> names = reg.Names();
    bool dirty = false;

    ImGui::BeginChild("list", ImVec2(em * 21, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX);
    for (auto& g : names) {
        const ShaderState* st = StateOf(states, g.stage, g.name);
        bool src = SourceFor(e, g.stage, g.name) != nullptr;
        ImVec4 col = st ? (st->ok ? kGreen : kRed) : src ? ImGui::GetStyleColorVec4(ImGuiCol_Text)
                                                         : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
        std::string label = std::string(StageName(g.stage)) + " " + g.name + (src ? "  [source]" : st ? "  [transform]" : "");
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        if (ImGui::Selectable(label.c_str(), s_sel == g.name && s_selStage == g.stage)) { s_sel = g.name; s_selStage = g.stage; }
        ImGui::PopStyleColor();
    }
    for (auto& n : m.Missing()) ImGui::TextColored(kRed, "%s (no such game shader)", n.c_str());
    ImGui::EndChild();
    ImGui::SameLine();

    ImGui::BeginChild("detail", ImVec2(0, 0));
    if (s_sel.empty()) { ImGui::TextDisabled("Pick a shader on the left."); ImGui::EndChild(); return; }
    const ShaderState* st = StateOf(states, s_selStage, s_sel);
    ImGui::Text("%s %s", StageName(s_selStage), s_sel.c_str());
    ImGui::SameLine();
    if (!st) ImGui::TextDisabled("original game shader");
    else if (st->ok) ImGui::TextColored(kGreen, "replaced");
    else ImGui::TextColored(kRed, st->active ? "error: the previous build is still in use" : "error: the original is in use");

    if (ShaderSource* s = SourceFor(e, s_selStage, s_sel)) {
        ImGui::TextDisabled("%s   Assembly (.psh, .vsh) or HLSL (.hlsl, first line '// entry: main  profile: ps_2_0')", s->file.c_str());
        ImGuiInputTextFlags fl = ImGuiInputTextFlags_AllowTabInput | (ro ? ImGuiInputTextFlags_ReadOnly : 0);
        if (ImGui::InputTextMultiline("##src", &s->text, ImVec2(-1, em * 23), fl)) dirty = true;
        ImGui::BeginDisabled(ro);
        if (ImGui::Button("Compile now")) m.RebuildNow();
        ImGui::SameLine();
        if (ImGui::Button("Revert to built-in")) {
            Profile base = e.basedOn == "PC" ? BuiltInPc() : BuiltInXbox();
            if (const ShaderSource* b = base.FindSource(s_sel)) { s->file = b->file; s->text = b->text; }
            else {
                for (size_t i = 0; i < e.sources.size(); i++)
                    if (&e.sources[i] == s) { e.sources.erase(e.sources.begin() + i); break; }
            }
            dirty = true;
        }
        ImGui::EndDisabled();
    } else if (!ro) {
        if (ImGui::Button("Add a replacement")) {
            const GameShader* g = reg.Find(s_selStage, s_sel);
            std::string text = g ? ShaderCompiler::Get().Disassemble(g->bytecode) : "";
            if (text.empty()) s_msg = "Could not disassemble the original shader.";
            else if (e.FindSource(s_sel)) s_msg = "This profile already replaces the other shader stage with this name.";
            else {
                e.sources.push_back({ s_sel, s_sel + (s_selStage == Stage::Pixel ? ".psh" : ".vsh"), text });
                dirty = true;
            }
        }
    } else {
        ImGui::TextDisabled("Built-in profile: create a custom profile to edit.");
    }

    if (st && !st->log.empty()) {
        ImGui::SeparatorText("Compiler output");
        ImGui::BeginChild("log", ImVec2(0, em * 8), ImGuiChildFlags_Borders);
        ImGui::TextUnformatted(st->log.c_str());
        ImGui::EndChild();
    }
    if (ImGui::CollapsingHeader("Original shader")) {
        std::string key = std::string(StageName(s_selStage)) + " " + s_sel;
        auto it = s_disasm.find(key);
        if (it == s_disasm.end()) {
            const GameShader* g = reg.Find(s_selStage, s_sel);
            it = s_disasm.emplace(key, g ? ShaderCompiler::Get().Disassemble(g->bytecode) : "").first;
        }
        if (it->second.empty()) ImGui::TextDisabled("Shader compiler unavailable.");
        else ImGui::InputTextMultiline("##orig", &it->second, ImVec2(-1, em * 18), ImGuiInputTextFlags_ReadOnly);
    }
    ImGui::EndChild();
    if (dirty && !ro) m.MarkDirty();
}
}  // namespace

/** @brief True when the window is open. */
bool LightingPanel::Visible() { return s_visible; }
void LightingPanel::SetVisible(bool v) { s_visible = v; if (v) s_profilesDirty = true; }

/** @brief Draws the window. */
void LightingPanel::Draw()
{
    if (!s_visible) return;
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(ImGui::GetFontSize() * 60, viewport->WorkSize.x),
                                    std::min(ImGui::GetFontSize() * 50, viewport->WorkSize.y)), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Lighting editor", &s_visible)) { ImGui::End(); return; }
    LightingManager& m = LightingManager::Get();
    if (!m.CompilerAvailable())
        ImGui::TextColored(kRed, "Shader compiler unavailable: only transforms apply.");
    DrawMode(m);
    DrawProfiles(m);
    if (!s_msg.empty()) ImGui::TextColored(kAmber, "%s", s_msg.c_str());
    ImGui::Separator();
    bool ro = m.GetMode() != Mode::Custom || !m.HasCustom();
    static Profile pcView = BuiltInPc();
    static Profile xboxView = BuiltInXbox();
    Profile& e = ro ? (m.GetMode() == Mode::Pc ? pcView : xboxView) : m.EditCustom();
    if (ro) ImGui::TextDisabled("Create a custom profile to edit the %s lighting.", e.name.c_str());
    if (ImGui::BeginTabBar("lighting")) {
        if (ImGui::BeginTabItem("Parameters")) { DrawParams(m, e, ro); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Shaders")) { DrawShaders(m, e, ro); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

/** @brief Mode summary and the button that opens the editor. */
void LightingPanel::DrawSummary()
{
    LightingManager& m = LightingManager::Get();
    const bool custom = m.GetMode() == Mode::Custom;
    ImGui::Text("Lighting: %s%s%s, %u shaders replaced", ModeName(m.GetMode()), custom ? " / " : "",
                custom ? m.Active().name.c_str() : "", (unsigned)ShaderRegistry::Get().ReplacementCount());
    if (int n = m.ErrorCount()) { ImGui::SameLine(); ImGui::TextColored(kRed, "%d failed", n); }
    if (!m.CompilerAvailable()) ImGui::TextColored(kRed, "Shader compiler unavailable: only transforms apply.");
    if (!LightingMenu::Linked()) ImGui::TextDisabled("The Video Options item is not available on this game build.");
    if (ImGui::Button("Lighting editor...")) SetVisible(true);
    ImGui::SameLine();
    ImGui::TextDisabled("The mode is also set in Options > Video.");
}

}  // namespace lighting
