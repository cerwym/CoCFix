#include "test.h"
#include "features/lighting/bytecode_transforms.h"
using namespace lighting;

static size_t Diff(const std::vector<DWORD>& a, const std::vector<DWORD>& b)
{
    size_t n = 0;
    for (size_t i = 0; i < a.size() && i < b.size(); i++) n += a[i] != b[i];
    return n;
}

static void ExpectVLight(const wchar_t* file, size_t at, DWORD src)
{
    auto t = ReadTokens(ShadersDir() + file);
    auto orig = t;
    const Transform* tr = FindTransform("vlight_normalize");
    CHECK(tr != nullptr);
    if (!tr) return;
    std::string log;
    CHECK(tr->apply(t, log));
    CHECK_EQ(t.size(), orig.size());
    CHECK_EQ(t[at + 2], src);
    CHECK_EQ(t[at + 3], src);
    CHECK_EQ(Diff(t, orig), (size_t)2);
    CHECK(!log.empty());
}

TEST(VLight_PN_reads_c5_y)            { NEEDS_GAME(); ExpectVLight(L"Movable_VertexLight_PN.vso", 484, 0xA0550005); }
TEST(VLight_PNC_reads_c5_z)           { NEEDS_GAME(); ExpectVLight(L"Movable_VertexLight_PNC.vso", 501, 0xA0AA0005); }
TEST(VLight_PN_Morphed_0tc_reads_c4_y){ NEEDS_GAME(); ExpectVLight(L"Movable_VertexLight_PN_Morphed_0tc.vso", 437, 0xA0550004); }

TEST(VLight_applies_to_all_twelve)
{ NEEDS_GAME();
    const wchar_t* names[] = { L"PN", L"PNC", L"PNC_0tc", L"PNC_1tc", L"PNC_Morphed", L"PNC_Morphed_0tc",
                               L"PNC_Morphed_1tc", L"PN_0tc", L"PN_1tc", L"PN_Morphed", L"PN_Morphed_0tc", L"PN_Morphed_1tc" };
    const Transform* tr = FindTransform("vlight_normalize");
    for (auto n : names) {
        auto t = ReadTokens(ShadersDir() + L"Movable_VertexLight_" + n + L".vso");
        std::string log;
        CHECK(!t.empty());
        CHECK(tr && tr->apply(t, log));
    }
}

TEST(VLight_applies_only_to_movable_vertex_light_vs)
{
    const Transform* tr = FindTransform("vlight_normalize");
    CHECK(tr && tr->applies(Stage::Vertex, "Movable_VertexLight_PN"));
    CHECK(tr && !tr->applies(Stage::Vertex, "Movable_VertexLight"));
    CHECK(tr && !tr->applies(Stage::Pixel, "Movable_VertexLight_PN"));
    CHECK(tr && !tr->applies(Stage::Vertex, "Font"));
}

TEST(VLight_leaves_other_shaders_alone)
{ NEEDS_GAME();
    auto t = ReadTokens(ShadersDir() + L"Font.vso");
    auto orig = t;
    std::string log;
    CHECK(!FindTransform("vlight_normalize")->apply(t, log));
    CHECK(t == orig);
    CHECK(!log.empty());
}

TEST(VLight_needs_a_zero_def_component)
{
    // vs_1_1; def c5, 1, 1, 1, 1; dp3 r2.x, c11, c11; end
    std::vector<DWORD> t = { 0xFFFE0101, 0x00000051, 0xA00F0005, 0x3F800000, 0x3F800000, 0x3F800000, 0x3F800000,
                             0x00000008, 0x80010002, 0xA0E4000B, 0xA0E4000B, 0x0000FFFF };
    auto orig = t;
    std::string log;
    CHECK(!FindTransform("vlight_normalize")->apply(t, log));
    CHECK(t == orig);
    t[4] = 0;                                        // def c5, 1, 0, 1, 1
    CHECK(FindTransform("vlight_normalize")->apply(t, log));
    CHECK_EQ(t[9], (DWORD)0xA0550005);
    CHECK_EQ(t[10], (DWORD)0xA0550005);
}

TEST(FindTransform_unknown_is_null) { CHECK(FindTransform("nope") == nullptr); }
