/**
 * @file padscan.h
 * @brief Rate limit for scanning the XInput slots.
 */
#pragma once
#include <windows.h>

/** @brief Allows one scan every 500 ms, at any GetTickCount() value. */
struct PadScan {
    DWORD last = 0;         ///< tick of the previous scan
    bool  scanned = false;  ///< false until the first scan

    bool Due(DWORD now)
    {
        if (scanned && now - last < 500) return false;   // unsigned difference: safe across the wrap
        scanned = true;
        last = now;
        return true;
    }
};
