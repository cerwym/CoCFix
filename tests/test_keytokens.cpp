#include "features/input/keytokens.h"
#include "test.h"
#include <cstring>

namespace {
const char* Key(const char* a) { return !strcmp(a, "USE") ? "E" : !strcmp(a, "JUMP") ? "Space" : ""; }
}

TEST(KeyTokens_ActionBecomesBoundKey)
{
    CHECK(ExpandKeyboardTokens("Press {@USE} to open, {@JUMP} to jump.", Key) == "Press E to open, Space to jump.");
}

TEST(KeyTokens_UnknownActionKeepsItsName)
{
    CHECK(ExpandKeyboardTokens("{@FIRE}", Key) == "FIRE");
}

TEST(KeyTokens_PadButtonsGetKeyboardEquivalents)
{
    CHECK(ExpandKeyboardTokens("{A}Select {B}Back", Key) == "EnterSelect EscBack");
    CHECK(ExpandKeyboardTokens("{LB}", Key) == "LB");
}

TEST(KeyTokens_NoBracesOrUnclosedBraceUnchanged)
{
    CHECK(ExpandKeyboardTokens("plain", Key) == "plain");
    CHECK(ExpandKeyboardTokens("open { brace", Key) == "open { brace");
}
