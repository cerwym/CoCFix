/**
 * @file shader_registry.h
 * @brief Owner of the device's shader create and bind vtable slots.
 *
 * Names each game shader after the SHADERS\ file it was read from (DBUG path as fallback) and
 * binds a replacement in its place when one is set.
 */
#pragma once
#include "features/lighting/shader_types.h"
#include <d3d9.h>
#include <cstdint>
#include <string>
#include <vector>

namespace lighting {
/** @brief A shader created by the game. */
struct GameShader { std::string name; Stage stage = Stage::Pixel; void* object = nullptr; std::vector<DWORD> bytecode; };
/** @brief Called on shader binds; @p info is null if the shader is unnamed or unknown. */
using BindObserver = void(*)(Stage, void* gameObject, const GameShader* info);
/** @brief Singleton shader registry. */
class ShaderRegistry {
public:
    static ShaderRegistry& Get();
    void Install(IDirect3DDevice9* dev);                      // vtable 91/92 (VS), 106/107 (PS)
    static void NoteFileOpened(const char* path);             // CreateFile hooks
    const GameShader* Find(Stage, const std::string& name) const;   // latest object of that name; pointer stays valid
    const GameShader* Lookup(void* gameObject) const;
    std::vector<GameShaderRef> Names() const;                 // named shaders, sorted, unique
    HRESULT CreateOwn(Stage, const DWORD* bytecode, IUnknown** out);   // not named, never swapped
    void SetReplacement(Stage, const std::string& name, IUnknown* replacement);   // AddRef'd; nullptr removes
    bool HasReplacement(Stage, const std::string& name) const;
    void RetainOnly(const std::vector<GameShaderRef>& keep);  // remove every other replacement
    void ClearReplacements();
    size_t ReplacementCount() const;
    void AddBindObserver(BindObserver);                       // during device creation only
    struct Stats { uint32_t named = 0, unnamed = 0, swapsThisFrame = 0, swapsLastFrame = 0; uint64_t swapsTotal = 0; };
    Stats GetStats() const;
    void FrameEnd();                                          // from Present: stats, deferred releases
    void LogNames() const;
    void ProbeVertexConstants(const std::string& namePrefix); // log c11 and c88..c94 once, after a draw with that VS
};
}
