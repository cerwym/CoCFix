/**
 * @file audio.cpp
 * @brief FMOD Ex hooks: optional 5.1 output, Sound Options speaker row, voice trace.
 *
 * FMOD_System_Init is hooked through the exe import table. The speaker row is added to the
 * Sound Options menu by redirecting the call to the menu finisher.
 */
#include "platform/common.h"
#include "features/audio/audio.h"
#include "game/addresses.h"
#include "game/gametext.h"
#include <atomic>
#include <intrin.h>
#include <mutex>
#include <string>
#include <unordered_map>

namespace {
constexpr uintptr_t kInitReturn = game::addr::SoundInitReturn;   ///< return address of the game's own FMOD init call
constexpr uintptr_t kSystemOwner = game::addr::SoundSystemOwner; ///< owning pointer to the FMOD system
/// Text ids registered for the Sound Options row (outside the game's own id range).
constexpr int kOutput = 0x7F10, kStereo = 0x7F11, kSurround = 0x7F12;

decltype(AudioApi::init) s_originalInit;   ///< FMOD_System_Init as exported by fmodex.dll
bool s_importHooked = false;               ///< import hook installed
bool s_menuLinked = false;                 ///< Sound Options row installed
bool s_requestedAtStart = false;           ///< 5.1 was requested when the game started
/** @brief Speaker output state after FMOD init. */
enum class Output { Pending, Stereo, Surround, Fallback, Failed };
std::atomic<Output> s_effective = Output::Pending;
int s_menuChoice = 0;                      ///< value bound to the menu row: 0 stereo, 1 5.1

// Voice trace (Dev/AudioTrace): logs FMOD sound creation, playback and stop.
using PlayFn = int (WINAPI*)(void*, int, void*, int, void**);
using CreateFn = int (WINAPI*)(void*, const char*, unsigned, void*, void**);
using StopFn = int (WINAPI*)(void*);
using CountFn = int (WINAPI*)(void*, int*);
PlayFn s_play; CreateFn s_create; StopFn s_stop; CountFn s_count;   ///< original FMOD functions
std::mutex s_diagLock;                                  ///< guards the maps and counters below
std::unordered_map<void*, std::string> s_names;         ///< sound handle to file name
std::unordered_map<void*, std::string> s_chanName;      ///< channel handle to sound name
int s_voices = 0, s_peak = 0, s_failed = 0;             ///< max channels, peak playing, failed plays

/** @brief Logs FMOD_System_CreateSound and remembers the sound name. */
int WINAPI DiagCreate(void* sys, const char* name, unsigned mode, void* info, void** sound)
{
    const int r = s_create(sys, name, mode, info, sound);
    std::lock_guard<std::mutex> g(s_diagLock);
    const bool fromMem = (mode & 0x800) || (mode & 0x1000);   // memory or raw open: no file name
    if (r) { Log("audio: CreateSound FAILED %d mode=%08X %s", r, mode, fromMem ? "(memory)" : (name ? name : "?")); }
    else if (sound && *sound) {
        s_names[*sound] = fromMem ? "(memory)" : (name ? name : "?");
        Log("audio: load %p mode=%08X %s", *sound, mode, s_names[*sound].c_str());
    }
    return r;
}

/** @brief Logs FMOD_System_PlaySound with the playing-channel count. */
int WINAPI DiagPlay(void* sys, int idx, void* sound, int paused, void** chan)
{
    const int r = s_play(sys, idx, sound, paused, chan);
    int n = -1;
    if (s_count) s_count(sys, &n);
    std::lock_guard<std::mutex> g(s_diagLock);
    if (n > s_peak) s_peak = n;
    const char* nm = s_names.count(sound) ? s_names[sound].c_str() : "?";
    if (r) ++s_failed;
    if (chan && *chan && !r) s_chanName[*chan] = nm;
    Log("audio: play%s result=%d channel=%d playing=%d/%d (peak %d, failed %d) %s",
        r ? " FAILED" : "", r, idx, n, s_voices, s_peak, s_failed, nm);
    return r;
}

/** @brief Logs FMOD_Channel_Stop. */
int WINAPI DiagStop(void* chan)
{
    {
        std::lock_guard<std::mutex> g(s_diagLock);
        auto it = s_chanName.find(chan);
        Log("audio: stop %p %s", chan, it == s_chanName.end() ? "?" : it->second.c_str());
        if (it != s_chanName.end()) s_chanName.erase(it);
    }
    return s_stop(chan);
}

/** @brief Hooks the FMOD functions used by the voice trace when Dev/AudioTrace is set. */
void InstallDiag()
{
    if (!g_cfg.audioTrace) return;
    HMODULE mod = GetModuleHandleW(L"fmodex.dll");
    HMODULE exe = GetModuleHandleW(nullptr);
    s_count = reinterpret_cast<CountFn>(mod ? GetProcAddress(mod, "FMOD_System_GetChannelsPlaying") : nullptr);
    bool a = IATHook(exe, "fmodex.dll", "FMOD_System_PlaySound", reinterpret_cast<void*>(&DiagPlay), reinterpret_cast<void**>(&s_play));
    bool b = IATHook(exe, "fmodex.dll", "FMOD_System_CreateSound", reinterpret_cast<void*>(&DiagCreate), reinterpret_cast<void**>(&s_create));
    bool c = IATHook(exe, "fmodex.dll", "FMOD_Channel_Stop", reinterpret_cast<void*>(&DiagStop), reinterpret_cast<void**>(&s_stop));
    Log("audio: trace hooks play=%d create=%d stop=%d count=%d", a, b, c, s_count != nullptr);
}

/**
 * @brief Replacement for FMOD_System_Init.
 *
 * Only the game's own call (matched by return address and code bytes) is handled; any other
 * caller, or an unrecognised exe or FMOD build, gets the original function.
 */
int WINAPI HookedInit(void* system, int voices, unsigned flags, void* extra)
{
    s_voices = voices;
    Log("audio: FMOD init maxchannels=%d flags=%08X", voices, flags);
    if (reinterpret_cast<uintptr_t>(_ReturnAddress()) != kInitReturn)
        return s_originalInit(system, voices, flags, extra);

    // The call loads the only owning pointer (SoundSystemOwner) and the game reloads it right
    // after the call, before configuring 3D.
    static const uint8_t initSite[] = {
        0xA1,0x20,0x49,0x6F,0x00,0x6A,0x00,0x68,0x00,0x09,0x00,0x00,
        0x6A,0x20,0x50,0xE8,0xB5,0x10,0x00,0x00
    };
    static const uint8_t reload[] = {0x8B,0x0D,0x20,0x49,0x6F,0x00};
    static const uint8_t thunk[] = {0xFF,0x25,0x68,0x83,0x62,0x00};
    if (!CheckBytes(game::addr::SoundInitSite, initSite, sizeof initSite) ||
        !CheckBytes(game::addr::SoundReloadSite, reload, sizeof reload) ||
        !CheckBytes(game::addr::SoundInitThunk, thunk, sizeof thunk))
        return s_originalInit(system, voices, flags, extra);

    auto* owner = reinterpret_cast<void**>(kSystemOwner);
    HMODULE mod = GetModuleHandleW(L"fmodex.dll");
    const AudioApi api {
        s_originalInit,
        reinterpret_cast<decltype(AudioApi::setMode)>(GetProcAddress(mod, "FMOD_System_SetSpeakerMode")),
        reinterpret_cast<decltype(AudioApi::getFormat)>(GetProcAddress(mod, "FMOD_System_GetSoftwareFormat")),
        reinterpret_cast<decltype(AudioApi::close)>(GetProcAddress(mod, "FMOD_System_Close"))
    };
    using GetVersion = int (WINAPI*)(void*, unsigned*);
    const auto versionFn = reinterpret_cast<GetVersion>(GetProcAddress(mod, "FMOD_System_GetVersion"));
    unsigned version = 0;
    const bool canTrySurround = system && *owner == system && api.setMode &&
        api.getFormat && api.close && versionFn && !versionFn(system, &version) &&
        version == 0x00040105 &&   // FMOD Ex 4.1.5
        GetProcAddress(mod, "FMOD_System_Init") == reinterpret_cast<FARPROC>(s_originalInit);
    const auto result = canTrySurround
        ? InitAudioSystem(api, owner, s_requestedAtStart, voices, flags, extra)
        : AudioInitResult{s_originalInit(system, voices, flags, extra), false, "unrecognized FMOD API"};
    s_effective = result.code ? Output::Failed : result.surround ? Output::Surround
                : s_requestedAtStart ? Output::Fallback : Output::Stereo;
    if (s_requestedAtStart && !result.surround)
        Log("audio: 5.1 fallback at %s (%d)", result.fallbackReason, result.surroundError);
    Log("audio: requested=%s result=%d effective=%s (FMOD version 0x%08X)",
        s_requestedAtStart ? "5.1" : "Stereo", result.code, Audio_Status(), version);
    return result.code;
}

// Menu helper signatures (game functions, __thiscall).
using CreateItem = void* (__thiscall*)(void*, const char*);
using SetInt = void (__thiscall*)(void*, int);
using Bind = void (__thiscall*)(void*, int*);
using Layout = void (__thiscall*)(void*, int, int, int);

/** @brief Replaces the Sound Options finisher: appends the speaker row, then calls the original. */
void __fastcall FinishSoundOptions(void* menu, void*)
{
    auto* item = reinterpret_cast<CreateItem>(game::addr::MenuCreateItem)(menu, "TEXTOPTIONENUM");
    if (item) {
        reinterpret_cast<SetInt>(game::addr::MenuItemSetTextId)(item, kOutput);
        const auto addChoice = reinterpret_cast<SetInt>(game::addr::MenuItemAddChoice);
        addChoice(item, kStereo);
        addChoice(item, kSurround);
        reinterpret_cast<Bind>(game::addr::MenuItemBind)(item, &s_menuChoice);
        reinterpret_cast<Layout>(game::addr::MenuItemSetLayout)(item, -1, -2, -2);
    }
    reinterpret_cast<void (__thiscall*)(void*)>(game::addr::MenuFinish)(menu);
}
}  // namespace

