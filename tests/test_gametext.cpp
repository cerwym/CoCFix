#include "test.h"
#include "game/gametext.h"

TEST(GameText_register_and_find)
{
    CHECK(GameText_Find(0x7F40) == nullptr);
    GameText_Register(0x7F40, "Hello");
    CHECK_EQ(std::string(GameText_Find(0x7F40)), std::string("Hello"));
    GameText_Register(0x7F40, "Again");                     // re-register replaces
    CHECK_EQ(std::string(GameText_Find(0x7F40)), std::string("Again"));
    CHECK(GameText_Find(0x0F61) == nullptr);                // the game's own ids pass through
    GameText_Register(0x0F61, "Not reserved");                  // out of range: ignored
    CHECK(GameText_Find(0x0F61) == nullptr);
}
