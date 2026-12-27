#include "features/input/padmap.h"
#include "test.h"

TEST(PadMap_ButtonsUseTheXboxBitsTheMappingExpects)
{
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_SOUTH), 0x1000);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_EAST), 0x2000);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_WEST), 0x4000);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_NORTH), 0x8000);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_DPAD_UP), 0x0001);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_DPAD_DOWN), 0x0002);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_DPAD_LEFT), 0x0004);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_DPAD_RIGHT), 0x0008);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_START), 0x0010);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_BACK), 0x0020);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_LEFT_STICK), 0x0040);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_RIGHT_STICK), 0x0080);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), 0x0100);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER), 0x0200);
    CHECK_EQ(PadButtonBit(SDL_GAMEPAD_BUTTON_GUIDE), 0);
}

TEST(PadMap_StickYPointsUpAndTriggersFillAByte)
{
    CHECK_EQ(PadStickY(-32768), 32767);
    CHECK_EQ(PadStickY(32767), -32767);
    CHECK_EQ(PadStickY(0), 0);
    CHECK_EQ((int)PadTrigger(0), 0);
    CHECK_EQ((int)PadTrigger(32767), 255);
}

TEST(PadPick_FollowsTheControllerBeingUsed)
{
    PadState pads[2] = {};
    CHECK_EQ(PadPick(pads, 2, -1), 0);          // nothing touched yet: the first one
    CHECK_EQ(PadPick(pads, 2, 1), 1);           // idle pads do not take over
    pads[1].buttons = 0x1000;
    CHECK_EQ(PadPick(pads, 2, 0), 1);           // a button on the other pad
    pads[0].lx = 30000;
    CHECK_EQ(PadPick(pads, 2, 0), 0);           // the current pad keeps control while it is in use
    CHECK_EQ(PadPick(pads, 0, -1), -1);
}

TEST(PadPick_IgnoresStickDriftAndARestingTrigger)
{
    PadState pads[2] = {};
    pads[1].lx = 4000; pads[1].ry = -4000; pads[1].rt = 20;
    CHECK_EQ(PadPick(pads, 2, 0), 0);
    pads[1].rt = 200;
    CHECK_EQ(PadPick(pads, 2, 0), 1);
}

TEST(PadEnv_RemovesWhatALauncherUsesToHideControllers)
{
    const wchar_t* hiding[] = { L"SDL_GAMECONTROLLER_IGNORE_DEVICES", L"SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT",
                                L"SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD", L"SDL_JOYSTICK_HIDAPI_STEAMXBOX" };
    for (auto n : hiding) SetEnvironmentVariableW(n, L"0x28de/0x1304");
    SetEnvironmentVariableW(L"SDL_LOGGING", L"keep");
    PadClearLauncherHints();
    wchar_t v[32];
    for (auto n : hiding) CHECK_EQ(GetEnvironmentVariableW(n, v, 32), 0u);
    CHECK(GetEnvironmentVariableW(L"SDL_LOGGING", v, 32) > 0);
    SetEnvironmentVariableW(L"SDL_LOGGING", nullptr);
}