/** @brief Hooks FMOD_System_Init through the exe import table; call before the game initialises audio. */
void Audio_InstallImportHook()
{
    s_requestedAtStart = g_cfg.audioSurround;
    s_menuChoice = s_requestedAtStart;
    s_importHooked = IATHook(GetModuleHandleW(nullptr), "fmodex.dll", "FMOD_System_Init",
        reinterpret_cast<void*>(&HookedInit), reinterpret_cast<void**>(&s_originalInit));
    InstallDiag();
    Log("audio: early FMOD init hook %s", s_importHooked ? "installed" : "unavailable");
}

/** @brief Adds the speaker row to Sound Options if the exe matches the expected bytes. */
void Audio_InstallMenu()
{
    if (!s_importHooked) return;
    static const uint8_t site[] = {
        0x8B,0xCE,0xC7,0x87,0x88,0x01,0x00,0x00,0x02,0x00,0x00,0x00,
        0xE8,0x91,0x56,0x00,0x00,0x56,0x68,0x60,0xBF,0x62,0x00
    };
    static const uint8_t name[] = "SOUNDOPTIONS";
    struct Fingerprint { uintptr_t address; uint8_t bytes[8]; };
    static const Fingerprint functions[] = {
        {game::addr::MenuCreateItem,{0x83,0xEC,0x18,0x8B,0x44,0x24,0x1C,0x56}},
        {game::addr::MenuItemSetTextId,{0x8B,0x44,0x24,0x04,0x89,0x81,0x3C,0x01}},
        {game::addr::MenuItemAddChoice,{0x56,0x8B,0xF1,0x8D,0x44,0x24,0x08,0x50}},
        {game::addr::MenuItemBind,{0x8B,0x44,0x24,0x04,0x85,0xC0,0x89,0x81}},
        {game::addr::MenuItemSetLayout,{0x8B,0x44,0x24,0x04,0x8B,0x54,0x24,0x08}},
        {game::addr::MenuFinish,{0x81,0xEC,0,0x01,0,0,0x56,0x68}},
    };
    bool matches = CheckBytes(game::addr::SoundOptionsFinishSite, site, sizeof site) &&
                   CheckBytes(game::addr::SoundOptionsName, name, sizeof name);
    for (const auto& fn : functions)
        matches = matches && CheckBytes(fn.address, fn.bytes, sizeof fn.bytes);
    if (matches) {
        GameText_Register(kOutput, "Speakers");
        GameText_Register(kStereo, "Stereo");
        GameText_Register(kSurround, "5.1");
        const auto displacement = reinterpret_cast<uintptr_t>(&FinishSoundOptions) - game::addr::SoundOptionsFinishEnd;
        s_menuLinked = WriteBytes(game::addr::SoundOptionsFinishDisp, &displacement, sizeof displacement);
    }
    Log("audio: Game Options speaker choice %s", s_menuLinked ? "linked" : "unavailable");
}

