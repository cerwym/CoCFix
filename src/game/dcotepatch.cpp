/**
 * @file dcotepatch.cpp
 * @brief Detection of DCoTEPatch by the backup files it leaves behind.
 */
/**
 * @file dcotepatch.cpp
 * @brief Detection of DCoTEPatch by the backup files it leaves behind.
 */
#include "game/dcotepatch.h"

const std::vector<std::wstring>& DcotePatchBackupFiles()
{
    static const std::vector<std::wstring> files = {
        L"Engine\\CoCMainWin32.original.exe",
        L"scripts\\01_house.original.bat",
        L"Resources\\PC\\SHADERS\\Skydome_NoColor.original.vso",
        L"Resources\\PC\\SHADERS\\psModulateColorByAlpha.original.pso",
    };
    return files;
}

std::vector<std::wstring> DcotePatchMarkers(const std::wstring& gameRoot, bool (*exists)(const std::wstring&))
{
    std::vector<std::wstring> found;
    for (const auto& rel : DcotePatchBackupFiles())
        if (exists(gameRoot + rel)) found.push_back(rel);
    return found;
}
