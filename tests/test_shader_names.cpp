#include "test.h"
#include "features/lighting/shader_names.h"
using namespace lighting;

TEST(TokenCount_matches_game_files)
{ NEEDS_GAME();
    for (const wchar_t* f : { L"Font.vso", L"SkinningBump_0.pso", L"Movable_VertexLight_PN.vso" }) {
        auto t = ReadTokens(ShadersDir() + f);
        CHECK(!t.empty());
        CHECK_EQ(TokenCount(t.data(), t.size()), t.size());
    }
}

TEST(TokenCount_without_end_token_is_zero)
{
    DWORD t[] = { 0xFFFF0101, 0x00000001 };
    CHECK_EQ(TokenCount(t, 2), (size_t)0);
    CHECK_EQ(TokenCount(nullptr, 5), (size_t)0);
}

TEST(TokenCount_skips_comments)
{
    // version, comment of 2 dwords that look like end tokens, end token
    DWORD t[] = { 0xFFFE0101, 0x0002FFFE, 0x0000FFFF, 0x0000FFFF, 0x0000FFFF };
    CHECK_EQ(TokenCount(t, 5), (size_t)5);
}

TEST(DebugPathName_reads_dbug_path)
{ NEEDS_GAME();
    auto font = ReadTokens(ShadersDir() + L"Font.vso");
    CHECK_EQ(DebugPathName(font.data(), font.size()), std::string("Font"));
    auto lmap = ReadTokens(ShadersDir() + L"BackgroundDiffuseLmap.pso");
    CHECK_EQ(DebugPathName(lmap.data(), lmap.size()), std::string("BackgroundDiffuseLmap"));
    auto skin = ReadTokens(ShadersDir() + L"SkinningBump_0.pso");   // byte-identical PS have no path
    CHECK_EQ(DebugPathName(skin.data(), skin.size()), std::string(""));
}

TEST(ShaderFileStem_accepts_game_paths)
{
    std::string stem; Stage st = Stage::Pixel;
    CHECK(ShaderFileStem("..\\Resources\\PC\\SHADERS\\Font.vso", stem, st));
    CHECK_EQ(stem, std::string("Font"));
    CHECK(st == Stage::Vertex);
    CHECK(ShaderFileStem("c:/x/shaders/SkinningBump_0.PSO", stem, st));
    CHECK_EQ(stem, std::string("SkinningBump_0"));
    CHECK(st == Stage::Pixel);
    CHECK(!ShaderFileStem("Resources\\PC\\TEXTURES\\a.pso", stem, st));
    CHECK(!ShaderFileStem("SHADERS\\x.txt", stem, st));
    CHECK(!ShaderFileStem("SHADERS\\.pso", stem, st));
    CHECK(!ShaderFileStem(nullptr, stem, st));
}
