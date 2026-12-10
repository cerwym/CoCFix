#pragma once
/**
 * @file dcotepatch.h
 * @brief Detection of DCoTEPatch, the older exe patcher.
 *
 * DCoTEPatch edits CoCMainWin32.exe, scripts\*.bat and two shaders in place and keeps `.original`
 * backups next to each changed file. CoCFix does the same work without modifying game files and
 * cannot be combined with it.
 */
#include <string>
#include <vector>

/** @brief Backup files that only DCoTEPatch creates, relative to the game root (the folder above Engine\). */
const std::vector<std::wstring>& DcotePatchBackupFiles();

/**
 * @brief Finds DCoTEPatch backup files.
 * @param gameRoot Game root folder, ending with a backslash.
 * @param exists   Returns whether a file is present.
 * @return Markers found, relative to the game root; empty if the game is not patched.
 */
std::vector<std::wstring> DcotePatchMarkers(const std::wstring& gameRoot, bool (*exists)(const std::wstring&));
