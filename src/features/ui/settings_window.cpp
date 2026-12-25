#include "platform/common.h"
#include "features/ui/widgets.h"
#include "features/graphics/brightness.h"
#include <shellapi.h>
#include <cstdio>
#include <cstring>

namespace ui {
namespace {

void Display()
{
    const float em = ImGui::GetFontSize();

    Heading("Frame rate");
    ImGui::Checkbox("Limit the frame rate", &g_cfg.limiterOn);
    ImGui::SameLine();
    if (ImGui::SmallButton("30")) g_cfg.targetFps = 30;
    ImGui::SameLine();
    if (ImGui::SmallButton("60")) g_cfg.targetFps = 60;
    ImGui::SetNextItemWidth(em * 14);
    ImGui::SliderFloat("Target", &g_cfg.targetFps, 20.0f, 240.0f, "%.0f fps");
    if (g_cfg.limiterOn && g_cfg.targetFps > 60.5f)
        Note("Above 60 fps the game's scripts and physics misbehave.");
    DrawFrameStats(ImVec2(-1, em * 4));

    Heading("Widescreen");
    ImGui::Checkbox("Match the screen's aspect ratio", &g_cfg.aspectFix);
    ImGui::SetNextItemWidth(em * 14);
    ImGui::SliderFloat("Field of view", &g_cfg.fovScale, 0.75f, 1.5f, "x %.2f");
    ImGui::SameLine();
    if (ImGui::SmallButton("Reset")) g_cfg.fovScale = 1.0f;
    ImGui::Checkbox("Keep menus, HUD and text in 4:3", &g_cfg.uiPillarbox);
    ImGui::Checkbox("Keep videos in 4:3", &g_cfg.pillarboxVideos);

    Heading("On screen");
    ImGui::Checkbox("Frame rate", &g_cfg.fpsOverlay);
    ImGui::SameLine();
    ImGui::Checkbox("Frame pacing graph", &g_cfg.showPacing);
    ImGui::SameLine();
    ImGui::Checkbox("Log", &g_cfg.showLog);

    Heading("Compatibility");
    if (ImGui::Checkbox("Run on one CPU core", &g_cfg.singleCore)) Stability_ApplyAffinity();
    Note("Only if the game keeps crashing with the frame limiter on.");
}

void Graphics()
{
    const float em = ImGui::GetFontSize();

    Heading("Quality");
    static const int kLevels[] = { 0, 2, 4, 8, 16 };
    static const char* const kLevelNames[] = { "Game default", "2x", "4x", "8x", "16x" };
    int level = 0;
    for (int i = 0; i < 5; i++) if (g_cfg.anisotropy >= kLevels[i]) level = i;
    ImGui::SetNextItemWidth(em * 12);
    if (ImGui::Combo("Anisotropic filtering", &level, kLevelNames, 5)) g_cfg.anisotropy = kLevels[level];
    char aa[96];
    std::snprintf(aa, sizeof aa, "Antialiasing is %dx. Change it with Msaa in cocfix.ini; it applies at start.", g_gfx.msaa);
    Note(aa);

    Heading("Look");
    int curve = !_stricmp(g_cfg.brightnessCurve.c_str(), "xbox") ? 1 : !_stricmp(g_cfg.brightnessCurve.c_str(), "custom") ? 2 : 0;
    static const char* const kCurves[] = { "PC", "Xbox", "Custom" };
    ImGui::SetNextItemWidth(em * 12);
    if (ImGui::Combo("Brightness curve", &curve, kCurves, 3)) g_cfg.brightnessCurve = kCurves[curve];
    ImGui::Checkbox("Xbox menu background", &g_cfg.menuBackground);
    Note("Lighting (PC, Xbox or Custom) is under Options > Video in the game.");
}

void ButtonMapping()
{
    const float em = ImGui::GetFontSize();
    for (int i = 0; i < Config::kPadSlots; i++) {
        char text[48];
        std::snprintf(text, sizeof text, "%s", g_cfg.padMap[i].c_str());
        char id[64];
        std::snprintf(id, sizeof id, "%s##map%d", kPadSlotNames[i], i);
        ImGui::SetNextItemWidth(em * 14);
        if (ImGui::InputText(id, text, sizeof text, ImGuiInputTextFlags_CharsUppercase)) g_cfg.padMap[i] = text;

        const std::string& map = g_cfg.padMap[i];
        if (!map.empty() && !KeyComboValid(map.c_str())) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1, 0.4f, 0.35f, 1), "unknown name");
        }
    }
    Note("A key name, or @ACTION to follow the key set in Options > Controls (for example @USE, @JUMP, @RELOAD). "
         "Join with +. A leading ~ makes it a toggle.");
}

