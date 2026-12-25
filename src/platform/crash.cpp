/**
 * @file crash.cpp
 * @brief Crash handler and the [Crash] SingleCore affinity option.
 *
 * On an unhandled exception it restores the desktop (exclusive fullscreen otherwise leaves a
 * black screen), writes `Engine\crashes\crash-<time>.txt` and an optional minidump, explains
 * known crashes, and ends the process.
 *
 * The game's statically linked CRT installs its own unhandled-exception filter at start-up, so
 * SetUnhandledExceptionFilter is IAT-hooked to keep the crash handler installed and remember the CRT's.
 */
#include "platform/common.h"
#include "game/addresses.h"
#include <cstdio>
#include <dbghelp.h>

/// Result of the last device Reset (see common.h).
volatile HRESULT g_lastResetHr = S_OK;
volatile LONG    g_resetCount = 0;

/// The game CRT's filter, called for C++ exceptions.
static LPTOP_LEVEL_EXCEPTION_FILTER s_gameFilter = nullptr;
static volatile LONG s_inCrash = 0;

/// Original SetUnhandledExceptionFilter.
typedef LPTOP_LEVEL_EXCEPTION_FILTER(WINAPI* SetUEF_t)(LPTOP_LEVEL_EXCEPTION_FILTER);
static SetUEF_t o_SetUEF = nullptr;

/** @brief Short name of an exception code. */
static const char* CodeName(DWORD c)
{
    switch (c) {
    case EXCEPTION_ACCESS_VIOLATION:      return "access violation";
    case EXCEPTION_ILLEGAL_INSTRUCTION:   return "illegal instruction";
    case EXCEPTION_INT_DIVIDE_BY_ZERO:    return "integer divide by zero";
    case EXCEPTION_STACK_OVERFLOW:        return "stack overflow";
    case EXCEPTION_PRIV_INSTRUCTION:      return "privileged instruction";
    case EXCEPTION_IN_PAGE_ERROR:         return "in-page error";
    case 0xE06D7363:                      return "C++ exception";
    case 0xC0000409:                      return "stack buffer overrun / fail-fast";
    default:                              return "exception";
    }
}

/** @brief Formats an address as "module.dll+0x1234"; "?" if it is in no module. The CoCFix DLL is prefixed "CoCFix ". */
void ModOffset(uintptr_t a, char* out, size_t n)
{
    HMODULE m = nullptr;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)a, &m) && m) {
        char path[MAX_PATH];
        GetModuleFileNameA(m, path, MAX_PATH);
        const char* base = strrchr(path, '\\');
        HMODULE self = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)&ModOffset, &self);
        snprintf(out, n, "%s%s+0x%X", m == self ? "CoCFix " : "", base ? base + 1 : path, (unsigned)(a - (uintptr_t)m));
    } else {
        snprintf(out, n, "?");
    }
}

