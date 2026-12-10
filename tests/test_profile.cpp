#include "test.h"
#include "features/lighting/lighting_profile.h"
#include "features/lighting/shader_compiler.h"
#include <clocale>
using namespace lighting;

static std::string MacroValue(const std::vector<Macro>& m, const char* n)
{
    for (auto& x : m) if (x.name == n) return x.value;
    return "(missing)";
}

TEST(Xbox_profile_defaults)
{
    Profile p = BuiltInXbox();
    CHECK(p.builtIn);
    CHECK_EQ(p.name, std::string("Xbox"));
    CHECK(p.FindParam("RAMP") && p.FindParam("RAMP")->value == 0.97f);
    CHECK(p.FindParam("RAMP_OVERRIDE") && p.FindParam("RAMP_OVERRIDE")->isBool && p.FindParam("RAMP_OVERRIDE")->value == 0);
    CHECK(p.FindParam("OVERBRIGHT") && p.FindParam("OVERBRIGHT")->value == 1.0f);
    CHECK(p.FindParam("SPECULAR") && p.FindParam("SPECULAR")->value == 1.0f);
    CHECK(p.FindParam("SPEC_POWER") && p.FindParam("SPEC_POWER")->value == 16.0f);
    CHECK(p.FindParam("SPEC_STRENGTH") && p.FindParam("SPEC_STRENGTH")->value == 1.0f);
    CHECK(p.FindParam("SIGNED_NDL") && p.FindParam("SIGNED_NDL")->value == 1.0f);
    CHECK(p.HasTransform("vlight_normalize"));
    CHECK_EQ(p.sources.size(), (size_t)6);
    CHECK(p.FindSource("BackgroundDiffuseLmap") && p.FindSource("BackgroundDiffuseLmap")->file == "BackgroundDiffuseLmap.psh");
    CHECK(p.FindSource("SkinningBumpSpec_16") && p.FindSource("SkinningBumpSpec_16")->file == "SkinningBumpSpec_16.hlsl");
    CHECK(!p.FindSource("SkinningBumpSpec_16_Glow"));
    CHECK(!p.FindSource("Skinning_0"));
}

TEST(Pc_profile_replaces_nothing)
{
    Profile p = BuiltInPc();
    CHECK(p.builtIn);
    CHECK_EQ(p.name, std::string("PC"));
    CHECK(p.sources.empty());
    CHECK(p.transforms.empty());
}

TEST(Macros_format_bools_and_floats)
{
    auto m = BuiltInXbox().Macros();
    CHECK_EQ(MacroValue(m, "RAMP"), std::string("0.97"));
    CHECK_EQ(MacroValue(m, "RAMP_OVERRIDE"), std::string("0"));
    CHECK_EQ(MacroValue(m, "SPECULAR"), std::string("1"));
    CHECK_EQ(MacroValue(m, "SPEC_POWER"), std::string("16"));
}

TEST(FormatFloat_is_shortest)
{
    CHECK_EQ(FormatFloat(0.5f), std::string("0.5"));
    CHECK_EQ(FormatFloat(16.0f), std::string("16"));
    CHECK_EQ(FormatFloat(0.97f), std::string("0.97"));
    CHECK_EQ(FormatFloat(-1.0f), std::string("-1"));
}

TEST(FormatFloat_ignores_locale)
{
    setlocale(LC_ALL, "de-DE");
    CHECK_EQ(FormatFloat(0.97f), std::string("0.97"));
    CHECK_EQ(MacroValue(BuiltInXbox().Macros(), "RAMP"), std::string("0.97"));
    setlocale(LC_ALL, "C");
}

TEST(ValidProfileName_rules)
{
    CHECK(ValidProfileName("My Look"));
    CHECK(ValidProfileName("a-b_c1"));
    CHECK(ValidProfileName(std::string(32, 'a')));
    CHECK(!ValidProfileName(std::string(33, 'a')));
    CHECK(!ValidProfileName(""));
    CHECK(!ValidProfileName("PC"));
    CHECK(!ValidProfileName("xbox"));
    CHECK(!ValidProfileName("a/b"));
    CHECK(!ValidProfileName(" lead"));
    CHECK(!ValidProfileName("trail "));
    CHECK(!ValidProfileName("caf\xC3\xA9"));
}

TEST(ValidMacroName_rules)
{
    CHECK(ValidMacroName("MyTint"));
    CHECK(ValidMacroName("_x1"));
    CHECK(!ValidMacroName("1x"));
    CHECK(!ValidMacroName("a b"));
    CHECK(!ValidMacroName(""));
}

TEST(Clone_keeps_contents_and_records_the_base)
{
    Profile x = BuiltInXbox();
    Profile c = CloneProfile(x, "Mine");
    CHECK(!c.builtIn);
    CHECK_EQ(c.name, std::string("Mine"));
    CHECK_EQ(c.basedOn, std::string("Xbox"));
    CHECK(c.sources == x.sources);
    Profile c2 = CloneProfile(c, "Mine2");
    CHECK_EQ(c2.basedOn, std::string("Xbox"));
    CHECK_EQ(CloneProfile(BuiltInPc(), "P").basedOn, std::string("PC"));
}

TEST(SetTransform_adds_and_removes)
{
    Profile p = BuiltInXbox();
    p.SetTransform("vlight_normalize", false);
    CHECK(!p.HasTransform("vlight_normalize"));
    p.SetTransform("vlight_normalize", true);
    p.SetTransform("vlight_normalize", true);
    CHECK_EQ(p.transforms.size(), (size_t)1);
}

// Every embedded source assembles / compiles in every variant the manager can produce.
TEST(Xbox_sources_compile_in_every_variant)
{ NEEDS_GAME();
    ShaderCompiler c;
    CHECK(c.Load(GameRoot() + L"Engine\\d3dx9_28.dll"));
    Profile p = BuiltInXbox();
    for (auto& s : p.sources) {
        for (int ramp = 0; ramp <= 1; ramp++)
        for (int sgn = 0; sgn <= 1; sgn++)
        for (int spec = 0; spec <= 1; spec++) {
            Profile v = p;
            v.FindParam("RAMP_OVERRIDE")->value = (float)ramp;
            v.FindParam("SIGNED_NDL")->value = (float)sgn;
            v.FindParam("SPECULAR")->value = (float)spec;
            auto m = v.Macros();
            m.push_back({ "HAS_SPEC", s.shader.find("Spec") != std::string::npos ? "1" : "0" });
            m.push_back({ "HAS_DAMAGE", s.shader.find("_Damage") != std::string::npos ? "1" : "0" });
            bool hlsl = s.file.size() > 5 && s.file.substr(s.file.size() - 5) == ".hlsl";
            CompileResult r = hlsl ? c.Compile(s.text, "main", "ps_2_0", m) : c.Assemble(s.text, m);
            if (!r.ok) std::printf("  %s ramp=%d sgn=%d spec=%d:\n%s\n", s.shader.c_str(), ramp, sgn, spec, r.log.c_str());
            CHECK(r.ok);
            CHECK(!r.bytecode.empty() && r.bytecode.front() == (hlsl ? 0xFFFF0200u : 0xFFFF0101u));
            if (!hlsl && r.ok) {
                std::string d = c.Disassemble(r.bytecode);
                CHECK((d.find("def c7") != std::string::npos) == (ramp == 1));
            }
        }
    }
}
