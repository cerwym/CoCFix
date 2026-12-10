/**
 * @file brightness.cpp
 * @brief Brightness curve selection, Custom curve profiles (`Engine\cocfix_brightness\<name>.ini`)
 *        and the Brightness window.
 */
#include "platform/common.h"
#include "features/graphics/brightness.h"
#include "features/lighting/lighting_profile.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {
BrightnessCurve s_custom = BrightnessXbox();   ///< the Custom curve; starts as the Xbox one
BrightnessCurve s_last;                        ///< curve returned by the previous Brightness_Serial()
LONG  s_serial = 0;                            ///< see Brightness_Serial()
bool  s_loaded = false;                        ///< the configured profile has been loaded
bool  s_visible = false;                       ///< window shown
bool  s_listDirty = true;                      ///< profile list needs a rescan
int   s_gameNotch = -1;                        ///< notch detected in the game's ramp, -1 = none
int   s_preview = 5;                           ///< notch to preview when none is detected
std::string s_name, s_msg;                     ///< profile name field and status message
std::vector<std::string> s_files;              ///< profile names found on disk

/** @brief Widens an ASCII profile name. */
std::wstring W(const std::string& s) { return std::wstring(s.begin(), s.end()); }
/** @brief Profile directory. */
std::wstring Dir() { return g_dir + L"cocfix_brightness\\"; }

/** @brief Selected curve: 0 = PC, 1 = Xbox, 2 = Custom. */
int Mode()
{
    if (!_stricmp(g_cfg.brightnessCurve.c_str(), "xbox")) return 1;
    if (!_stricmp(g_cfg.brightnessCurve.c_str(), "custom")) return 2;
    return 0;
}

/** @brief Loads a Custom curve profile; false if the name is invalid or the file is missing. */
bool LoadFile(const std::string& name, BrightnessCurve& out)
{
    if (!lighting::ValidProfileName(name)) return false;
    const std::wstring path = Dir() + W(name) + L".ini";
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    auto get = [&](const wchar_t* key, double def) {
        wchar_t buf[64];
        GetPrivateProfileStringW(L"curve", key, L"", buf, 64, path.c_str());
        return buf[0] ? wcstod(buf, nullptr) : def;
    };
    BrightnessCurve c;
    c.base = get(L"Base", c.base); c.step = get(L"Step", c.step);
    c.offset = get(L"Offset", c.offset); c.scale = get(L"Scale", c.scale);
    out = c;
    return true;
}

/** @brief Writes a Custom curve profile. */
bool SaveFile(const std::string& name, const BrightnessCurve& c)
{
    if (!lighting::ValidProfileName(name)) return false;
    CreateDirectoryW(Dir().c_str(), nullptr);
    const std::wstring path = Dir() + W(name) + L".ini";
    auto put = [&](const wchar_t* key, double v) {
        wchar_t buf[64]; swprintf(buf, 64, L"%.6g", v);
        return WritePrivateProfileStringW(L"curve", key, buf, path.c_str()) != 0;
    };
    return put(L"Base", c.base) && put(L"Step", c.step) && put(L"Offset", c.offset) && put(L"Scale", c.scale);
}

/** @brief Rebuilds the list of profile files. */
void Scan()
{
    s_files.clear();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((Dir() + L"*.ini").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring n = fd.cFileName;
            n.resize(n.size() - 4);
            std::string a(n.begin(), n.end());
            if (lighting::ValidProfileName(a)) s_files.push_back(a);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(s_files.begin(), s_files.end());
    s_listDirty = false;
}

/** @brief Loads the configured Custom profile on first use. */
void EnsureLoaded()
{
    if (s_loaded) return;
    s_loaded = true;
    if (!g_cfg.brightnessProfile.empty()) {
        BrightnessCurve c;
        if (LoadFile(g_cfg.brightnessProfile, c)) { s_custom = c; s_name = g_cfg.brightnessProfile; }
        else Log("brightness: custom curve '%s' not loaded", g_cfg.brightnessProfile.c_str());
    }
}

/** @brief Plots a curve at notch `n` into the square at `o` with side `S`. */
void DrawCurve(ImDrawList* dl, ImVec2 o, float S, const BrightnessCurve& c, int n, ImU32 col, float th)
{
    uint16_t r[256];
    BuildBrightnessRamp(c, n, r);
    ImVec2 pts[256];
    for (int i = 0; i < 256; ++i) pts[i] = ImVec2(o.x + S * i / 255.0f, o.y + S - S * (r[i] >> 8) / 255.0f);
    dl->AddPolyline(pts, 256, col, th);
}
}

/** @brief See brightness.h. */
const BrightnessCurve& Brightness_Active()
{
    EnsureLoaded();
    static BrightnessCurve pc = BrightnessPc(), xb = BrightnessXbox();
    return Mode() == 1 ? xb : Mode() == 2 ? s_custom : pc;
}

/** @brief See brightness.h. */
LONG Brightness_Serial()
{
    const BrightnessCurve& c = Brightness_Active();
    if (!(c == s_last)) { s_last = c; InterlockedIncrement(&s_serial); }
    return s_serial;
}

bool Brightness_Visible() { return s_visible; }
void Brightness_SetVisible(bool v) { s_visible = v; if (v) s_listDirty = true; }
void Brightness_NoteGameNotch(int n) { s_gameNotch = n; }

