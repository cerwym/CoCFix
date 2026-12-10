/**
 * @file filehooks.cpp
 * @brief File I/O hooks on the game's import table.
 *
 * Data-file patches: DCoTEPatch's script (.bat) and shader (.pso/.vso) edits are applied to the
 * bytes as the game reads them, so no game file is modified on disk. Startup trace
 * ([Dev] StartupTrace=1): timestamps of file opens, DLL loads, COM objects and long waits
 * during the first minute. ReadFile time is also accumulated for frame-pacing statistics.
 */
#include "platform/common.h"
#include "features/lighting/shader_registry.h"
#include <cstdio>
#include <unordered_map>
#include <objbase.h>

/** @brief One byte edit: at `off`, `orig` becomes `now`. */
struct FileByte { uint32_t off; uint8_t orig, now; };
/** @brief The edits of one option for one file; `size` is the expected file size. */
struct FileEdit { const char* option; const char* file; uint32_t size; const FileByte* bytes; int n; };
#include "generated/filepatch_data.inc"

static constexpr int kEdits = (int)(sizeof kFileEdits / sizeof kFileEdits[0]);
static FilePatchStat s_stat[kEdits];   ///< per edit set counters

double g_firstPresentAt = 0;
static LARGE_INTEGER s_qpf, s_t0;   ///< counter frequency and start

/** @brief Seconds since FileHooks_Install(); 0 before that. */
double Uptime()
{
    if (!s_qpf.QuadPart) return 0;
    LARGE_INTEGER n;
    QueryPerformanceCounter(&n);
    return double(n.QuadPart - s_t0.QuadPart) / double(s_qpf.QuadPart);
}

/** @brief True if the named config option is enabled. */
static bool OptionOn(const char* o)
{
    const Config& c = g_cfg;
    if (!strcmp(o, "BlueLightScript"))  return c.blueLightScript;
    if (!strcmp(o, "BlueLightShader"))  return c.blueLightShader;
    if (!strcmp(o, "SkyboxShader"))     return c.skyboxShader;
    if (!strcmp(o, "ExtendedEndMovie")) return c.extendedEndMovie;
    if (!strcmp(o, "GiveAllWeapons"))   return c.giveAllWeapons;
    if (!strcmp(o, "UnlockDifficulty")) return c.unlockDifficulty;
    if (!strcmp(o, "UnlockCinematics")) return c.unlockCinematics;
    if (!strcmp(o, "DoubleEscapeTime")) return c.doubleEscapeTime;
    return false;
}

/** @brief Returns the per edit set counters and their number. */
int FileHooks_GetStats(const FilePatchStat** out) { *out = s_stat; return kEdits; }

static int s_traceLines = 0;   ///< startup trace lines written (capped at 1500)
/** @brief True while the startup trace is on: first 90 s, limited line count. */
static bool Tracing() { return g_cfg.startupTrace && s_traceLines < 1500 && Uptime() < 90.0; }
#define TRACE(...) do { if (Tracing()) { s_traceLines++; Log(__VA_ARGS__); } } while (0)

/** @brief Edit sets that apply to an open file (indices into kFileEdits). */
struct Open { int edits[8]; int n; };
static SRWLOCK s_lock = SRWLOCK_INIT;                  ///< guards s_open
static std::unordered_map<HANDLE, Open> s_open;        ///< files being read that have edits

/** @brief Case-insensitive suffix test that must start at a path component boundary. */
static bool EndsWithI(const std::string& s, const char* suffix)
{
    size_t n = strlen(suffix);
    return s.size() >= n && _stricmp(s.c_str() + s.size() - n, suffix) == 0 &&
           (s.size() == n || s[s.size() - n - 1] == '\\');
}

