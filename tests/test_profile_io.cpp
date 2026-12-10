#include "test.h"
#include "features/lighting/lighting_profile.h"
using namespace lighting;

static bool Exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

static void WriteProfile(const std::wstring& root, const wchar_t* name, const std::string& ini)
{
    CreateDirectoryW((root + name).c_str(), nullptr);
    WriteTextFile(root + name + L"\\profile.ini", ini);
}

TEST(Save_then_load_round_trips)
{
    std::wstring root = TempDir();
    Profile p = CloneProfile(BuiltInXbox(), "Test One");
    p.FindParam("RAMP")->value = 0.9f;
    p.params.push_back({ "MyTint", 0.25f, 0.0f, 2.0f, false, "MyTint", true });
    p.FindSource("BackgroundDiffuseLmap")->text += "\n// edited\n";
    p.SetTransform("vlight_normalize", false);
    std::string err;
    CHECK(SaveProfile(root, p, err));
    Profile q;
    CHECK(LoadProfile(root, "Test One", q, err));
    CHECK(q == p);
}

TEST(Save_writes_only_changed_sources_and_removes_reverted_ones)
{
    std::wstring root = TempDir();
    Profile p = CloneProfile(BuiltInXbox(), "Lean");
    std::string orig = p.FindSource("BackgroundDiffuseLmap")->text;
    p.FindSource("BackgroundDiffuseLmap")->text += "\n// edited\n";
    std::string err;
    CHECK(SaveProfile(root, p, err));
    CHECK(Exists(root + L"Lean\\BackgroundDiffuseLmap.psh"));
    CHECK(!Exists(root + L"Lean\\SkinningBump_0.hlsl"));
    p.FindSource("BackgroundDiffuseLmap")->text = orig;
    CHECK(SaveProfile(root, p, err));
    CHECK(!Exists(root + L"Lean\\BackgroundDiffuseLmap.psh"));
}

TEST(Load_takes_new_source_files)
{
    std::wstring root = TempDir();
    WriteProfile(root, L"Mine", "[Profile]\nBasedOn=PC\n");
    WriteTextFile(root + L"Mine\\BackgroundDiffuseLmap.psh", "ps_1_1\ntex t0\nmov r0, t0\n");
    Profile q; std::string err;
    CHECK(LoadProfile(root, "Mine", q, err));
    CHECK_EQ(q.basedOn, std::string("PC"));
    CHECK(q.FindSource("BackgroundDiffuseLmap") && q.FindSource("BackgroundDiffuseLmap")->text == "ps_1_1\ntex t0\nmov r0, t0\n");
}

TEST(Load_clamps_and_ignores_unknown_names)
{
    std::wstring root = TempDir();
    WriteProfile(root, L"Odd", "[Profile]\nBasedOn=Xbox\n[Params]\nRAMP=5\nNOPE=1\n[Transforms]\nmissing_one=1\n");
    Profile q; std::string err;
    CHECK(LoadProfile(root, "Odd", q, err));
    CHECK_EQ(q.FindParam("RAMP")->value, 1.0f);
    CHECK(!q.FindParam("NOPE"));
}

TEST(Load_rejects_unknown_base)
{
    std::wstring root = TempDir();
    WriteProfile(root, L"Bad", "[Profile]\nBasedOn=Nope\n");
    Profile q; std::string err;
    CHECK(!LoadProfile(root, "Bad", q, err));
    CHECK(err.find("BasedOn") != std::string::npos);
}

TEST(Load_rejects_bad_values)
{
    std::wstring root = TempDir();
    WriteProfile(root, L"Bad1", "[Params]\nRAMP=abc\n");
    WriteProfile(root, L"Bad2", "[UserParams]\nMyTint=0.5,1\n");
    WriteProfile(root, L"Bad3", "[UserParams]\n1x=0.5,0,1\n");
    WriteProfile(root, L"Bad4", "[UserParams]\nT=0.5,2,1\n");
    WriteProfile(root, L"Bad5", "[UserParams]\nRAMP=0.5,0,1\n");
    WriteProfile(root, L"Bad6", "[Params]\nRAMP=0,97\n");
    Profile q; std::string err;
    for (const char* n : { "Bad1", "Bad2", "Bad3", "Bad4", "Bad5", "Bad6" }) {
        err.clear();
        CHECK(!LoadProfile(root, n, q, err));
        CHECK(!err.empty());
    }
}

TEST(Load_rejects_two_sources_for_one_shader)
{
    std::wstring root = TempDir();
    WriteProfile(root, L"Two", "[Profile]\nBasedOn=Xbox\n");
    WriteTextFile(root + L"Two\\BackgroundDiffuseLmap.psh", "ps_1_1\n");
    WriteTextFile(root + L"Two\\BackgroundDiffuseLmap.hlsl", "// entry: main\n");
    Profile q; std::string err;
    CHECK(!LoadProfile(root, "Two", q, err));
}

TEST(Load_missing_profile_fails)
{
    Profile q; std::string err;
    CHECK(!LoadProfile(TempDir(), "Nothing", q, err));
    CHECK(!err.empty());
}

TEST(Save_refuses_builtin_and_bad_names)
{
    std::wstring root = TempDir();
    std::string err;
    CHECK(!SaveProfile(root, BuiltInXbox(), err));
    Profile p = CloneProfile(BuiltInXbox(), "PC");
    CHECK(!SaveProfile(root, p, err));
}

TEST(List_rename_delete)
{
    std::wstring root = TempDir();
    std::string err;
    CHECK(SaveProfile(root, CloneProfile(BuiltInXbox(), "A"), err));
    CHECK(SaveProfile(root, CloneProfile(BuiltInPc(), "B"), err));
    CHECK(ListUserProfiles(root) == std::vector<std::string>({ "A", "B" }));
    CHECK(RenameProfile(root, "A", "C", err));
    CHECK(ListUserProfiles(root) == std::vector<std::string>({ "B", "C" }));
    Profile q;
    CHECK(LoadProfile(root, "C", q, err));
    CHECK_EQ(q.name, std::string("C"));
    CHECK(!RenameProfile(root, "B", "C", err));   // target exists
    CHECK(DeleteProfile(root, "B", err, false));
    CHECK(ListUserProfiles(root) == std::vector<std::string>({ "C" }));
    CHECK(!DeleteProfile(root, "B", err, false));
}

TEST(List_skips_reserved_and_incomplete_folders)
{
    std::wstring root = TempDir();
    WriteProfile(root, L"PC", "[Profile]\nBasedOn=PC\n");      // reserved name
    CreateDirectoryW((root + L"Empty").c_str(), nullptr);        // no profile.ini
    WriteProfile(root, L"Good", "[Profile]\nBasedOn=Xbox\n");
    CHECK(ListUserProfiles(root) == std::vector<std::string>({ "Good" }));
    CHECK(ListUserProfiles(root + L"missing\\").empty());
}
