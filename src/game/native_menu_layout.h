/**
 * @file native_menu_layout.h
 * @brief Grows a native options menu to fit extra rows, keeping the original font size.
 */
#pragma once

namespace native_menu {
/**
 * @brief Tells whether the menu can take more rows.
 *
 * Call before creating rows. If false, put the extra choices on another screen; there is no
 * scrolling.
 * @param menu           The menu object.
 * @param addedRows      Rows to add.
 * @param occupiedBottom Lowest normalised Y used by decorations, 0 if none.
 */
bool CanGrow(const void* menu, unsigned addedRows, float occupiedBottom = 0.0f);
/**
 * @brief Enlarges the menu for the added rows.
 *
 * Call once after adding rows, before the original finaliser creates Back. Coordinates are
 * normalised to the game's 4:3 canvas.
 * @param menu           The menu object.
 * @param addedRows      Rows added.
 * @param occupiedBottom Lowest Y used, including any footer.
 * @return Y translation to apply to decorations that follow the rows.
 */
float GrowForExtraRows(void* menu, unsigned addedRows, float occupiedBottom = 0.0f);
}