/** @brief Registers an opened file if an enabled edit set matches it and its size is as expected. */
static void OnOpened(HANDLE h, const char* path)
{
    std::string p(path);
    for (auto& ch : p) if (ch == '/') ch = '\\';
    Open o = {};
    for (int i = 0; i < kEdits; i++) {
        // Match on the last two path parts (Scripts\x.bat, SHADERS\x.pso).
        const char* f = kFileEdits[i].file;
        const char* tail = strrchr(f, '\\');
        const char* tail2 = tail;
        while (tail2 > f && tail2[-1] != '\\') tail2--;
        if (!EndsWithI(p, tail2)) continue;
        s_stat[i].opened++;
        if (!OptionOn(kFileEdits[i].option)) continue;
        DWORD size = GetFileSize(h, nullptr);
        if (size != kFileEdits[i].size) {
            s_stat[i].mismatch++;
            Log("filepatch: %s skipped for %s (size %lu, expected %u)", kFileEdits[i].option, path, size, kFileEdits[i].size);
            continue;
        }
        if (o.n < 8) o.edits[o.n++] = i;
    }
    if (o.n) {
        AcquireSRWLockExclusive(&s_lock);
        s_open[h] = o;
        ReleaseSRWLockExclusive(&s_lock);
    }
}

typedef HANDLE(WINAPI* CreateFileA_t)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef HANDLE(WINAPI* CreateFileW_t)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
volatile LONG64 g_ioTicks = 0;   ///< performance counter ticks spent in ReadFile

typedef BOOL(WINAPI* ReadFile_t)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL(WINAPI* CloseHandle_t)(HANDLE);
typedef HMODULE(WINAPI* LoadLibraryA_t)(LPCSTR);
typedef void(WINAPI* Sleep_t)(DWORD);
typedef DWORD(WINAPI* WaitSO_t)(HANDLE, DWORD);
typedef HRESULT(WINAPI* CoCreate_t)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);

static CreateFileA_t  o_CreateFileA;
static CreateFileW_t  o_CreateFileW;
static ReadFile_t     o_ReadFile;
static CloseHandle_t  o_CloseHandle;
static LoadLibraryA_t o_LoadLibraryA;
static Sleep_t        o_Sleep;
static WaitSO_t       o_WaitSO;
static CoCreate_t     o_CoCreate;

/** @brief A file the game failed to open. */
struct MissEntry { double t; char name[200]; };
static MissEntry s_miss[16];          ///< ring of the most recent misses, for the crash report
static volatile LONG s_missN = 0;     ///< misses recorded so far
/** @brief Records a failed open. */
static void NoteMiss(const char* name, double t)
{
    LONG i = InterlockedIncrement(&s_missN) - 1;
    MissEntry& e = s_miss[i & 15];
    e.t = t;
    strncpy_s(e.name, sizeof e.name, name, _TRUNCATE);
}
/** @brief Copies up to `max` recent failed opens, newest first. @return Number copied. */
int FileHooks_RecentMisses(char out[][200], double* times, int max)
{
    LONG n = s_missN;
    int c = 0;
    for (LONG i = n - 1; i >= 0 && i > n - 16 && c < max; i--, c++) {
        const MissEntry& e = s_miss[i & 15];
        strncpy_s(out[c], 200, e.name, _TRUNCATE);
        times[c] = e.t;
    }
    return c;
}

static HANDLE WINAPI hk_CreateFileA(LPCSTR name, DWORD acc, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD fl, HANDLE tmpl)
{
    double t = Uptime();
    HANDLE h = o_CreateFileA(name, acc, share, sa, disp, fl, tmpl);
    if (name && h == INVALID_HANDLE_VALUE && (acc & GENERIC_READ) && disp == OPEN_EXISTING) {
        DWORD le = GetLastError();
        if (le == ERROR_FILE_NOT_FOUND || le == ERROR_PATH_NOT_FOUND) NoteMiss(name, t);
        SetLastError(le);
    }
    if (name) {
        TRACE("trace: +%7.3f open  %s%s (%.1f ms)", t, name, h == INVALID_HANDLE_VALUE ? "  [not found]" : "",
              (Uptime() - t) * 1000.0);
        if (h != INVALID_HANDLE_VALUE && (acc & GENERIC_READ)) OnOpened(h, name);
        if (h != INVALID_HANDLE_VALUE) lighting::ShaderRegistry::NoteFileOpened(name);
    }
    return h;
}

