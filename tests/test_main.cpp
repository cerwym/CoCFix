#include "platform/common.h"
#include "test.h"
#include <cstring>

int g_failures = 0;
std::vector<TestCase>& Tests() { static std::vector<TestCase> t; return t; }

std::wstring GameRoot()   // the game install: %COC_GAME_DIR% (build.ps1 sets it), else the default Steam path
{
    wchar_t b[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"COC_GAME_DIR", b, MAX_PATH);
    std::wstring p = (n && n < MAX_PATH) ? std::wstring(b, n)
        : L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\Call of Cthulhu";
    if (p.back() != L'\\') p += L'\\';
    return p;
}

bool HaveGame() { return GetFileAttributesW((GameRoot() + L"Engine\\d3dx9_28.dll").c_str()) != INVALID_FILE_ATTRIBUTES; }

static std::wstring TmpRoot()   // next to the test exe, in out/build/test_tmp
{
    wchar_t b[MAX_PATH];
    GetModuleFileNameW(nullptr, b, MAX_PATH);
    std::wstring p(b);
    return p.substr(0, p.find_last_of(L'\\')) + L"\\test_tmp\\";
}

static void RemoveTree(const std::wstring& dir)   // dir ends with a backslash
{
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring n = fd.cFileName;
            if (n == L"." || n == L"..") continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveTree(dir + n + L"\\");
            else DeleteFileW((dir + n).c_str());
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.substr(0, dir.size() - 1).c_str());
}

std::wstring TempDir()
{
    static int n = 0;
    CreateDirectoryW(TmpRoot().c_str(), nullptr);
    std::wstring d = TmpRoot() + std::to_wstring(++n) + L"\\";
    CreateDirectoryW(d.c_str(), nullptr);
    return d;
}

std::vector<DWORD> ReadTokens(const std::wstring& path)
{
    std::vector<DWORD> t;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return t;
    DWORD size = GetFileSize(h, nullptr), got = 0;
    t.resize(size / 4);
    if (!ReadFile(h, t.data(), size / 4 * 4, &got, nullptr) || got != size / 4 * 4) t.clear();
    CloseHandle(h);
    return t;
}

bool WriteTextFile(const std::wstring& path, const std::string& text)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    BOOL ok = text.empty() || WriteFile(h, text.data(), (DWORD)text.size(), &put, nullptr);
    CloseHandle(h);
    return ok && put == text.size();
}

int main(int argc, char** argv)
{
    LogInit(L"cocfix_tests.log");
    RemoveTree(TmpRoot());
    const char* filter = argc > 1 && argv[1][0] ? argv[1] : nullptr;
    int run = 0;
    for (auto& t : Tests()) {
        if (filter && !strstr(t.name, filter)) continue;
        int before = g_failures;
        std::printf("%s\n", t.name);
        t.fn();
        run++;
        if (g_failures != before) std::printf("  -> FAILED\n");
    }
    std::printf("%d tests, %d failures\n", run, g_failures);
    return g_failures ? 1 : 0;
}

// config.cpp (linked into the tests for its option table) needs the DLL folder; tests never load the ini.
std::wstring g_dir;
