#include "features/content/savelist_core.h"
#include "test.h"

using savelist::Folder;
using savelist::BuildPlan;

namespace {
Folder Save(const char* name, uint64_t time) { return { name, time, true }; }
Folder Empty(const char* name) { return { name, 0, false }; }
}

TEST(SaveList_NewestFirst)
{
    auto p = BuildPlan({ Save("Prologue 03-09-2023 23.13.17", 10), Save("Attack 11-12-2026 08.59.59 AM", 30),
                         Save("A Visit 04-09-2023 17.24.00", 20) }, 0, 6);
    CHECK_EQ(p.total, 3);
    CHECK_EQ(p.names.size(), (size_t)3);
    CHECK(p.names[0] == "Attack 11-12-2026 08.59.59 AM");
    CHECK(p.names[1] == "A Visit 04-09-2023 17.24.00");
    CHECK(p.names[2] == "Prologue 03-09-2023 23.13.17");
}

TEST(SaveList_SkipsFoldersWithoutASave)
{
    auto p = BuildPlan({ Empty("Attack 06-12-2026 13.46.54"), Empty("Options"), Save("Prologue", 1) }, 0, 6);
    CHECK_EQ(p.total, 1);
    CHECK_EQ(p.names.size(), (size_t)1);
    CHECK(p.names[0] == "Prologue");
}

TEST(SaveList_SkipsNamesTheGameCannotHold)
{
    std::string longName(64, 'x');   // the game's storage names must be shorter than 64
    auto p = BuildPlan({ Save(longName.c_str(), 5), Save(std::string(63, 'y').c_str(), 1) }, 0, 6);
    CHECK_EQ(p.total, 1);
    CHECK(p.names[0] == std::string(63, 'y'));
}

TEST(SaveList_AutosaveAlwaysListedAndNotCounted)
{
    std::vector<Folder> f = { Save("AutoSave", 100) };
    for (int i = 0; i < 10; i++) f.push_back(Save(("Save " + std::to_string(i)).c_str(), i));
    auto p = BuildPlan(f, 6, 6);
    CHECK_EQ(p.total, 10);
    CHECK(p.names[0] == "AutoSave");
    CHECK_EQ(p.names.size(), (size_t)7);   // autosave (kept apart by the game) + a full window
    CHECK_EQ(p.offset, 4);                 // clamped so the last window is full
    CHECK(p.names[1] == "Save 5");
    CHECK(p.names[6] == "Save 0");
}

TEST(SaveList_WindowSlices)
{
    std::vector<Folder> f;
    for (int i = 0; i < 13; i++) f.push_back(Save(("S" + std::to_string(i)).c_str(), 100 - i));
    auto p = BuildPlan(f, 6, 6);
    CHECK_EQ(p.offset, 6);
    CHECK_EQ(p.names.size(), (size_t)6);
    CHECK(p.names[0] == "S6");
    CHECK(p.names[5] == "S11");
}

TEST(SaveList_OffsetClampedToLastFullWindow)
{
    std::vector<Folder> f;
    for (int i = 0; i < 8; i++) f.push_back(Save(("S" + std::to_string(i)).c_str(), 100 - i));
    CHECK_EQ(BuildPlan(f, 50, 6).offset, 2);
    CHECK_EQ(BuildPlan(f, -3, 6).offset, 0);
    CHECK_EQ(BuildPlan({ Save("a", 1) }, 4, 6).offset, 0);
}

TEST(SaveList_TiesOrderByName)
{
    auto p = BuildPlan({ Save("b", 5), Save("a", 5) }, 0, 6);
    CHECK(p.names[0] == "a");
}

TEST(SaveList_StepPages)
{
    using savelist::Step;
    CHECK_EQ(Step(0, +1, 13, 6), 6);
    CHECK_EQ(Step(6, +1, 13, 6), 7);    // last window stays full
    CHECK_EQ(Step(7, +1, 13, 6), 7);
    CHECK_EQ(Step(7, -1, 13, 6), 1);
    CHECK_EQ(Step(1, -1, 13, 6), 0);
    CHECK_EQ(Step(0, +1, 4, 6), 0);
}

TEST(SaveList_IsAutoName)
{
    CHECK(savelist::IsAutoName("AutoSave"));
    CHECK(savelist::IsAutoName("autosave"));
    CHECK(!savelist::IsAutoName("Attack of the Fishmen"));
}
