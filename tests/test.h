// CoCFix unit tests: a tiny framework (no dependencies). Run out\build\cocfix_tests.exe [filter].
#pragma once
#include <windows.h>
#include <cstdio>
#include <string>
#include <vector>

struct TestCase { const char* name; void (*fn)(); };
std::vector<TestCase>& Tests();
struct TestReg { TestReg(const char* n, void (*f)()) { Tests().push_back({ n, f }); } };
extern int g_failures;

#define TEST(name) static void name(); static TestReg reg_##name(#name, name); static void name()
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); g_failures++; } } while (0)
#define CHECK_EQ(a, b) do { auto _a = (a); auto _b = (b); if (!(_a == _b)) { std::printf("  FAIL %s:%d: %s == %s\n", __FILE__, __LINE__, #a, #b); g_failures++; } } while (0)

bool HaveGame();                               // the game install has Engine\d3dx9_28.dll
#define NEEDS_GAME() do { if (!HaveGame()) { std::printf("  SKIP (no game install, set COC_GAME_DIR)\n"); return; } } while (0)
std::wstring GameRoot();                       // the game install, trailing backslash (%COC_GAME_DIR%)
inline std::wstring ShadersDir() { return GameRoot() + L"Resources\\PC\\SHADERS\\"; }
std::wstring TempDir();                        // a new empty folder under out\build\test_tmp\, trailing backslash
std::vector<DWORD> ReadTokens(const std::wstring& path);   // empty if unreadable
bool WriteTextFile(const std::wstring& path, const std::string& text);
