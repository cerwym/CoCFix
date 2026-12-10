#include "test.h"
#include "features/lighting/build_plan.h"
using namespace lighting;

static std::vector<GameShaderRef> GameNames()
{
    std::vector<GameShaderRef> g;
    for (const char* n : { "BackgroundDiffuseLmap", "BackgroundDiffuseLmapDetail", "SkinningBump_0", "SkinningBump_0_Damage",
                           "SkinningBumpSpec_16", "SkinningBumpSpec_16_Damage", "SkinningBumpSpec_16_Glow", "Skinning_0" })
        g.push_back({ Stage::Pixel, n });
    for (const char* n : { "Font", "Skinning_0", "Movable_VertexLight", "Movable_VertexLight_PN", "Movable_VertexLight_PNC",
                           "Movable_VertexLight_PNC_0tc", "Movable_VertexLight_PNC_1tc", "Movable_VertexLight_PNC_Morphed",
                           "Movable_VertexLight_PNC_Morphed_0tc", "Movable_VertexLight_PNC_Morphed_1tc", "Movable_VertexLight_PN_0tc",
                           "Movable_VertexLight_PN_1tc", "Movable_VertexLight_PN_Morphed", "Movable_VertexLight_PN_Morphed_0tc",
                           "Movable_VertexLight_PN_Morphed_1tc" })
        g.push_back({ Stage::Vertex, n });
    return g;
}

static std::string MacroValue(const std::vector<Macro>& m, const char* n)
{
    for (auto& x : m) if (x.name == n) return x.value;
    return "(missing)";
}

static const BuildItem* Item(const Plan& p, const char* n)
{
    for (auto& i : p.items) if (i.shader == n) return &i;
    return nullptr;
}

static size_t Count(const Plan& p, bool fromSource)
{
    size_t n = 0;
    for (auto& i : p.items) n += i.fromSource == fromSource;
    return n;
}

TEST(Plan_xbox_builds_6_sources_and_12_transforms)
{
    Plan p = PlanBuilds(BuiltInXbox(), GameNames());
    CHECK_EQ(Count(p, true), (size_t)6);
    CHECK_EQ(Count(p, false), (size_t)12);
    CHECK(p.missing.empty());
    CHECK(!Item(p, "Movable_VertexLight"));
    CHECK(!Item(p, "SkinningBumpSpec_16_Glow"));
}

TEST(Plan_pc_is_empty)
{
    Plan p = PlanBuilds(BuiltInPc(), GameNames());
    CHECK(p.items.empty());
    CHECK(p.missing.empty());
}

TEST(Plan_per_shader_macros)
{
    Plan p = PlanBuilds(BuiltInXbox(), GameNames());
    const BuildItem* a = Item(p, "SkinningBumpSpec_16_Damage");
    const BuildItem* b = Item(p, "SkinningBump_0");
    const BuildItem* l = Item(p, "BackgroundDiffuseLmap");
    CHECK(a && MacroValue(a->macros, "HAS_SPEC") == "1" && MacroValue(a->macros, "HAS_DAMAGE") == "1");
    CHECK(b && MacroValue(b->macros, "HAS_SPEC") == "0" && MacroValue(b->macros, "HAS_DAMAGE") == "0");
    CHECK(a && a->hlsl && a->entry == "main" && a->profile == "ps_2_0" && a->stage == Stage::Pixel);
    CHECK(l && !l->hlsl && MacroValue(l->macros, "RAMP") == "0.97");
}

TEST(Plan_reports_missing_shaders)
{
    auto g = GameNames();
    g.erase(g.begin() + 3);   // SkinningBump_0_Damage
    Plan p = PlanBuilds(BuiltInXbox(), g);
    CHECK(p.missing == std::vector<std::string>({ "SkinningBump_0_Damage" }));
    CHECK(!Item(p, "SkinningBump_0_Damage"));
}

TEST(Plan_source_beats_transform)
{
    Profile x = CloneProfile(BuiltInXbox(), "T");
    x.sources.push_back({ "Movable_VertexLight_PN", "Movable_VertexLight_PN.vsh", "vs_1_1\n" });
    Plan p = PlanBuilds(x, GameNames());
    const BuildItem* i = Item(p, "Movable_VertexLight_PN");
    CHECK(i && i->fromSource && i->stage == Stage::Vertex && !i->hlsl);
    CHECK_EQ(Count(p, false), (size_t)11);
}

TEST(Plan_disabled_transform)
{
    Profile x = CloneProfile(BuiltInXbox(), "T");
    x.SetTransform("vlight_normalize", false);
    CHECK_EQ(Count(PlanBuilds(x, GameNames()), false), (size_t)0);
}

TEST(Plan_dedupes_game_names)
{
    auto g = GameNames();
    auto twice = g;
    twice.insert(twice.end(), g.begin(), g.end());
    Plan p = PlanBuilds(BuiltInXbox(), twice);
    CHECK_EQ(p.items.size(), (size_t)18);
}

TEST(Plan_stage_of_sources)
{
    CHECK(SourceStage({ "X", "X.psh", "" }) == Stage::Pixel);
    CHECK(SourceStage({ "X", "X.vsh", "" }) == Stage::Vertex);
    CHECK(SourceStage({ "X", "X.hlsl", "// entry: main  profile: vs_2_0\n" }) == Stage::Vertex);
    CHECK(SourceStage({ "X", "X.HLSL", "float4 main() : COLOR { return 0; }" }) == Stage::Pixel);
}

TEST(ParseHlslHeader_reads_entry_and_profile)
{
    std::string e = "main", pr = "ps_2_0";
    ParseHlslHeader("// entry: ps_main  profile: ps_2_a\nfloat4 x;", e, pr);
    CHECK_EQ(e, std::string("ps_main"));
    CHECK_EQ(pr, std::string("ps_2_a"));
    std::string e2 = "main", p2 = "ps_2_0";
    ParseHlslHeader("float4 main() : COLOR { return 0; }", e2, p2);
    CHECK_EQ(e2, std::string("main"));
    CHECK_EQ(p2, std::string("ps_2_0"));
}
