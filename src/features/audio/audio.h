/**
 * @file audio.h
 * @brief Audio feature interface: FMOD init hook, Sound Options row, 5.1 initialisation.
 */
#pragma once

/** @brief FMOD Ex 4.1.5 C exports used for initialisation (__stdcall). */
struct AudioApi {
    int (__stdcall* init)(void*, int, unsigned, void*);
    int (__stdcall* setMode)(void*, int);
    int (__stdcall* getFormat)(void*, int*, int*, int*, int*, int*, int*);
    int (__stdcall* close)(void*);
};

/** @brief Outcome of InitAudioSystem. */
struct AudioInitResult {
    int code;                               ///< FMOD result of the init that was kept
    bool surround;                          ///< 5.1 is active
    const char* fallbackReason = nullptr;   ///< stage that failed when 5.1 was requested but not obtained
    int surroundError = 0;                  ///< FMOD result at that stage
};

/**
 * @brief Initialises the game's own FMOD system (*owner), in 5.1 if requested and verified.
 *
 * Never creates or releases a second system: FMOD keeps global lists shared between systems, and
 * releasing one while another exists crashed the mixer thread (crash-20261208-170433,
 * fmodex+0x20B03).
 */
AudioInitResult InitAudioSystem(const AudioApi& api, void** owner, bool surround,
    int voices, unsigned flags, void* extra);

/** @brief Hooks FMOD_System_Init via the import table. */
void Audio_InstallImportHook();
/** @brief Adds the speaker row to Sound Options. */
void Audio_InstallMenu();
/** @brief Per-frame update of the menu row and saved setting. */
void Audio_Tick();
/** @brief Current output state as text. */
const char* Audio_Status();
/** @brief True when the configured output differs from the running one. */
bool Audio_RestartPending();