static HANDLE WINAPI hk_CreateFileW(LPCWSTR name, DWORD acc, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD fl, HANDLE tmpl)
{
    double t = Uptime();
    HANDLE h = o_CreateFileW(name, acc, share, sa, disp, fl, tmpl);
    if (name) {
        char a[MAX_PATH * 2];
        WideCharToMultiByte(CP_ACP, 0, name, -1, a, sizeof a, nullptr, nullptr);
        TRACE("trace: +%7.3f openW %s%s", t, a, h == INVALID_HANDLE_VALUE ? "  [not found]" : "");
        if (h != INVALID_HANDLE_VALUE && (acc & GENERIC_READ)) OnOpened(h, a);
        if (h != INVALID_HANDLE_VALUE) lighting::ShaderRegistry::NoteFileOpened(a);
    }
    return h;
}

/** @brief ReadFile with the data-file edits applied to tracked handles. */
static BOOL ReadFileImpl(HANDLE h, LPVOID buf, DWORD n, LPDWORD read, LPOVERLAPPED ov)
{
    Open o = {};
    bool tracked = false;
    if (!s_open.empty()) {
        AcquireSRWLockShared(&s_lock);
        auto it = s_open.find(h);
        if (it != s_open.end()) { o = it->second; tracked = true; }
        ReleaseSRWLockShared(&s_lock);
    }
    if (!tracked || ov) return o_ReadFile(h, buf, n, read, ov);

    DWORD pos = SetFilePointer(h, 0, nullptr, FILE_CURRENT);
    DWORD got = 0;
    BOOL ok = o_ReadFile(h, buf, n, &got, nullptr);
    if (read) *read = got;
    if (!ok || pos == INVALID_SET_FILE_POINTER) return ok;
    for (int k = 0; k < o.n; k++) {
        const FileEdit& e = kFileEdits[o.edits[k]];
        FilePatchStat& st = s_stat[o.edits[k]];
        int patched = 0, already = 0, bad = 0;
        for (int i = 0; i < e.n; i++) {
            uint32_t off = e.bytes[i].off;
            if (off < pos || off >= pos + got) continue;
            uint8_t& b = ((uint8_t*)buf)[off - pos];
            if (b == e.bytes[i].orig) { b = e.bytes[i].now; patched++; }
            else if (b == e.bytes[i].now) already++;
            else bad++;
        }
        if (patched || already || bad) {
            st.patched += patched; st.already += already; st.mismatch += bad;
            Log("filepatch: %-16s %s: %d byte(s) patched%s%s", e.option, e.file, patched,
                already ? ", some already patched on disk" : "", bad ? ", UNEXPECTED BYTES left alone" : "");
        }
    }
    return ok;
}

static BOOL WINAPI hk_CloseHandle(HANDLE h)
{
    if (!s_open.empty()) {
        AcquireSRWLockExclusive(&s_lock);
        s_open.erase(h);
        ReleaseSRWLockExclusive(&s_lock);
    }
    return o_CloseHandle(h);
}

static HMODULE WINAPI hk_LoadLibraryA(LPCSTR name)
{
    double t = Uptime();
    HMODULE m = o_LoadLibraryA(name);
    TRACE("trace: +%7.3f LoadLibrary %s -> %p (%.1f ms)", t, name ? name : "?", (void*)m, (Uptime() - t) * 1000.0);
    return m;
}

