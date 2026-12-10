/**
 * @file widgets.h
 * @brief Small ImGui helpers and the windows drawn by the panel.
 */
#pragma once
#include "imgui.h"

namespace ui {

/** @brief Grey wrapped text under a control. */
void Note(const char* text);

/** @brief Spaced section heading. */
void Heading(const char* text);

/** @brief Name of a virtual key as Windows shows it, for example "F10". */
const char* KeyName(int vk);

/** @brief Frame rate, frame time and the frame-time graph. */
void DrawFrameStats(const ImVec2& graphSize);

/** @brief Settings window. @param open Cleared when the window is closed. */
void DrawSettings(bool& open, bool& developer);

/** @brief Developer window: status, lighting, brightness curves and diagnostics. */
void DrawDeveloper(bool& open);

/** @brief Log window. Interactive while the panel is open, otherwise a click-through overlay. */
void DrawLog(bool interactive);

/** @brief Frame-rate overlay shown while the panel is closed. */
void DrawFpsOverlay();

}  // namespace ui
