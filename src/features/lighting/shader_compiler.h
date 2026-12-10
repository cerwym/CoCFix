/**
 * @file shader_compiler.h
 * @brief Runtime shader assembly and compilation with the game's own d3dx9_28.dll.
 *
 * The DLL is loaded with LoadLibrary, so there is no link dependency and it behaves the same under Proton.
 */
#pragma once
#include "features/lighting/shader_types.h"

namespace lighting {
/** @brief Result of an assemble or compile. */
struct CompileResult { bool ok = false; std::vector<DWORD> bytecode; std::string log; };

/** @brief Wrapper over the d3dx9 assembler, HLSL compiler and disassembler. */
class ShaderCompiler {
public:
    static ShaderCompiler& Get();
    bool Load(const std::wstring& dllPath);
    bool Available() const;
    CompileResult Assemble(const std::string& src, const std::vector<Macro>& macros);
    CompileResult Compile(const std::string& src, const char* entry, const char* profile,
                          const std::vector<Macro>& macros);
    std::string Disassemble(const std::vector<DWORD>& bytecode);
private:
    HMODULE m_dll = nullptr;
    void* m_assemble = nullptr;
    void* m_compile = nullptr;
    void* m_disasm = nullptr;
};
}