/** @brief Draws the Brightness window. */
void Brightness_Draw()
{
    const float em = ImGui::GetFontSize();
    if (!s_visible) return;
    EnsureLoaded();
    if (s_listDirty) Scan();
    ImGui::SetNextWindowSize(ImVec2(em * 40, em * 46), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Brightness curves", &s_visible)) { ImGui::End(); return; }

    int mode = Mode();
    static const char* kNames[] = { "PC", "Xbox", "Custom" };
    if (ImGui::Combo("Curve", &mode, kNames, 3)) g_cfg.brightnessCurve = kNames[mode];
    ImGui::TextDisabled("The game's Brightness slider picks the notch. The curve sets how bright each notch looks.");

    const bool edit = mode == 2;
    BrightnessCurve shown = Brightness_Active();
    if (!edit) ImGui::BeginDisabled();
    float base = (float)shown.base, step = (float)shown.step, off = (float)shown.offset, scl = (float)shown.scale;
    bool ch = false;
    ch |= ImGui::SliderFloat("Base", &base, 0.1f, 1.5f, "%.3f");
    ch |= ImGui::SliderFloat("Step per notch", &step, 0.0f, 0.3f, "%.3f");
    ch |= ImGui::SliderFloat("Black level", &off, 0.5f, 1.5f, "%.3f");
    ch |= ImGui::SliderFloat("Contrast", &scl, 0.5f, 1.5f, "%.3f");
    if (!edit) ImGui::EndDisabled();
    if (ch && edit) { s_custom = { base, step, off, scl }; }
    if (!edit) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy to Custom")) { s_custom = shown; g_cfg.brightnessCurve = "Custom"; }
    }

    ImGui::Separator();
    if (s_gameNotch >= 0) ImGui::Text("Game slider: notch %d", s_gameNotch);
    else ImGui::TextDisabled("Game slider: not detected yet");
    ImGui::SliderInt("Preview notch", &s_preview, 0, 10);
    const int n = s_gameNotch >= 0 ? s_gameNotch : s_preview;

    const float S = std::min(ImGui::GetContentRegionAvail().x, em * 21);
    ImVec2 o = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(S, S));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(o, ImVec2(o.x + S, o.y + S), IM_COL32(20, 20, 20, 255));
    for (int g = 1; g < 4; ++g) {
        dl->AddLine(ImVec2(o.x + S * g / 4, o.y), ImVec2(o.x + S * g / 4, o.y + S), IM_COL32(60, 60, 60, 255));
        dl->AddLine(ImVec2(o.x, o.y + S * g / 4), ImVec2(o.x + S, o.y + S * g / 4), IM_COL32(60, 60, 60, 255));
    }
    dl->AddLine(ImVec2(o.x, o.y + S), ImVec2(o.x + S, o.y), IM_COL32(110, 110, 110, 255));
    DrawCurve(dl, o, S, BrightnessPc(), n, IM_COL32(90, 150, 255, 255), 1.5f);
    DrawCurve(dl, o, S, BrightnessXbox(), n, IM_COL32(255, 160, 60, 255), 1.5f);
    DrawCurve(dl, o, S, shown, n, IM_COL32(255, 255, 255, 255), 2.5f);
    dl->AddRect(o, ImVec2(o.x + S, o.y + S), IM_COL32(150, 150, 150, 255));
    ImGui::TextColored(ImVec4(0.35f, 0.6f, 1, 1), "PC"); ImGui::SameLine();
    ImGui::TextColored(ImVec4(1, 0.63f, 0.24f, 1), "Xbox"); ImGui::SameLine();
    ImGui::Text("White: in use, notch %d", n);

    if (ImGui::CollapsingHeader("All notches")) {
        if (ImGui::BeginTable("notches", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupColumn("Notch"); ImGui::TableSetupColumn("PC");
            ImGui::TableSetupColumn("Xbox"); ImGui::TableSetupColumn("In use");
            ImGui::TableHeadersRow();
            for (int k = 0; k <= 10; ++k) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::Text("%d%s", k, k == n ? " <" : "");
                ImGui::TableNextColumn(); ImGui::Text("%.3f", BrightnessPc().P0(k));
                ImGui::TableNextColumn(); ImGui::Text("%.3f", BrightnessXbox().P0(k));
                ImGui::TableNextColumn(); ImGui::Text("%.3f", shown.P0(k));
            }
            ImGui::EndTable();
        }
    }

    ImGui::Separator();
    ImGui::TextUnformatted("Saved curves");
    ImGui::SetNextItemWidth(em * 14);
    ImGui::InputText("Name", &s_name);
    ImGui::SameLine();
    if (ImGui::Button("Save")) {
        if (!lighting::ValidProfileName(s_name)) s_msg = "Name: 1-32 letters, digits, space, _ or -; not PC or Xbox.";
        else if (SaveFile(s_name, s_custom)) { g_cfg.brightnessProfile = s_name; s_msg = "Saved " + s_name; s_listDirty = true; }
        else s_msg = "Could not write the file.";
    }
    for (auto& f : s_files) {
        if (ImGui::SmallButton(("Load##" + f).c_str())) {
            BrightnessCurve c;
            if (LoadFile(f, c)) { s_custom = c; s_name = f; g_cfg.brightnessProfile = f; g_cfg.brightnessCurve = "Custom"; s_msg = "Loaded " + f; }
            else s_msg = "Could not read " + f;
        }
        ImGui::SameLine(); ImGui::TextUnformatted(f.c_str());
    }
    if (!s_msg.empty()) ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "%s", s_msg.c_str());
    ImGui::End();
}
