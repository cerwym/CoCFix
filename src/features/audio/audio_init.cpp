/**
 * @file audio_init.cpp
 * @brief Initialises the game's FMOD system in 5.1 with a fallback to stereo.
 */
#include "features/audio/audio.h"

/** @brief See audio.h. */
AudioInitResult InitAudioSystem(const AudioApi& api, void** owner, bool surround,
    int voices, unsigned flags, void* extra)
{
    if (!surround) return {api.init(*owner, voices, flags, extra), false};

    // FMOD Ex 4.1.5: the speaker mode must be set before Init. An initialised system can be
    // closed, given another mode and initialised again.
    constexpr int kFmodStereo = 2, kFmod51 = 4;
    void* const system = *owner;
    const char* stage = "set speaker mode";
    bool initialised = false;
    int code = api.setMode(system, kFmod51);
    const bool modeChanged = code == 0;
    if (modeChanged) {
        stage = "initialize";
        code = api.init(system, voices, flags, extra);
        initialised = code == 0;
    }
    if (initialised) {
        stage = "query six-channel mixer";
        int channels = 0;
        code = api.getFormat(system, nullptr, nullptr, &channels, nullptr, nullptr, nullptr);
        if (!code && channels == 6) return {0, true};
        if (!code) code = -1;
        api.close(system);                          // back to an uninitialised system
    }
    // Fall back to stereo on the same system. A rejected mode changed nothing, so no reset.
    if (modeChanged) api.setMode(system, kFmodStereo);
    return {api.init(system, voices, flags, extra), false, stage, code};
}