/** @brief True if the address is in committed, executable image memory. */
static bool IsCode(uintptr_t a)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((void*)a, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT || mbi.Type != MEM_IMAGE) return false;
    return (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

/** @brief Plain-language explanation for a crash at @p eip, or nullptr if it is not a known one. */
static const char* KnownCrash(uintptr_t eip)
{
    if (eip >= game::addr::BackBufferUseBegin && eip < game::addr::BackBufferUseEnd && FAILED(g_lastResetHr))
        return "Known stock bug: after Alt-Tab the Direct3D device reset failed (exclusive fullscreen),\r\n"
               "the game ignored the failure and then used its released back buffer.\r\n"
               "Fix: set Windowed=1 in Engine\\cocfix.ini (borderless window, the default).";
    if (eip >= game::addr::DeviceResetBegin && eip < game::addr::DeviceResetEnd)
        return "Crash in the game's device-reset code (Alt-Tab / display change in exclusive fullscreen).\r\n"
               "Fix: set Windowed=1 in Engine\\cocfix.ini.";
    return nullptr;
}

/** @brief Unhandled-exception filter: writes the report and minidump, shows a message, ends the process. */
static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* ep)
{
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    // C++ exceptions belong to the CRT's own filter (terminate()).
    if (code == 0xE06D7363 && s_gameFilter) return s_gameFilter(ep);
    if (InterlockedExchange(&s_inCrash, 1)) return EXCEPTION_EXECUTE_HANDLER;

    uintptr_t eip = (uintptr_t)ep->ExceptionRecord->ExceptionAddress;
    char where[160];
    ModOffset(eip, where, sizeof where);
    const char* known = KnownCrash(eip);

    // 1. Give the screen back before anything slow.
    if (g_hwnd && !g_windowed) ShowWindow(g_hwnd, SW_MINIMIZE);
    ChangeDisplaySettingsExW(nullptr, nullptr, nullptr, 0, nullptr);

    // 2. Report.
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t stamp[64];
    swprintf(stamp, 64, L"crash-%04d%02d%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::wstring dir = g_dir + L"crashes\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring txt = dir + stamp + L".txt", dmp = dir + stamp + L".dmp";

    Log("CRASH: %s (0x%08lX) at %s, thread %lu", CodeName(code), code, where, GetCurrentThreadId());
    FILE* f = _wfopen(txt.c_str(), L"w");
    if (f) {
        CONTEXT* c = ep->ContextRecord;
        fprintf(f, "Call of Cthulhu: Dark Corners of the Earth crashed (CoCFix %s)\n", COCFIX_BUILD_VERSION);
        fprintf(f, "Time      %04d-%02d-%02d %02d:%02d:%02d, uptime %.1f s\n", t.wYear, t.wMonth, t.wDay,
                t.wHour, t.wMinute, t.wSecond, Uptime());
        fprintf(f, "Exception %s (0x%08lX) at %s (0x%08X)\n", CodeName(code), code, where, (unsigned)eip);
        if (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2)
            fprintf(f, "          %s address 0x%08X\n",
                    ep->ExceptionRecord->ExceptionInformation[0] == 1 ? "writing" :
                    ep->ExceptionRecord->ExceptionInformation[0] == 8 ? "executing" : "reading",
                    (unsigned)ep->ExceptionRecord->ExceptionInformation[1]);
        fprintf(f, "Thread    %lu (%s)\n", GetCurrentThreadId(),
                GetCurrentThreadId() == g_renderThread ? "render thread" : "other");
        if (known) fprintf(f, "\nWHAT HAPPENED\n%s\n", known);
        fprintf(f, "\nDisplay   %ux%u %s, last device Reset 0x%08lX (%ld resets), DEFAULT-pool objects alive %d\n",
                g_bbW, g_bbH, g_windowed ? "windowed" : "exclusive fullscreen", (long)g_lastResetHr,
                (long)g_resetCount, ResTrack_LiveCount());
        MemStats m;
        MemWatch_Sample(m);
        fprintf(f, "Memory    %lu MB of 2048 MB address space in use (%lu committed), largest free block %lu MB;"
                   " peak %lu MB, smallest largest-free %lu MB%s\n",
                m.usedMB, m.committedMB, m.largestFreeMB, g_mem.peakMB > m.usedMB ? g_mem.peakMB : m.usedMB,
                g_mem.samples ? g_mem.minLargestFreeMB : m.largestFreeMB,
                m.largestFreeMB < 128 ? "  << address space nearly exhausted" : "");
        fprintf(f, "\nRegisters\n  EAX %08lX EBX %08lX ECX %08lX EDX %08lX\n  ESI %08lX EDI %08lX EBP %08lX ESP %08lX EIP %08lX\n",
                c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp, c->Eip);
        // Stack scan: values that point into code, newest first (heuristic, may include stale data).
        fprintf(f, "\nStack (code addresses found on the stack, newest first)\n");
        int found = 0;
        for (uintptr_t* p = (uintptr_t*)c->Esp; found < 40 && (uintptr_t)p < c->Esp + 16384; p++) {
            MEMORY_BASIC_INFORMATION mbi;
            if (!VirtualQuery(p, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT) break;
            uintptr_t v = *p;
            if (IsCode(v)) {
                char mo[160];
                ModOffset(v, mo, sizeof mo);
                fprintf(f, "  [esp+%04X] %08X  %s\n", (unsigned)((uintptr_t)p - c->Esp), (unsigned)v, mo);
                found++;
            }
        }
        {
            static char miss[8][200];
            double mt[8];
            int nm = FileHooks_RecentMisses(miss, mt, 8);
            if (nm) {
                fprintf(f, "\nFiles the game could not open (newest first; a missing file is a common cause of a crash while loading)\n");
                for (int i = 0; i < nm; i++) fprintf(f, "  +%.1f s  %s\n", mt[i], miss[i]);
            }
        }
        fprintf(f, "\nLast log lines\n");
        static std::string lines[200];
        int n = LogSnapshot(lines, 120);
        for (int i = 0; i < n; i++) fprintf(f, "  %s\n", lines[i].c_str());
        fclose(f);
    }

    bool dumped = false;
    if (g_cfg.crashDump) {
        wchar_t sys[MAX_PATH];
        GetSystemDirectoryW(sys, MAX_PATH);
        wcscat_s(sys, L"\\dbghelp.dll");
        if (HMODULE dh = LoadLibraryW(sys)) {
            typedef BOOL(WINAPI* MDW_t)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                                        PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
            auto mdw = (MDW_t)GetProcAddress(dh, "MiniDumpWriteDump");
            HANDLE hf = CreateFileW(dmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
            if (mdw && hf != INVALID_HANDLE_VALUE) {
                MINIDUMP_EXCEPTION_INFORMATION mei = { GetCurrentThreadId(), ep, FALSE };
                dumped = mdw(GetCurrentProcess(), GetCurrentProcessId(), hf,
                             (MINIDUMP_TYPE)(MiniDumpWithIndirectlyReferencedMemory | MiniDumpScanMemory),
                             &mei, nullptr, nullptr) != FALSE;
            }
            if (hf != INVALID_HANDLE_VALUE) CloseHandle(hf);
        }
    }
    Log("CRASH: report %ls%s", txt.c_str(), dumped ? " (+ minidump)" : "");

    if (g_cfg.crashMessage) {
        wchar_t msg[2048];
        wchar_t kw[600] = L"";
        if (known) MultiByteToWideChar(CP_ACP, 0, known, -1, kw, 600);
        wchar_t ww[160];
        MultiByteToWideChar(CP_ACP, 0, where, -1, ww, 160);
        swprintf(msg, 2048, L"The game crashed (%hs at %s).\n\n%s%sA report was saved to:\n%s\n\nPlease attach it, and Engine\\cocfix.log, to a bug report (Settings > Report a bug).",
                 CodeName(code), ww, kw, known ? L"\n\n" : L"", txt.c_str());
        MessageBoxW(nullptr, msg, L"Call of Cthulhu - CoCFix", MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
    }
    return EXCEPTION_EXECUTE_HANDLER;   // end the process without the WER dialog
}

/** @brief Hook: keeps CrashFilter installed and records the game's filter instead. */
static LPTOP_LEVEL_EXCEPTION_FILTER WINAPI hk_SetUEF(LPTOP_LEVEL_EXCEPTION_FILTER filter)
{
    // Remember the game's filter and report the previous one as if it had been set.
    LPTOP_LEVEL_EXCEPTION_FILTER prev = s_gameFilter;
    if (filter != &CrashFilter) s_gameFilter = filter;
    return prev;
}

/** @brief Installs the crash filter if [Crash] Handler is on. */
void Crash_Install()
{
    if (!g_cfg.crashHandler) return;
    SetUnhandledExceptionFilter(&CrashFilter);
    bool ok = IATHook(GetModuleHandleW(nullptr), "kernel32.dll", "SetUnhandledExceptionFilter",
                      (void*)&hk_SetUEF, (void**)&o_SetUEF);
    Log("crash: handler installed (game filter hook %s)", ok ? "ok" : "not found");
}

/**
 * @brief Applies [Crash] SingleCore: pins the process to one core, or restores the original mask.
 *
 * Mirrors the community workaround of starting the game with "start /affinity 1". The game does
 * not set affinity itself (it times frames with QPC and uses rdtsc only to seed a random
 * generator), so pinning only serialises its worker threads. The second allowed core is chosen
 * when there is one, because core 0 services most interrupts.
 */
void Stability_ApplyAffinity()
{
    static DWORD_PTR s_orig = 0;
    DWORD_PTR proc = 0, sys = 0;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &proc, &sys)) return;
    if (!s_orig) s_orig = proc;
    DWORD_PTR want = s_orig;
    if (g_cfg.singleCore) {
        DWORD_PTR first = s_orig & (~s_orig + 1);           // lowest allowed core
        DWORD_PTR rest = s_orig & ~first;
        want = rest ? (rest & (~rest + 1)) : first;         // prefer the next one
    }
    if (want == proc) return;
    BOOL ok = SetProcessAffinityMask(GetCurrentProcess(), want);
    Log("stability: CPU affinity 0x%IX -> 0x%IX (%s)%s", proc, want, g_cfg.singleCore ? "one core" : "all cores",
        ok ? "" : " FAILED");
}
