#include "features/audio/audio.h"
#include "test.h"

namespace {
// A fake FMOD system: records every call so the tests can pin the exact sequence.
// Calls: 1 setMode(5.1)  2 setMode(stereo)  3 init  4 getFormat  5 close
struct Fake {
    int system = 0;
    int calls[10] {};
    int count = 0;
    int modeResult = 0, initResult = 0, secondInitResult = 0;
    int channels = 6;
    int inits = 0;
    void record(int call) { calls[count++] = call; }
};
Fake state;
int __stdcall SetMode(void*, int mode)
{
    CHECK(mode == 4 || mode == 2);
    state.record(mode == 4 ? 1 : 2);
    return mode == 4 ? state.modeResult : 0;
}
int __stdcall Init(void* sys, int voices, unsigned flags, void* extra)
{
    CHECK(sys == &state.system);
    CHECK_EQ(voices, 32);
    CHECK_EQ(flags, 0x900u);
    CHECK(extra == nullptr);
    state.record(3);
    return state.inits++ == 0 ? state.initResult : state.secondInitResult;
}
int __stdcall Format(void*, int*, int*, int* channels, int*, int*, int*)
{
    state.record(4); *channels = state.channels; return 0;
}
int __stdcall Close(void*) { state.record(5); return 0; }
const AudioApi api { Init, SetMode, Format, Close };
}

TEST(Audio_StockInitIsASingleInitCall)
{
    state = {};
    void* system = &state.system;
    const auto result = InitAudioSystem(api, &system, false, 32, 0x900, nullptr);
    CHECK_EQ(result.code, 0);
    CHECK(!result.surround);
    CHECK(system == &state.system);
    CHECK_EQ(state.count, 1);
    CHECK_EQ(state.calls[0], 3);
}

TEST(Audio_SurroundUsesTheGamesOwnSystemAndNeverCreatesAnother)
{
    state = {};
    void* system = &state.system;
    const auto result = InitAudioSystem(api, &system, true, 32, 0x900, nullptr);
    CHECK_EQ(result.code, 0);
    CHECK(result.surround);
    CHECK(system == &state.system);      // the pointer the game holds is never replaced
    CHECK_EQ(state.count, 3);            // setMode(5.1), init, getFormat: no close, no release
    CHECK_EQ(state.calls[0], 1);
    CHECK_EQ(state.calls[1], 3);
    CHECK_EQ(state.calls[2], 4);
}

TEST(Audio_ModeRejectedBeforeInitFallsBackToStockInit)
{
    state = {};
    state.modeResult = 30;
    void* system = &state.system;
    const auto result = InitAudioSystem(api, &system, true, 32, 0x900, nullptr);
    CHECK_EQ(result.code, 0);
    CHECK(!result.surround);
    CHECK_EQ(state.count, 2);            // setMode(5.1) fails, then one stock init, nothing was initialised so no close
    CHECK_EQ(state.calls[1], 3);
}

TEST(Audio_FailedSurroundInitRetriesStereoWithoutClosing)
{
    state = {};
    state.initResult = 12;
    void* system = &state.system;
    const auto result = InitAudioSystem(api, &system, true, 32, 0x900, nullptr);
    CHECK_EQ(result.code, 0);
    CHECK(!result.surround);
    CHECK_EQ(state.calls[2], 2);         // back to stereo
    CHECK_EQ(state.calls[3], 3);         // and initialise again
    CHECK_EQ(state.count, 4);
}

TEST(Audio_WrongChannelCountClosesAndRestoresStereo)
{
    state = {};
    state.channels = 2;
    void* system = &state.system;
    const auto result = InitAudioSystem(api, &system, true, 32, 0x900, nullptr);
    CHECK_EQ(result.code, 0);
    CHECK(!result.surround);
    // setMode(5.1), init, getFormat, close, setMode(stereo), init
    const int expect[] = {1, 3, 4, 5, 2, 3};
    CHECK_EQ(state.count, 6);
    for (int i = 0; i < 6; ++i) CHECK_EQ(state.calls[i], expect[i]);
}
