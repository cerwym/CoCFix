/**
 * @file memwatch.cpp
 * @brief Samples the 2 GB address space and logs usage, new peaks and low free-block warnings.
 *
 * CoCMainWin32.exe is not large-address-aware, so the game, Direct3D, the graphics driver and any
 * overlay share 2 GB. When it runs out or is too fragmented for a large allocation, the game
 * rarely checks for failure and crashes elsewhere, often inside the driver. A low-priority thread
 * samples every Config::memWatchMs and logs the start, each new peak 64 MB above the last one
 * logged, and a warning when the largest free block drops below 128 MB. The panel and crash report
 * show the same figures.
 */
#include "platform/common.h"

MemStats g_mem;   ///< last sample; read by the panel, written only by the watch thread
static const DWORD kLimit = 0x80000000u;   ///< end of the 2 GB user address space

/** @brief Walks the address space below kLimit and fills @p m with usage figures in MB. */
void MemWatch_Sample(MemStats& m)
{
    DWORD freeTotal = 0, largest = 0, committed = 0, reserved = 0;
    MEMORY_BASIC_INFORMATION mbi;
    for (uintptr_t p = 0x10000; p < kLimit; ) {
        if (!VirtualQuery((void*)p, &mbi, sizeof mbi)) break;
        DWORD size = (DWORD)mbi.RegionSize;
        if ((uintptr_t)mbi.BaseAddress + size > kLimit) size = (DWORD)(kLimit - (uintptr_t)mbi.BaseAddress);
        if (mbi.State == MEM_FREE) { freeTotal += size; if (size > largest) largest = size; }
        else if (mbi.State == MEM_COMMIT) committed += size;
        else reserved += size;
        p = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    }
    m.usedMB      = (kLimit - 0x10000 - freeTotal) / (1024 * 1024);
    m.committedMB = committed / (1024 * 1024);
    m.reservedMB  = reserved / (1024 * 1024);
    m.largestFreeMB = largest / (1024 * 1024);
}

/** @brief Watch thread: samples, updates g_mem, logs peaks and low-free-block warnings. */
static DWORD WINAPI WatchThread(LPVOID)
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    DWORD loggedPeak = 0;
    bool warned = false;
    for (;;) {
        MemStats m;
        MemWatch_Sample(m);
        m.peakMB = g_mem.peakMB > m.usedMB ? g_mem.peakMB : m.usedMB;
        m.minLargestFreeMB = (g_mem.samples && g_mem.minLargestFreeMB < m.largestFreeMB) ? g_mem.minLargestFreeMB : m.largestFreeMB;
        m.samples = g_mem.samples + 1;
        g_mem = m;
        if (m.samples == 1 || m.usedMB >= loggedPeak + 64) {
            Log("memory: %s %lu MB of 2048 MB address space in use (%lu committed, %lu reserved), largest free block %lu MB",
                m.samples == 1 ? "start:" : "new peak:", m.usedMB, m.committedMB, m.reservedMB, m.largestFreeMB);
            loggedPeak = m.usedMB;
        }
        if (!warned && m.largestFreeMB < 128) {
            Log("memory: WARNING largest free block is %lu MB; large allocations may fail (exe is not large-address-aware)",
                m.largestFreeMB);
            warned = true;
        }
        if (g_cfg.memWatchMs <= 0) return 0;
        Sleep((DWORD)g_cfg.memWatchMs);
    }
}

/** @brief Starts the watch thread. */
void MemWatch_Start()
{
    HANDLE h = CreateThread(nullptr, 64 * 1024, WatchThread, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (h) CloseHandle(h);
}
