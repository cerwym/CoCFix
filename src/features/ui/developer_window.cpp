#include "platform/common.h"
#include "features/ui/widgets.h"
#include "features/audio/audio.h"
#include "features/graphics/brightness.h"
#include "features/lighting/lighting_panel.h"
#include <cmath>
#include <cstdio>

namespace ui {
namespace {

const ImVec4 kGreen(0.4f, 0.9f, 0.4f, 1);
const ImVec4 kRed(1, 0.4f, 0.35f, 1);

void StatusRow(bool ok, const char* label, const char* detail)
{
    ImGui::TextColored(ok ? kGreen : kRed, ok ? "OK  " : "FAIL");
    ImGui::SameLine();
    ImGui::TextUnformatted(label);
    if (detail && *detail) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", detail);
    }
}

float HorizontalFov(float verticalDeg, float aspect)
{
    const float rad = 3.14159265f / 180.0f;
    return 2.0f * atanf(tanf(verticalDeg * rad * 0.5f) * aspect) / rad;
}

void Status()
{
    const PatchStatus* patches = nullptr;
    const int n = Game_GetPatchStatus(&patches);
    for (int i = 0; i < n; i++) StatusRow(patches[i].ok, patches[i].name, patches[i].note.c_str());
    StatusRow(g_dev != nullptr, "Direct3D 9 device", "");
    StatusRow(g_cfg.crashHandler, "Crash handler", "reports are written to Engine\\crashes");

    Heading("Display");
    ImGui::Text("%ux%u, %s, vsync %s", g_bbW, g_bbH, g_windowed ? "windowed" : "fullscreen",
                g_presentInterval == D3DPRESENT_INTERVAL_IMMEDIATE ? "off" : "on");
    ImGui::Text("Audio output: %s%s", Audio_Status(), Audio_RestartPending() ? " (applies next start)" : "");

    Heading("Memory");
    ImGui::Text("Address space %lu of 2048 MB, largest free block %lu MB", g_mem.usedMB, g_mem.largestFreeMB);
    if (g_mem.samples && g_mem.largestFreeMB < 128)
        ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "Address space nearly exhausted: large allocations may fail.");

    Heading("Device resets");
    ImGui::Text("Direct3D objects a device reset needs released: %d", ResTrack_LiveCount());
    if (ImGui::SmallButton("List them in the log")) ResTrack_LogLive("panel");
}

void Lighting()
{
    lighting::LightingPanel::DrawSummary();
    Heading("Brightness curves");
    if (ImGui::Button("Curve editor...")) Brightness_SetVisible(true);
}

void Camera()
{
    if (!g_proj.lastAspOut) {
        Note("No camera set yet.");
        return;
    }
    ImGui::Text("Vertical FOV %.1f -> %.1f degrees", g_proj.lastFovIn, g_proj.lastFovOut);
    ImGui::Text("Horizontal FOV %.1f degrees, aspect %.3f", HorizontalFov(g_proj.lastFovOut, g_proj.lastAspOut),
                g_proj.lastAspOut);
    ImGui::Text("Far clip %.0f", g_proj.lastFar);
}

void Controller()
{
    const PadInfo pad = Pad_GetInfo();
    if (!pad.connected) {
        Note("No controller found.");
        return;
    }
    ImGui::Text("Left stick %+.2f %+.2f   Right stick %+.2f %+.2f", pad.lx, pad.ly, pad.rx, pad.ry);
    ImGui::Text("Triggers %.2f %.2f", pad.lt, pad.rt);
    ImGui::Text("Walking speed %.0f%%   rumble %u / %u", g_padGame.moveScale >= 0 ? g_padGame.moveScale * 100 : 100.0f,
                g_padGame.motorL, g_padGame.motorR);
    ImGui::Text("Prompts now show: %s", Input_Active() == DEV_PAD ? "controller" : "keyboard and mouse");
}

}  // namespace

void DrawDeveloper(bool& open)
{
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + em * 38, vp->WorkPos.y + em * 2), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(em * 34, em * 28), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Developer", &open, ImGuiWindowFlags_NoCollapse)) {
        if (ImGui::BeginTabBar("devtabs")) {
            if (ImGui::BeginTabItem("Status")) { Status(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Lighting")) { Lighting(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Camera")) { Camera(); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Controller")) { Controller(); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}

}  // namespace ui
