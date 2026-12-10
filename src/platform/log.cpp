/**
 * @file log.cpp
 * @brief Log file (Engine\cocfix.log) plus an in-memory ring of recent lines for the panel.
 */
#include "platform/common.h"
#include <cstdio>
#include <cstdarg>

/// Guards the file and the ring.
static CRITICAL_SECTION s_cs;
static FILE* s_file = nullptr;
/// Number of lines kept in memory.
static constexpr int kRing = 200;
static std::string s_ring[kRing];
static int s_head = 0, s_count = 0;

void LogInit(const std::wstring& path)
{
    InitializeCriticalSection(&s_cs);
    s_file = _wfopen(path.c_str(), L"w");
}

void Log(const char* fmt, ...)
{
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);

    SYSTEMTIME t;
    GetLocalTime(&t);
    char line[1100];
    snprintf(line, sizeof line, "%02d:%02d:%02d.%03d %s", t.wHour, t.wMinute, t.wSecond,
             t.wMilliseconds, msg);

    EnterCriticalSection(&s_cs);
    if (s_file) { fputs(line, s_file); fputc('\n', s_file); fflush(s_file); }
    s_ring[s_head] = line;
    s_head = (s_head + 1) % kRing;
    if (s_count < kRing) s_count++;
    LeaveCriticalSection(&s_cs);
}

int LogSnapshot(std::string* out, int max)
{
    EnterCriticalSection(&s_cs);
    int n = s_count < max ? s_count : max;
    int start = (s_head - n + kRing) % kRing;
    for (int i = 0; i < n; i++) out[i] = s_ring[(start + i) % kRing];
    LeaveCriticalSection(&s_cs);
    return n;
}