/** @brief Per-frame: saves a changed menu choice to the config and updates the row label. */
void Audio_Tick()
{
    if (!s_menuLinked) return;
    if (s_menuChoice >= 0 && s_menuChoice <= 1 &&
        g_cfg.audioSurround != static_cast<bool>(s_menuChoice)) {
        g_cfg.audioSurround = s_menuChoice != 0;
        ConfigSave();
        Log("audio: saved %s for next launch", g_cfg.audioSurround ? "5.1" : "Stereo");
    }

    const char* label = "Speakers";
    if (Audio_RestartPending()) label = "Speakers (restart)";
    else if (s_effective == Output::Fallback) label = "Speakers (fallback)";
    static const char* displayed = nullptr;
    if (displayed != label) {
        GameText_Register(kOutput, label);
        displayed = label;
    }
}

/** @brief True when the configured output differs from the one FMOD started with. */
bool Audio_RestartPending() { return g_cfg.audioSurround != s_requestedAtStart; }

/** @brief Human-readable output state for logs and the panel. */
const char* Audio_Status()
{
    if (!s_importHooked) return "Stock output (hook unavailable)";
    switch (s_effective.load()) {
    case Output::Pending: return "Waiting for FMOD initialization";
    case Output::Stereo: return "Stereo";
    case Output::Surround: return "5.1 FMOD mix";
    case Output::Fallback: return "Stereo fallback";
    case Output::Failed: return "FMOD initialization failed";
    }
    return "Unknown FMOD state";
}