static void WINAPI hk_Sleep(DWORD ms)
{
    if (ms >= 50) TRACE("trace: +%7.3f Sleep(%lu) on thread %lu", Uptime(), ms, GetCurrentThreadId());
    o_Sleep(ms);
}

static DWORD WINAPI hk_WaitSO(HANDLE h, DWORD ms)
{
    double t = Uptime();
    DWORD r = o_WaitSO(h, ms);
    double dt = (Uptime() - t) * 1000.0;
    if (dt >= 100.0) TRACE("trace: +%7.3f waited %.0f ms on handle %p (thread %lu)", t, dt, (void*)h, GetCurrentThreadId());
    return r;
}

static HRESULT WINAPI hk_CoCreate(REFCLSID c, LPUNKNOWN outer, DWORD ctx, REFIID iid, LPVOID* out)
{
    double t = Uptime();
    HRESULT hr = o_CoCreate(c, outer, ctx, iid, out);
    wchar_t g[64];
    StringFromGUID2(c, g, 64);
    TRACE("trace: +%7.3f CoCreateInstance %ls -> 0x%08lX (%.1f ms)", t, g, hr, (Uptime() - t) * 1000.0);
    return hr;
}

/** @brief ReadFile hook: adds the call time to g_ioTicks. */
static BOOL WINAPI hk_ReadFile(HANDLE h, LPVOID buf, DWORD n, LPDWORD read, LPOVERLAPPED ov)
{
    LARGE_INTEGER a, b;
    QueryPerformanceCounter(&a);
    const BOOL ok = ReadFileImpl(h, buf, n, read, ov);
    QueryPerformanceCounter(&b);
    InterlockedAdd64(&g_ioTicks, b.QuadPart - a.QuadPart);
    return ok;
}

/** @brief Installs the import table hooks. */
void FileHooks_Install()
{
    QueryPerformanceFrequency(&s_qpf);
    QueryPerformanceCounter(&s_t0);
    HMODULE exe = GetModuleHandleW(nullptr);
    int ok = 0;
    ok += IATHook(exe, "kernel32.dll", "CreateFileA", (void*)&hk_CreateFileA, (void**)&o_CreateFileA);
    ok += IATHook(exe, "kernel32.dll", "CreateFileW", (void*)&hk_CreateFileW, (void**)&o_CreateFileW);
    ok += IATHook(exe, "kernel32.dll", "ReadFile",    (void*)&hk_ReadFile,    (void**)&o_ReadFile);
    ok += IATHook(exe, "kernel32.dll", "CloseHandle", (void*)&hk_CloseHandle, (void**)&o_CloseHandle);
    for (int i = 0; i < kEdits; i++) s_stat[i] = { kFileEdits[i].option, kFileEdits[i].file, 0, 0, 0, 0 };
    if (g_cfg.startupTrace) {
        IATHook(exe, "kernel32.dll", "LoadLibraryA", (void*)&hk_LoadLibraryA, (void**)&o_LoadLibraryA);
        IATHook(exe, "kernel32.dll", "Sleep", (void*)&hk_Sleep, (void**)&o_Sleep);
        IATHook(exe, "kernel32.dll", "WaitForSingleObject", (void*)&hk_WaitSO, (void**)&o_WaitSO);
        IATHook(exe, "ole32.dll", "CoCreateInstance", (void*)&hk_CoCreate, (void**)&o_CoCreate);
        // Process start -> DLL load (SteamStub + loader time).
        FILETIME cr, ex, ke, us, now;
        GetProcessTimes(GetCurrentProcess(), &cr, &ex, &ke, &us);
        GetSystemTimeAsFileTime(&now);
        double since = (double)(((ULARGE_INTEGER&)now).QuadPart - ((ULARGE_INTEGER&)cr).QuadPart) / 1e7;
        Log("trace: startup trace on; process started %.3f s before CoCFix loaded", since);
    }
    Log("filehooks: %d/4 file hooks installed, %d data-file edit sets known", ok, kEdits);
}
