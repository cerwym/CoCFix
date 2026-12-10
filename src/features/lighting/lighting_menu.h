/**
 * @file lighting_menu.h
 * @brief Lighting row in the game's Video Options menu.
 */
#pragma once

namespace lighting {
/** @brief Installs and drives the Video Options row. */
class LightingMenu {
public:
    /** @brief Links the row if the exe matches. */
    static void Install();
    /** @brief Per-frame update. */
    static void Tick();
    /** @brief True when the row is installed. */
    static bool Linked();
};
}
