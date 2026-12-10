/**
 * @file gametext.cpp
 * @brief Registry of the text ids reserved for CoCFix (0x7F00..0x7FFF).
 */
#include "game/gametext.h"

namespace {
/// One registered string.
/// One registered string.
struct Entry { int id; const char* text; };
Entry s_entries[32];
int s_count = 0;
/// True if the id is in the reserved range.
bool InReservedRange(int id) { return id >= 0x7F00 && id <= 0x7FFF; }
}

/** @brief Registers or replaces the text for an id in the reserved range; other ids are ignored. */
void GameText_Register(int id, const char* text)
{
    if (!InReservedRange(id)) return;
    for (int i = 0; i < s_count; i++) if (s_entries[i].id == id) { s_entries[i].text = text; return; }
    if (s_count < 32) s_entries[s_count++] = { id, text };
}

/** @brief Returns the registered text, or nullptr. */
/** @brief Returns the registered text, or nullptr. */
const char* GameText_Find(int id)
{
    if (!InReservedRange(id)) return nullptr;
    for (int i = 0; i < s_count; i++) if (s_entries[i].id == id) return s_entries[i].text;
    return nullptr;
}
