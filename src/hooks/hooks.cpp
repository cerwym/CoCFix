/**
 * @file hooks.cpp
 * @brief Low-level patch helpers: byte checks, memory writes, vtable and IAT hooks, 5-byte JMP detours.
 */
#include "platform/common.h"
#include <map>
#include <cstring>

/** @brief True if `n` bytes at `addr` are committed and equal `expect`. */
bool CheckBytes(uintptr_t addr, const uint8_t* expect, size_t n)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((void*)addr, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT) return false;
    return memcmp((void*)addr, expect, n) == 0;
}

/** @brief Writes `n` bytes to code or data, handling page protection and the instruction cache. */
bool WriteBytes(uintptr_t addr, const void* data, size_t n)
{
    DWORD old;
    if (!VirtualProtect((void*)addr, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy((void*)addr, data, n);
    VirtualProtect((void*)addr, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)addr, n);
    return true;
}

/// The original entry of every vtable slot hooked, so code that must bypass the other hooks
/// (the brightness pass) can call the real method.
static std::map<std::pair<void**, int>, void*> s_firstOriginal;

/** @brief The unhooked entry of a vtable slot. */
void* VTableOriginal(void** vtbl, int slot)
{
    auto it = s_firstOriginal.find({ vtbl, slot });
    return it != s_firstOriginal.end() ? it->second : vtbl[slot];
}

/**
 * @brief Replaces a vtable slot. Parameters are documented in common.h.
 */
bool VTableHook(void** vtbl, int slot, void* hook, void** orig)
{
    if (vtbl[slot] == hook) return true;          // already installed
    s_firstOriginal.emplace(std::make_pair(vtbl, slot), vtbl[slot]);
    if (orig) *orig = vtbl[slot];
    return WriteBytes((uintptr_t)&vtbl[slot], &hook, sizeof hook);
}

/**
 * @brief Replaces an import table entry of `mod` for `dll`!`func`. Parameters are documented in common.h.
 */
bool IATHook(HMODULE mod, const char* dll, const char* func, void* hook, void** orig)
{
    auto base = (uint8_t*)mod;
    auto dos = (IMAGE_DOS_HEADER*)base;
    auto nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;
    for (auto imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imp->Name; imp++) {
        if (_stricmp((char*)(base + imp->Name), dll) != 0) continue;
        auto names = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk
                                                                         : imp->FirstThunk));
        auto iat = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; names++, iat++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            auto ibn = (IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData);
            if (strcmp((char*)ibn->Name, func) != 0) continue;
            if (orig) *orig = (void*)iat->u1.Function;
            return WriteBytes((uintptr_t)&iat->u1.Function, &hook, sizeof hook);
        }
    }
    return false;
}

/**
 * @brief Installs a 5-byte JMP detour. Parameters are documented in common.h.
 */
void* Detour(uintptr_t addr, size_t stolen, void* hook)
{
    if (stolen < 5 || stolen > 16) return nullptr;
    auto tramp = (uint8_t*)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE,
                                        PAGE_EXECUTE_READWRITE);
    if (!tramp) return nullptr;
    memcpy(tramp, (void*)addr, stolen);
    tramp[stolen] = 0xE9;
    *(int32_t*)(tramp + stolen + 1) = (int32_t)(addr + stolen - ((uintptr_t)tramp + stolen + 5));

    uint8_t patch[16];
    memset(patch, 0x90, sizeof patch);
    patch[0] = 0xE9;
    *(int32_t*)(patch + 1) = (int32_t)((uintptr_t)hook - (addr + 5));
    if (!WriteBytes(addr, patch, stolen)) { VirtualFree(tramp, 0, MEM_RELEASE); return nullptr; }
    return tramp;
}
