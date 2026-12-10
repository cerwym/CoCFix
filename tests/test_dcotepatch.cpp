#include "game/dcotepatch.h"
#include "test.h"
#include <set>

static std::set<std::wstring> g_files;
static bool Exists(const std::wstring& p) { return g_files.count(p) != 0; }

TEST(DcotePatch_CleanInstallHasNoMarkers)
{
    g_files = { L"C:\\g\\Engine\\CoCMainWin32.exe", L"C:\\g\\scripts\\01_house.bat" };
    CHECK(DcotePatchMarkers(L"C:\\g\\", Exists).empty());
}

TEST(DcotePatch_ExeBackupAloneIsEnough)
{
    g_files = { L"C:\\g\\Engine\\CoCMainWin32.original.exe" };
    auto m = DcotePatchMarkers(L"C:\\g\\", Exists);
    CHECK(m.size() == 1 && m[0] == L"Engine\\CoCMainWin32.original.exe");
}

TEST(DcotePatch_EachBackupKindIsReported)
{
    g_files = { L"C:\\g\\scripts\\01_house.original.bat", L"C:\\g\\Resources\\PC\\SHADERS\\Skydome_NoColor.original.vso",
                L"C:\\g\\Resources\\PC\\SHADERS\\psModulateColorByAlpha.original.pso" };
    CHECK(DcotePatchMarkers(L"C:\\g\\", Exists).size() == 3);
}