void Controller()
{
    const float em = ImGui::GetFontSize();
    PadInfo pad = Pad_GetInfo();

    ImGui::Checkbox("Use a controller", &g_cfg.padEnabled);
    ImGui::SameLine();
    if (pad.connected) ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.4f, 1), "connected: %s", pad.api);
    else ImGui::TextDisabled("not found");

    Heading("Movement and aiming");
    ImGui::SetNextItemWidth(em * 14);
    ImGui::SliderFloat("Dead zone", &g_cfg.padDeadzone, 0.0f, 0.6f, "%.2f");
    ImGui::SetNextItemWidth(em * 14);
    ImGui::SliderFloat("Look speed", &g_cfg.lookSpeed, 0.2f, 4.0f, "%.2f");
    ImGui::SetNextItemWidth(em * 14);
    ImGui::SliderFloat("Look curve", &g_cfg.lookCurve, 1.0f, 3.0f, "%.2f");
    ImGui::SetNextItemWidth(em * 14);
    ImGui::SliderFloat("Trigger point", &g_cfg.triggerPoint, 0.05f, 0.95f, "%.2f");
    ImGui::Checkbox("Invert look", &g_cfg.invertY);
    ImGui::Checkbox("Walking speed follows the stick", &g_cfg.analogMove);

    Heading("Rumble");
    ImGui::Checkbox("Rumble", &g_cfg.rumble);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 10);
    ImGui::SliderFloat("Strength", &g_cfg.rumbleStrength, 0.0f, 2.0f, "%.2f");

    Heading("Layout and prompts");
    int layout = g_cfg.padLayout;
    const char* layouts[] = { PadLayout_Name(0), PadLayout_Name(1), PadLayout_Name(2), PadLayout_Name(3) };
    ImGui::SetNextItemWidth(em * 14);
    if (ImGui::Combo("Layout", &layout, layouts, 4)) PadLayout_Set(layout);
    static const char* const kPrompts[] = { "Follow the last device used", "Keyboard", "Controller" };
    ImGui::SetNextItemWidth(em * 14);
    ImGui::Combo("Button prompts", &g_cfg.glyphMode, kPrompts, 3);
    ImGui::Checkbox("Prompts on menus", &g_cfg.menuPrompts);

    Heading("Buttons");
    if (ImGui::TreeNode("Button mapping")) {
        ButtonMapping();
        ImGui::TreePop();
    }
}

void ReportBug()
{
    char url[256];
    std::snprintf(url, sizeof url, "https://github.com/cerwym/CoCFix/issues/new?template=bug_report.yml&version=%s&build=%s",
                  COCFIX_BUILD_VERSION, Game_BuildName());
    ShellExecuteA(nullptr, "open", url, nullptr, nullptr, SW_SHOWNORMAL);
}

void OpenLogFolder()
{
    ShellExecuteW(nullptr, L"open", g_dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

}  // namespace

void DrawSettings(bool& open, bool& developer)
{
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + em * 2, vp->WorkPos.y + em * 2), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(em * 34, em * 42), ImGuiCond_FirstUseEver);

    char title[96];
    std::snprintf(title, sizeof title, "CoCFix %s - %s build###settings", COCFIX_BUILD_VERSION, Game_BuildName());
    if (ImGui::Begin(title, &open, ImGuiWindowFlags_NoCollapse)) {
        if (ImGui::BeginTabBar("tabs")) {
            if (ImGui::BeginTabItem("Display")) { Display(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Graphics")) { Graphics(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Controller")) { Controller(); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        ImGui::Separator();
        Note("Changes apply at once. Save keeps them for the next start.");
        if (ImGui::Button("Save")) ConfigSave();
        ImGui::SameLine();
        if (ImGui::Button("Reload")) ConfigLoad();
        ImGui::SameLine();
        ImGui::Checkbox("Developer tools", &developer);
        Heading("Problems");
        if (ImGui::Button("Report a bug")) ReportBug();
        ImGui::SameLine();
        if (ImGui::Button("Open log folder")) OpenLogFolder();
        Note("Attach cocfix.log from the log folder to the report. After a crash, attach the newest file in the crashes folder too.");
        char hint[64];
        std::snprintf(hint, sizeof hint, "%s closes this window.", KeyName(g_cfg.panelKey));
        Note(hint);
    }
    ImGui::End();
}

}  // namespace ui
