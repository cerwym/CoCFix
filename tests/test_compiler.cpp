#include "test.h"
#include "features/lighting/shader_compiler.h"
using namespace lighting;

static std::wstring D3dx() { return GameRoot() + L"Engine\\d3dx9_28.dll"; }

TEST(Compiler_missing_dll_is_unavailable)
{
    ShaderCompiler c;
    CHECK(!c.Load(L"C:\\nonexistent\\d3dx9_28.dll"));
    CHECK(!c.Available());
    CompileResult r = c.Assemble("ps_1_1\nmov r0, v0\n", {});
    CHECK(!r.ok);
    CHECK(r.log.find("unavailable") != std::string::npos);
    CHECK_EQ(c.Disassemble({ 0xFFFF0101, 0x0000FFFF }), std::string(""));
}

TEST(Compiler_loads_game_d3dx)
{ NEEDS_GAME();
    ShaderCompiler c;
    CHECK(c.Load(D3dx()));
    CHECK(c.Available());
    CHECK(c.Load(D3dx()));   // idempotent
}

TEST(Compiler_assembles_ps_1_1)
{ NEEDS_GAME();
    ShaderCompiler c; c.Load(D3dx());
    CompileResult r = c.Assemble("ps_1_1\ntex t0\nmov r0, t0\n", {});
    CHECK(r.ok);
    CHECK(!r.bytecode.empty() && r.bytecode.front() == 0xFFFF0101);
    CHECK(!r.bytecode.empty() && r.bytecode.back() == 0x0000FFFF);
}

TEST(Compiler_reports_asm_errors)
{ NEEDS_GAME();
    ShaderCompiler c; c.Load(D3dx());
    CompileResult r = c.Assemble("ps_1_1\nbogus r0\n", {});
    CHECK(!r.ok);
    CHECK(r.bytecode.empty());
    CHECK(!r.log.empty());
}

TEST(Compiler_macros_reach_the_preprocessor)
{ NEEDS_GAME();
    ShaderCompiler c; c.Load(D3dx());
    const char* src = "ps_1_1\n#if PICK\nmov r0, c1\n#else\nmov r0, c0\n#endif\n";
    CompileResult a = c.Assemble(src, { { "PICK", "1" } });
    CompileResult b = c.Assemble(src, { { "PICK", "0" } });
    CHECK(a.ok && b.ok);
    CHECK(a.bytecode != b.bytecode);
}

TEST(Compiler_compiles_hlsl_ps_2_0)
{ NEEDS_GAME();
    ShaderCompiler c; c.Load(D3dx());
    CompileResult r = c.Compile("float4 k : register(c0);\nfloat4 main() : COLOR { return k; }\n", "main", "ps_2_0", {});
    CHECK(r.ok);
    CHECK(!r.bytecode.empty() && r.bytecode.front() == 0xFFFF0200);
    CompileResult bad = c.Compile("float4 main() : COLOR { return nope; }\n", "main", "ps_2_0", {});
    CHECK(!bad.ok);
    CHECK(!bad.log.empty());
}

TEST(Compiler_disassembles)
{ NEEDS_GAME();
    ShaderCompiler c; c.Load(D3dx());
    CompileResult r = c.Assemble("ps_1_1\ntex t0\nmov r0, t0\n", {});
    std::string d = c.Disassemble(r.bytecode);
    CHECK(d.find("ps_1_1") != std::string::npos);
    CHECK(d.find("tex t0") != std::string::npos);
}
