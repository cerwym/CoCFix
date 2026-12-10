#include "features/ui/widgets.h"
#include "platform/common.h"
#include <cstdio>

namespace ui {

void Note(const char* text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

void Heading(const char* text)
{
    ImGui::Spacing();
    ImGui::SeparatorText(text);
}

const char* KeyName(int vk)
{
    static char name[32];
    LONG scan = (LONG)MapVirtualKeyA((UINT)vk, MAPVK_VK_TO_VSC) << 16;
    if (!scan || !GetKeyNameTextA(scan, name, sizeof name)) std::snprintf(name, sizeof name, "key %d", vk);
    return name;
}

void DrawFrameStats(const ImVec2& graphSize)
{
    ImGui::Text("%.0f fps   %.1f ms   1%% low %.0f fps", g_stats.avgFps, g_stats.avgMs, g_stats.low1Fps);
    float plot[FrameStats::N];
    for (int i = 0; i < FrameStats::N; i++) plot[i] = g_stats.ms[(g_stats.head + i) % FrameStats::N];
    ImGui::PlotLines("##pacing", plot, FrameStats::N, 0, nullptr, 0.0f, 50.0f, graphSize);
}

void DrawFpsOverlay()
{
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(em * 0.8f, em * 0.8f));
    ImGui::SetNextWindowBgAlpha(0.45f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("##fps", nullptr, flags)) {
        if (g_cfg.showPacing) DrawFrameStats(ImVec2(em * 16, em * 4));
        else ImGui::Text("%.0f fps   %.1f ms", g_stats.avgFps, g_stats.avgMs);
    }
    ImGui::End();
}

void DrawLog(bool interactive)
{
    static std::string lines[200];
    const int n = LogSnapshot(lines, 200);
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float em = ImGui::GetFontSize();

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoSavedSettings;
    if (interactive) {
        ImGui::SetNextWindowPos(ImVec2(em * 2, vp->WorkSize.y - em * 18), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(em * 50, em * 16), ImGuiCond_FirstUseEver);
    } else {
        ImGui::SetNextWindowPos(ImVec2(em * 0.8f, vp->WorkSize.y - em * 0.8f), ImGuiCond_Always, ImVec2(0, 1));
        ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.45f, em * 12), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.55f);
        flags |= ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing |
                 ImGuiWindowFlags_NoNav;
    }
    if (ImGui::Begin("Log", interactive ? &g_cfg.showLog : nullptr, flags)) {
        for (int i = 0; i < n; i++) ImGui::TextUnformatted(lines[i].c_str());
        if (!interactive || ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f) ImGui::SetScrollHereY(1.0f);
    }
    ImGui::End();
}

}  // namespace ui
