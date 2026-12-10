/**
 * @file shader_compiler.cpp
 * @brief Wrapper over d3dx9_28.dll shader assembly, compilation and disassembly.
 */
#include "platform/common.h"
#include "features/lighting/shader_compiler.h"
#include <cstdio>

namespace lighting {
namespace {
/** @brief D3DXMACRO. */
struct XMacro { const char* name; const char* def; };
/** @brief ID3DXBuffer. */
struct IBuf : IUnknown {
    virtual void* STDMETHODCALLTYPE GetBufferPointer() = 0;
    virtual DWORD STDMETHODCALLTYPE GetBufferSize() = 0;
};
typedef HRESULT(WINAPI* Assemble_t)(const char*, UINT, const XMacro*, void*, DWORD, IBuf**, IBuf**);
typedef HRESULT(WINAPI* Compile_t)(const char*, UINT, const XMacro*, void*, const char*, const char*, DWORD,
                                   IBuf**, IBuf**, IUnknown**);
typedef HRESULT(WINAPI* Disasm_t)(const DWORD*, BOOL, const char*, IBuf**);

/** @brief Macro list with the null terminator D3DX expects. */
std::vector<XMacro> ToX(const std::vector<Macro>& m)
{
    std::vector<XMacro> x;
    for (auto& a : m) x.push_back({ a.name.c_str(), a.value.c_str() });
    x.push_back({ nullptr, nullptr });
    return x;
}

/** @brief Copies a buffer to a string and releases it. */
std::string TakeText(IBuf* b)
{
    if (!b) return "";
    std::string s((const char*)b->GetBufferPointer(), b->GetBufferSize());
    while (!s.empty() && s.back() == '\0') s.pop_back();
    b->Release();
    return s;
}

/** @brief Builds a CompileResult from the D3DX outputs and releases the buffers. */
CompileResult Finish(HRESULT hr, IBuf* code, IBuf* errs)
{
    CompileResult r;
    r.log = TakeText(errs);
    if (SUCCEEDED(hr) && code) {
        const DWORD* p = (const DWORD*)code->GetBufferPointer();
        r.bytecode.assign(p, p + code->GetBufferSize() / 4);
        r.ok = !r.bytecode.empty();
    } else if (r.log.empty()) {
        char b[64];
        snprintf(b, sizeof b, "failed, HRESULT 0x%08lX", (unsigned long)hr);
        r.log = b;
    }
    if (code) code->Release();
    return r;
}

CompileResult Unavailable() { CompileResult r; r.log = "shader compiler unavailable (Engine\\d3dx9_28.dll)"; return r; }
}  // namespace

ShaderCompiler& ShaderCompiler::Get() { static ShaderCompiler c; return c; }

/** @brief Loads the DLL and resolves its exports; true when all are available. */
bool ShaderCompiler::Load(const std::wstring& path)
{
    if (Available()) return true;
    HMODULE m = LoadLibraryW(path.c_str());
    if (!m) { Log("lighting: cannot load %ls (error %lu)", path.c_str(), GetLastError()); return false; }
    m_dll = m;
    m_assemble = (void*)GetProcAddress(m, "D3DXAssembleShader");
    m_compile = (void*)GetProcAddress(m, "D3DXCompileShader");
    m_disasm = (void*)GetProcAddress(m, "D3DXDisassembleShader");
    if (!Available()) Log("lighting: %ls lacks a D3DX shader export", path.c_str());
    return Available();
}

bool ShaderCompiler::Available() const { return m_dll && m_assemble && m_compile && m_disasm; }

CompileResult ShaderCompiler::Assemble(const std::string& src, const std::vector<Macro>& macros)
{
    if (!Available()) return Unavailable();
    auto x = ToX(macros);
    IBuf *code = nullptr, *errs = nullptr;
    HRESULT hr = ((Assemble_t)m_assemble)(src.data(), (UINT)src.size(), x.data(), nullptr, 0, &code, &errs);
    return Finish(hr, code, errs);
}

CompileResult ShaderCompiler::Compile(const std::string& src, const char* entry, const char* profile,
                                      const std::vector<Macro>& macros)
{
    if (!Available()) return Unavailable();
    auto x = ToX(macros);
    IBuf *code = nullptr, *errs = nullptr;
    IUnknown* table = nullptr;
    HRESULT hr = ((Compile_t)m_compile)(src.data(), (UINT)src.size(), x.data(), nullptr, entry, profile, 0,
                                        &code, &errs, &table);
    if (table) table->Release();
    return Finish(hr, code, errs);
}

std::string ShaderCompiler::Disassemble(const std::vector<DWORD>& bytecode)
{
    if (!Available() || bytecode.empty()) return "";
    IBuf* out = nullptr;
    if (FAILED(((Disasm_t)m_disasm)(bytecode.data(), FALSE, nullptr, &out))) return "";
    return TakeText(out);
}

}  // namespace lighting
