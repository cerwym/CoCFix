/**
 * @file gametext.h
 * @brief Text for the ids reserved for CoCFix (0x7F00..0x7FFF), returned by the GetText hook in
 *        glyphtext.cpp. Features register their strings here instead of editing that hook.
 */
#pragma once
/** @brief Registers text for an id. @p text must stay valid; call at install time. */
void GameText_Register(int id, const char* text);
/** @brief Returns the text registered for @p id, or nullptr. */
const char* GameText_Find(int id);
