/**
 * @file lighting_panel.h
 * @brief The Lighting ImGui window, drawn by Panel_Render inside its ImGui frame.
 *
 * Reads and writes only through LightingManager, Profile, ShaderRegistry and ShaderCompiler.
 */
#pragma once
namespace lighting {
/** @brief Lighting window. */
class LightingPanel {
public:
    static bool Visible();
    static void SetVisible(bool v);
    /** @brief Draws the window when visible. */
    static void Draw();
    /** @brief Status lines and the open button for the main panel. */
    static void DrawSummary();
};
}
