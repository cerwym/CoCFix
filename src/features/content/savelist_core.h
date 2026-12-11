/**
 * @file savelist_core.h
 * @brief Which save folders the game's Load/Save list is shown, and in what order.
 *
 * The game keeps at most 6 saves in its list, taken in directory (alphabetical) order. CoCFix
 * gives it one window of the full list instead, newest first, and moves the window on request.
 * This part has no game dependencies so the unit tests can cover it.
 */
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace savelist {

/** @brief Longest folder name the game can store (HfeStorage eMaxNameSize is 64, including the terminator). */
inline constexpr size_t kMaxName = 63;

/** @brief One folder in the save directory. */
struct Folder {
    std::string name;    ///< folder name, no path
    uint64_t    time;    ///< last write time of its save file (FILETIME ticks)
    bool        hasSave; ///< the folder holds a save file
};

/** @brief The folders to report to the game's scan. */
struct Plan {
    std::vector<std::string> names;   ///< autosave folders first, then the window, newest first
    int total = 0;                    ///< regular saves in the full list
    int offset = 0;                   ///< index of the window's first save (after clamping)
};

/** @brief True for autosave folders ("auto" anywhere in the name, any case), which the game keeps apart. */
bool IsAutoName(const std::string& name);

/**
 * @brief Builds the scan result.
 * @param folders Every folder in the save directory.
 * @param offset  Requested index of the first save in the window; clamped to the last full window.
 * @param window  Number of regular saves to report.
 *
 * Folders without a save file and names longer than kMaxName are left out.
 */
Plan BuildPlan(std::vector<Folder> folders, int offset, int window);

/** @brief Offset after moving one window forward (+1) or back (-1), clamped as BuildPlan does. */
int Step(int offset, int delta, int total, int window);

}  // namespace savelist
