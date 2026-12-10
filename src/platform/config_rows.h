/**
 * @file config_rows.h
 * @brief Read-only view of the cocfix.ini option table in config.cpp, used by the unit tests.
 */
#pragma once
#include <cstddef>

/** @brief When a setting takes effect. */
enum class Apply {
    Live = 0,      ///< immediately
    IniOnly,       ///< read at game start; not shown in the game or the panel
    RestartAudio   ///< the speaker mode, the one setting that needs a restart
};

/** @brief One row of the option table; @c help is null when the key has no ini comment. */
struct ConfigRowInfo { const char* section; const char* key; const char* help; Apply apply; };
/** @brief Number of rows. */
size_t        ConfigRowCount();
/** @brief Row @p i, 0 <= i < ConfigRowCount(). */
ConfigRowInfo ConfigRow(size_t i);
